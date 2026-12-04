#include "scanner_backend.h"

#include <furi.h>
#include <furi_hal.h>
#include <lfrfid/lfrfid_worker.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define PET_CAPTURE_CAPACITY 512u
/* Largest payload of any dictionary protocol (FDX-B). */
#define PET_DATA_MAX 11u
#define PET_STABILIZE_MS 450u
#define PET_DROP_MS 50u
#define PET_SIGNAL_PAIRS 64u
#define PET_FRAME_HOLD_MS 2000u
#define PET_DWELL_EXTENSION_MS 5000u

_Static_assert(ATOMIC_INT_LOCK_FREE == 2, "Capture needs lock-free word atomics");

typedef struct {
    uint32_t pulse;
    uint32_t period;
} PetCapture;

struct PetScanner {
    ProtocolDict* dict;
    FuriThread* thread;
    FuriMutex* mutex;
    PetScannerConfig config;
    PetScannerStatus status;
    atomic_bool stop;
    atomic_bool running;
    atomic_int result;
    atomic_int firmware_result;
    atomic_uint acquisition_events;
    atomic_uint overruns;
    atomic_uint head;
    atomic_uint tail;
    uint32_t started_ms;
    PetCapture capture[PET_CAPTURE_CAPACITY];
    uint32_t detected_ms;
    uint32_t pending_pulse;
    bool ignore_next;
    bool has_pulse;
    bool carrier_owned;
    bool capture_owned;
    bool claim_owned;
    ProtocolId last_protocol; /* PROTOCOL_NO until a frame is accepted. */
    ProtocolId detected_protocol; /* Dictionary-local ID of the validated read. */
    uint32_t matches;
    uint64_t signal_pulse;
    uint64_t signal_period;
    uint32_t signal_pairs;
    uint32_t session_started_ms;
    uint32_t session_acquisitions;
    bool session_active;
    uint32_t frame_last_ms;
    uint8_t last_data[PET_DATA_MAX];
};

/* No public firmware-wide RFID lease exists. This claim covers this app only. */
static atomic_bool scanner_claimed;

static uint32_t now_ms(void) {
    return (uint32_t)((uint64_t)furi_get_tick() * 1000u / furi_kernel_get_tick_frequency());
}

static void lock(PetScanner* scanner) {
    furi_mutex_acquire(scanner->mutex, FuriWaitForever);
}

static void unlock(PetScanner* scanner) {
    furi_mutex_release(scanner->mutex);
}

static void set_state(PetScanner* scanner, PetScannerState state) {
    lock(scanner);
    scanner->status.state = state;
    unlock(scanner);
}

static void fail(PetScanner* scanner, const char* error) {
    lock(scanner);
    scanner->status.state = PetScannerError;
    snprintf(scanner->status.error, sizeof(scanner->status.error), "%s", error);
    unlock(scanner);
}

static void set_carrier_status(PetScanner* scanner, uint32_t hz) {
    /* Match the pinned HAL's float-to-integer conversions, including ARR duty. */
    uint32_t clock = SystemCoreClock;
    uint32_t arr = (uint32_t)((float)clock / (float)hz - 1.0f);
    lock(scanner);
    scanner->status.requested_hz = hz;
    scanner->status.timer_clock_hz = clock;
    scanner->status.prescaler = 0;
    scanner->status.autoreload = arr;
    scanner->status.compare = (uint32_t)((float)arr * 0.5f);
    scanner->status.calculated_hz = (double)clock / (arr + 1u);
    unlock(scanner);
}

static bool alternating(const PetScanner* scanner) {
    return scanner->config.mode == PetScannerAutomatic ||
           scanner->config.mode == PetScannerAutoDetect;
}

static PetScannerMode first_mode(const PetScannerConfig* config) {
    if(config->mode == PetScannerAutoDetect) return config->preferred_mode;
    if(config->mode == PetScannerAutomatic) return PetScannerNativeStandard;
    return config->mode;
}

static uint32_t carrier_hz(PetScannerMode mode) {
    if(mode == PetScannerFirmware) return PET_FIRMWARE_CARRIER_HZ;
    return mode == PetScannerNativeFDXB ? 134200u : 125000u;
}

static void session_begin(PetScanner* scanner, PetScannerMode mode) {
    set_carrier_status(scanner, carrier_hz(mode));
    lock(scanner);
    scanner->status.active_mode = mode;
    scanner->status.configurations[mode].attempts++;
    scanner->session_started_ms = now_ms();
    scanner->session_acquisitions = atomic_load(&scanner->acquisition_events);
    scanner->session_active = true;
    unlock(scanner);
}

static void session_end(PetScanner* scanner) {
    lock(scanner);
    PetScannerConfigurationStats* stats =
        &scanner->status.configurations[scanner->status.active_mode];
    stats->duration_ms += now_ms() - scanner->session_started_ms;
    stats->acquisition_events +=
        atomic_load(&scanner->acquisition_events) - scanner->session_acquisitions;
    scanner->session_active = false;
    unlock(scanner);
}

static bool dwell_expired(PetScanner* scanner, uint32_t start) {
    if(!alternating(scanner)) return false;
    uint32_t now = now_ms();
    uint32_t elapsed = now - start;
    if(elapsed < scanner->config.dwell_ms) return false;
    /* Raw pulse activity cannot postpone switching. Even valid mismatching
     * frames cannot keep one configuration past this fixed extension. */
    if(elapsed - scanner->config.dwell_ms >= PET_DWELL_EXTENSION_MS) return true;
    lock(scanner);
    bool hold = scanner->status.frame_sensed &&
                (uint32_t)(now - scanner->frame_last_ms) < PET_FRAME_HOLD_MS;
    unlock(scanner);
    return !hold;
}

static bool interrupted(PetScanner* scanner) {
    if(atomic_load_explicit(&scanner->stop, memory_order_acquire)) {
        set_state(scanner, PetScannerStopped);
        return true;
    }
    if(scanner->config.timeout_ms &&
       now_ms() - scanner->started_ms >= scanner->config.timeout_ms) {
        set_state(scanner, PetScannerTimedOut);
        return true;
    }
    return false;
}

static bool delay(PetScanner* scanner, uint32_t milliseconds) {
    uint32_t start = now_ms();
    while(now_ms() - start < milliseconds) {
        if(interrupted(scanner)) return false;
        furi_delay_ms(5);
    }
    return !interrupted(scanner);
}

static void reset_feedback(PetScanner* scanner) {
    scanner->signal_pulse = 0;
    scanner->signal_period = 0;
    scanner->signal_pairs = 0;
    scanner->frame_last_ms = 0;
    lock(scanner);
    scanner->status.signal_sensed = false;
    scanner->status.frame_sensed = false;
    unlock(scanner);
}

static void reset_decode(PetScanner* scanner) {
    scanner->last_protocol = PROTOCOL_NO;
    scanner->matches = 0;
    reset_feedback(scanner);
    protocol_dict_decoders_start(scanner->dict);
}

/* IRQ producer. TIM2 reports positive width, then whole period. No allocation,
 * dictionary access, blocking, or logging is allowed here. */
static void capture_callback(bool level, uint32_t duration, void* context) {
    PetScanner* scanner = context;
    atomic_fetch_add_explicit(&scanner->acquisition_events, 1, memory_order_relaxed);
    if(scanner->ignore_next) {
        scanner->ignore_next = false;
        return;
    }
    if(duration <= 16u) {
        scanner->ignore_next = level;
        scanner->has_pulse = false;
        return;
    }
    if(level) {
        /* Match varint_pair_pack: two positive events invalidate the pair. */
        if(scanner->has_pulse) {
            scanner->has_pulse = false;
        } else {
            scanner->pending_pulse = duration;
            scanner->has_pulse = true;
        }
        return;
    }
    if(!scanner->has_pulse) return;
    scanner->has_pulse = false;
    if(duration <= scanner->pending_pulse) return;

    unsigned head = atomic_load_explicit(&scanner->head, memory_order_relaxed);
    unsigned tail = atomic_load_explicit(&scanner->tail, memory_order_acquire);
    if(head - tail == PET_CAPTURE_CAPACITY) {
        atomic_fetch_add_explicit(&scanner->overruns, 1, memory_order_relaxed);
        return;
    }
    scanner->capture[head % PET_CAPTURE_CAPACITY] =
        (PetCapture){scanner->pending_pulse, duration};
    atomic_store_explicit(&scanner->head, head + 1u, memory_order_release);
}

static void native_stop(PetScanner* scanner) {
    if(scanner->capture_owned) {
        /* This stops COMP, unregisters the ISR, then disables TIM2. */
        furi_hal_rfid_tim_read_capture_stop();
        scanner->capture_owned = false;
    }
    if(scanner->carrier_owned) {
        furi_hal_rfid_tim_read_stop();
        furi_hal_rfid_pins_reset();
        scanner->carrier_owned = false;
    }
    reset_feedback(scanner);
}

static bool native_start(PetScanner* scanner, uint32_t hz) {
    if(interrupted(scanner)) return false;
    set_carrier_status(scanner, hz);
    bool busy;
    {
        FURI_CRITICAL_ENTER();
        busy = furi_hal_bus_is_enabled(FuriHalBusTIM1) ||
               furi_hal_bus_is_enabled(FuriHalBusTIM2);
        if(!busy) {
            furi_hal_rfid_tim_read_start((float)hz, 0.5f);
            scanner->carrier_owned = true;
        }
        FURI_CRITICAL_EXIT();
    }
    if(busy) {
        fail(scanner, "RFID timers busy. Stop other RFID/iButton users.");
        return false;
    }
    if(!delay(scanner, PET_STABILIZE_MS)) return false;
    reset_decode(scanner);
    if(interrupted(scanner)) return false;
    /* Only reset pairing/ring fields while the capture ISR is unregistered. */
    scanner->has_pulse = false;
    scanner->ignore_next = false;
    atomic_store(&scanner->head, 0);
    atomic_store(&scanner->tail, 0);
    {
        FURI_CRITICAL_ENTER();
        busy = furi_hal_bus_is_enabled(FuriHalBusTIM2);
        if(!busy) {
            furi_hal_rfid_tim_read_capture_start(capture_callback, scanner);
            scanner->capture_owned = true;
        }
        FURI_CRITICAL_EXIT();
    }
    if(busy) {
        fail(scanner, "RFID capture timer became busy.");
        return false;
    }
    set_state(scanner, PetScannerReading);
    return true;
}

static bool decode_pair(PetScanner* scanner, const PetCapture* pair) {
    scanner->signal_pulse += pair->pulse;
    scanner->signal_period += pair->period;
    if(++scanner->signal_pairs == PET_SIGNAL_PAIRS) {
        float ratio = (float)scanner->signal_pulse / (float)scanner->signal_period;
        lock(scanner);
        scanner->status.signal_sensed = ratio > 0.2f && ratio < 0.8f;
        unlock(scanner);
        scanner->signal_pulse = 0;
        scanner->signal_period = 0;
        scanner->signal_pairs = 0;
    }
    ProtocolId protocol = protocol_dict_decoders_feed(scanner->dict, true, pair->pulse);
    if(protocol == PROTOCOL_NO) {
        protocol = protocol_dict_decoders_feed(scanner->dict, false, pair->period - pair->pulse);
    }
    if(protocol == PROTOCOL_NO) return false;

    uint8_t data[PET_DATA_MAX];
    size_t size = protocol_dict_get_data_size(scanner->dict, protocol);
    protocol_dict_get_data(scanner->dict, protocol, data, sizeof(data));
    lock(scanner);
    scanner->status.decoder_events++;
    scanner->status.configurations[scanner->status.active_mode].decoder_events++;
    scanner->status.frame_sensed = true;
    scanner->frame_last_ms = now_ms();
    unlock(scanner);
    /* Like the firmware worker: repeats must match both protocol and payload. */
    if(scanner->last_protocol == protocol && memcmp(scanner->last_data, data, size) == 0) {
        scanner->matches++;
        lock(scanner);
        scanner->status.configurations[scanner->status.active_mode].decoded_matches++;
        unlock(scanner);
        if(scanner->matches >= protocol_dict_get_validate_count(scanner->dict, protocol)) {
            scanner->detected_protocol = protocol;
            return true;
        }
    } else {
        scanner->last_protocol = protocol;
        scanner->matches = 0;
        memcpy(scanner->last_data, data, size);
    }
    protocol_dict_decoders_start(scanner->dict);
    return false;
}

static bool native_run(PetScanner* scanner, PetScannerMode mode) {
    uint32_t hz = mode == PetScannerNativeFDXB ? 134200u : 125000u;
    uint32_t dwell_start = now_ms();
    uint32_t seen_overruns = atomic_load(&scanner->overruns);
    if(!native_start(scanner, hz)) return false;
    while(!interrupted(scanner)) {
        uint32_t overruns = atomic_load_explicit(&scanner->overruns, memory_order_acquire);
        unsigned tail = atomic_load_explicit(&scanner->tail, memory_order_relaxed);
        unsigned head = atomic_load_explicit(&scanner->head, memory_order_acquire);
        bool had_pair = overruns == seen_overruns && tail != head;
        /* Process pending reception before making a dwell-expiry decision. */
        if(had_pair) {
            PetCapture pair = scanner->capture[tail % PET_CAPTURE_CAPACITY];
            atomic_store_explicit(&scanner->tail, tail + 1u, memory_order_release);
            if(decode_pair(scanner, &pair) &&
               atomic_load_explicit(&scanner->overruns, memory_order_acquire) == seen_overruns &&
               !interrupted(scanner)) {
                scanner->detected_ms = now_ms() - scanner->started_ms;
                return true;
            }
        }
        bool switch_due = dwell_expired(scanner, dwell_start);
        if(switch_due) return false;
        if(overruns != seen_overruns) {
            set_state(scanner, PetScannerSwitching);
            native_stop(scanner);
            /* Lost capture data must never contribute to repeated validation. */
            seen_overruns = atomic_load(&scanner->overruns);
            if(!delay(scanner, PET_DROP_MS)) return false;
            lock(scanner);
            scanner->status.configurations[mode].attempts++;
            unlock(scanner);
            if(!native_start(scanner, hz)) return false;
            continue;
        }
        if(!had_pair) furi_delay_ms(2);
    }
    return false;
}

static void firmware_callback(LFRFIDWorkerReadResult result, ProtocolId protocol, void* context) {
    PetScanner* scanner = context;
    switch(result) {
    case LFRFIDWorkerReadSenseStart:
    case LFRFIDWorkerReadSenseEnd:
        lock(scanner);
        scanner->status.signal_sensed = result == LFRFIDWorkerReadSenseStart;
        unlock(scanner);
        break;
    case LFRFIDWorkerReadSenseCardStart:
    case LFRFIDWorkerReadSenseCardEnd:
        lock(scanner);
        scanner->status.frame_sensed = result == LFRFIDWorkerReadSenseCardStart;
        if(result == LFRFIDWorkerReadSenseCardStart && protocol != PROTOCOL_NO) {
            scanner->frame_last_ms = now_ms();
            scanner->status.configurations[PetScannerFirmware].decoder_events++;
        }
        unlock(scanner);
        break;
    case LFRFIDWorkerReadDone:
        if(protocol != PROTOCOL_NO) {
            scanner->detected_ms = now_ms() - scanner->started_ms;
            atomic_store_explicit(&scanner->firmware_result, protocol, memory_order_release);
        }
        break;
    default:
        break;
    }
}

static bool firmware_run(PetScanner* scanner) {
    if(interrupted(scanner)) return false;
    /* Worker has no public lease/ready handshake. Preflight cannot exclude an
     * unrelated background plugin racing this asynchronous firmware start. */
    if(furi_hal_bus_is_enabled(FuriHalBusTIM1) || furi_hal_bus_is_enabled(FuriHalBusTIM2)) {
        fail(scanner, "RFID timers busy. Stop other RFID/iButton users.");
        return false;
    }
    LFRFIDWorker* worker = lfrfid_worker_alloc(scanner->dict);
    if(!worker) {
        fail(scanner, "Cannot allocate firmware reader.");
        return false;
    }
    bool detected = false;
    uint32_t dwell_start = now_ms();
    if(!interrupted(scanner)) {
        atomic_store_explicit(&scanner->firmware_result, PROTOCOL_NO, memory_order_release);
        lfrfid_worker_start_thread(worker);
        if(!interrupted(scanner)) {
#ifdef PET_FIRMWARE_UNLEASHED
            const LFRFIDWorkerReadType read_type = LFRFIDWorkerReadTypeASK134;
#else
            const LFRFIDWorkerReadType read_type = LFRFIDWorkerReadTypeASKOnly;
#endif
            lfrfid_worker_read_start(worker, read_type, firmware_callback, scanner);
            set_state(scanner, PetScannerReading);
            while(!interrupted(scanner)) {
                if(atomic_load_explicit(&scanner->firmware_result, memory_order_acquire) != PROTOCOL_NO) {
                    detected = true;
                    break;
                }
                if(dwell_expired(scanner, dwell_start)) break;
                furi_delay_ms(5);
            }
        }
        lfrfid_worker_stop(worker);
        lfrfid_worker_stop_thread(worker);
        if(!interrupted(scanner) &&
           atomic_load_explicit(&scanner->firmware_result, memory_order_acquire) != PROTOCOL_NO) {
            detected = true;
        }
    }
    if(detected) scanner->detected_protocol = atomic_load(&scanner->firmware_result);
    lfrfid_worker_free(worker);
    return detected;
}

static int32_t scanner_thread(void* context) {
    PetScanner* scanner = context;
    furi_hal_power_insomnia_enter();
    PetScannerMode mode = first_mode(&scanner->config);
    const PetScannerMode native_fallback = PET_FIRMWARE_CARRIER_HZ == 134200u ?
        PetScannerNativeStandard : PetScannerNativeFDXB;
    bool detected = false;
    while(!interrupted(scanner)) {
        session_begin(scanner, mode);
        detected = mode == PetScannerFirmware ? firmware_run(scanner) : native_run(scanner, mode);
        /* Firmware stop_thread has joined before firmware_run returns. Native
         * capture and carrier must also be off before selecting another mode. */
        native_stop(scanner);
        session_end(scanner);
        lock(scanner);
        bool error = scanner->status.state == PetScannerError;
        unlock(scanner);
        if(detected || error || interrupted(scanner) || !alternating(scanner)) break;
        set_state(scanner, PetScannerSwitching);
        lock(scanner);
        scanner->status.frequency_switches++;
        unlock(scanner);
        mode = scanner->config.mode == PetScannerAutomatic ?
                   (mode == PetScannerNativeFDXB ? PetScannerNativeStandard : PetScannerNativeFDXB) :
                   (mode == native_fallback ? PetScannerFirmware : native_fallback);
        if(!delay(scanner, PET_DROP_MS)) break;
    }
    native_stop(scanner);
    furi_hal_power_insomnia_exit();
    uint32_t duration = now_ms() - scanner->started_ms;
    lock(scanner);
    scanner->status.scan_duration_ms = duration;
    scanner->status.cleanup_complete = true;
    if(detected) {
        scanner->status.state = PetScannerDetected;
        scanner->status.validated_detections = 1;
        scanner->status.time_to_first_ms = scanner->detected_ms;
    }
    unlock(scanner);
    /* Keep the claim until stop joins this thread, including late polling. */
    atomic_store_explicit(&scanner->running, false, memory_order_release);
    if(detected) atomic_store_explicit(&scanner->result, scanner->detected_protocol, memory_order_release);
    return 0;
}

PetScanner* pet_scanner_alloc(ProtocolDict* dict) {
    if(!dict) return NULL;
    PetScanner* scanner = calloc(1, sizeof(PetScanner));
    if(!scanner) return NULL;
    scanner->dict = dict;
    scanner->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    if(!scanner->mutex) {
        free(scanner);
        return NULL;
    }
    atomic_init(&scanner->stop, false);
    atomic_init(&scanner->running, false);
    atomic_init(&scanner->result, PROTOCOL_NO);
    atomic_init(&scanner->firmware_result, PROTOCOL_NO);
    atomic_init(&scanner->acquisition_events, 0);
    atomic_init(&scanner->overruns, 0);
    atomic_init(&scanner->head, 0);
    atomic_init(&scanner->tail, 0);
    scanner->status.cleanup_complete = true;
    scanner->status.state = PetScannerIdle;
    return scanner;
}

bool pet_scanner_start(PetScanner* scanner, const PetScannerConfig* config) {
    if(!scanner || !config || scanner->thread) return false;
    atomic_store(&scanner->result, PROTOCOL_NO);
    lock(scanner);
    memset(&scanner->status, 0, sizeof(scanner->status));
    scanner->status.mode = config->mode;
    scanner->status.state = PetScannerStarting;
    scanner->status.cleanup_complete = true;
    unlock(scanner);
    if((unsigned)config->mode > (unsigned)PetScannerAutoDetect ||
       ((config->mode == PetScannerAutomatic || config->mode == PetScannerAutoDetect) &&
        (config->dwell_ms == 0 || config->dwell_ms > UINT32_MAX - PET_DWELL_EXTENSION_MS)) ||
       (config->mode == PetScannerAutoDetect &&
        (unsigned)config->preferred_mode > (unsigned)PetScannerNativeStandard)) {
        fail(scanner, "Invalid scanner configuration.");
        return false;
    }
    if(protocol_dict_get_data_size(scanner->dict, 0) != PET_DATA_MAX ||
       protocol_dict_get_validate_count(scanner->dict, 0) == 0) {
        fail(scanner, "Scanner requires the firmware FDX-B dictionary.");
        return false;
    }
    if(config->mode != PetScannerFirmware && SystemCoreClock != 64000000u) {
        fail(scanner, "Native capture requires the pinned 64 MHz clock.");
        return false;
    }
    bool expected = false;
    if(!atomic_compare_exchange_strong(&scanner_claimed, &expected, true)) {
        fail(scanner, "Another Pet Chip Reader scanner is active.");
        return false;
    }
    scanner->claim_owned = true;
    scanner->config = *config;
    scanner->started_ms = now_ms();
    scanner->detected_ms = 0;
    atomic_store(&scanner->stop, false);
    atomic_store(&scanner->result, PROTOCOL_NO);
    atomic_store(&scanner->firmware_result, PROTOCOL_NO);
    atomic_store(&scanner->acquisition_events, 0);
    atomic_store(&scanner->overruns, 0);
    scanner->session_active = false;
    lock(scanner);
    scanner->status.active_mode = first_mode(config);
    unlock(scanner);
    set_carrier_status(scanner, carrier_hz(first_mode(config)));
    scanner->thread = furi_thread_alloc_ex("PetScanner", 2048, scanner_thread, scanner);
    if(!scanner->thread) {
        atomic_store(&scanner_claimed, false);
        scanner->claim_owned = false;
        fail(scanner, "Cannot allocate scanner thread.");
        return false;
    }
    lock(scanner);
    scanner->status.cleanup_complete = false;
    unlock(scanner);
    atomic_store(&scanner->running, true);
    furi_thread_start(scanner->thread);
    return true;
}

void pet_scanner_stop(PetScanner* scanner) {
    if(!scanner) return;
    if(scanner->thread) {
        atomic_store_explicit(&scanner->stop, true, memory_order_release);
        furi_thread_join(scanner->thread);
        furi_thread_free(scanner->thread);
        scanner->thread = NULL;
    }
    if(scanner->carrier_owned) {
        /* Carrier-only sessions have no thread; the caller's thread owns teardown. */
        native_stop(scanner);
        lock(scanner);
        scanner->status.state = PetScannerStopped;
        scanner->status.cleanup_complete = true;
        unlock(scanner);
    }
    if(scanner->claim_owned) {
        atomic_store(&scanner_claimed, false);
        scanner->claim_owned = false;
    }
}

bool pet_scanner_carrier_start(PetScanner* scanner, uint32_t hz) {
    if(!scanner || scanner->thread || scanner->carrier_owned) return false;
    lock(scanner);
    memset(&scanner->status, 0, sizeof(scanner->status));
    scanner->status.mode = hz == 134200u ? PetScannerNativeFDXB : PetScannerNativeStandard;
    scanner->status.active_mode = scanner->status.mode;
    scanner->status.state = PetScannerStarting;
    scanner->status.cleanup_complete = true;
    unlock(scanner);
    bool expected = false;
    if(!atomic_compare_exchange_strong(&scanner_claimed, &expected, true)) {
        fail(scanner, "Another Pet Chip Reader scanner is active.");
        return false;
    }
    scanner->claim_owned = true;
    set_carrier_status(scanner, hz);
    bool busy;
    {
        FURI_CRITICAL_ENTER();
        busy = furi_hal_bus_is_enabled(FuriHalBusTIM1) || furi_hal_bus_is_enabled(FuriHalBusTIM2);
        if(!busy) {
            furi_hal_rfid_tim_read_start((float)hz, 0.5f);
            scanner->carrier_owned = true;
        }
        FURI_CRITICAL_EXIT();
    }
    if(busy) {
        atomic_store(&scanner_claimed, false);
        scanner->claim_owned = false;
        fail(scanner, "RFID timers busy. Stop other RFID/iButton users.");
        return false;
    }
    lock(scanner);
    scanner->status.cleanup_complete = false;
    scanner->status.state = PetScannerReading;
    unlock(scanner);
    return true;
}

void pet_scanner_free(PetScanner* scanner) {
    if(!scanner) return;
    pet_scanner_stop(scanner);
    furi_mutex_free(scanner->mutex);
    free(scanner);
}

bool pet_scanner_take_result(PetScanner* scanner, ProtocolId* protocol) {
    if(!scanner || !protocol) return false;
    ProtocolId result = atomic_exchange_explicit(&scanner->result, PROTOCOL_NO, memory_order_acq_rel);
    if(result == PROTOCOL_NO) return false;
    *protocol = result;
    return true;
}

void pet_scanner_get_status(PetScanner* scanner, PetScannerStatus* status) {
    if(!scanner || !status) return;
    lock(scanner);
    *status = scanner->status;
    /* Firmware exposes only the first accepted frame. Do not latch hold-still
     * feedback forever after a tag is moved away. Native frames renew this age. */
    if(status->frame_sensed && (uint32_t)(now_ms() - scanner->frame_last_ms) >= PET_FRAME_HOLD_MS)
        status->frame_sensed = false;
    if(scanner->session_active) {
        PetScannerConfigurationStats* stats = &status->configurations[status->active_mode];
        stats->duration_ms += now_ms() - scanner->session_started_ms;
        stats->acquisition_events +=
            atomic_load(&scanner->acquisition_events) - scanner->session_acquisitions;
    }
    unlock(scanner);
    status->acquisition_events = atomic_load_explicit(&scanner->acquisition_events, memory_order_relaxed);
    status->overruns = atomic_load_explicit(&scanner->overruns, memory_order_relaxed);
    if(atomic_load_explicit(&scanner->running, memory_order_acquire)) {
        status->scan_duration_ms = now_ms() - scanner->started_ms;
    }
}
