#include "scanner_backend.h"

#include <furi.h>
#include <furi_hal.h>
#include <lfrfid/lfrfid_worker.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define PET_CAPTURE_CAPACITY 512u
#define PET_FDXB_BYTES 11u
#define PET_STABILIZE_MS 450u
#define PET_DROP_MS 50u
#define PET_SIGNAL_PAIRS 64u
#define PET_SIGNAL_GRACE_MS 1500u
#define PET_SIGNAL_HOLD_MS 3000u
#define PET_FRAME_HOLD_MS 2000u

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
    bool last_valid;
    uint32_t matches;
    uint64_t signal_pulse;
    uint64_t signal_period;
    uint32_t signal_pairs;
    bool hold_signal_seen;
    uint32_t signal_first_ms;
    uint32_t signal_last_ms;
    uint32_t frame_last_ms;
    uint8_t last_data[PET_FDXB_BYTES];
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
    scanner->hold_signal_seen = false;
    lock(scanner);
    scanner->status.signal_sensed = false;
    scanner->status.frame_sensed = false;
    unlock(scanner);
}

static void reset_decode(PetScanner* scanner) {
    scanner->last_valid = false;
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
        if(ratio > 0.2f && ratio < 0.8f) {
            uint32_t now = now_ms();
            if(!scanner->hold_signal_seen) scanner->signal_first_ms = now;
            scanner->hold_signal_seen = true;
            scanner->signal_last_ms = now;
        }
        lock(scanner);
        scanner->status.signal_sensed = ratio > 0.2f && ratio < 0.8f;
        unlock(scanner);
        scanner->signal_pulse = 0;
        scanner->signal_period = 0;
        scanner->signal_pairs = 0;
    }
    ProtocolId protocol = protocol_dict_decoders_feed_by_id(scanner->dict, 0, true, pair->pulse);
    if(protocol == PROTOCOL_NO) {
        protocol = protocol_dict_decoders_feed_by_id(
            scanner->dict, 0, false, pair->period - pair->pulse);
    }
    if(protocol == PROTOCOL_NO) return false;

    uint8_t data[PET_FDXB_BYTES];
    protocol_dict_get_data(scanner->dict, 0, data, sizeof(data));
    lock(scanner);
    scanner->status.decoder_events++;
    scanner->status.frame_sensed = true;
    scanner->frame_last_ms = now_ms();
    unlock(scanner);
    if(scanner->last_valid && memcmp(scanner->last_data, data, sizeof(data)) == 0) {
        scanner->matches++;
        if(scanner->matches >= protocol_dict_get_validate_count(scanner->dict, 0)) return true;
    } else {
        scanner->last_valid = true;
        scanner->matches = 0;
        memcpy(scanner->last_data, data, sizeof(data));
    }
    protocol_dict_decoders_start(scanner->dict);
    return false;
}

static bool native_run(PetScanner* scanner) {
    uint32_t hz = scanner->config.mode == PetScannerNativeStandard ? 125000u : 134200u;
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
        uint32_t now = now_ms();
        bool signal_hold = scanner->hold_signal_seen &&
                           (uint32_t)(now - scanner->signal_first_ms) < PET_SIGNAL_HOLD_MS &&
                           (uint32_t)(now - scanner->signal_last_ms) < PET_SIGNAL_GRACE_MS;
        bool frame_hold = scanner->last_valid &&
                          (uint32_t)(now - scanner->frame_last_ms) < PET_FRAME_HOLD_MS;
        bool switch_due = scanner->config.mode == PetScannerAutomatic &&
                          (uint32_t)(now - dwell_start) >= scanner->config.dwell_ms &&
                          !signal_hold && !frame_hold;
        if(overruns != seen_overruns || switch_due) {
            set_state(scanner, PetScannerSwitching);
            native_stop(scanner);
            /* An overrun still requires a clean restart, never validation across lost data. */
            if(switch_due) {
                hz = hz == 134200u ? 125000u : 134200u;
                lock(scanner);
                scanner->status.frequency_switches++;
                unlock(scanner);
            }
            seen_overruns = atomic_load(&scanner->overruns);
            if(!delay(scanner, PET_DROP_MS)) return false;
            if(!native_start(scanner, hz)) return false;
            if(switch_due) dwell_start = now_ms() - PET_STABILIZE_MS;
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
        unlock(scanner);
        break;
    case LFRFIDWorkerReadDone:
        if(protocol == 0) {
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
    if(!interrupted(scanner)) {
        lfrfid_worker_start_thread(worker);
        if(!interrupted(scanner)) {
            lfrfid_worker_read_start(worker, LFRFIDWorkerReadTypeASKOnly, firmware_callback, scanner);
            set_state(scanner, PetScannerReading);
            while(!interrupted(scanner)) {
                if(atomic_load_explicit(&scanner->firmware_result, memory_order_acquire) == 0) {
                    detected = true;
                    break;
                }
                furi_delay_ms(5);
            }
        }
        lfrfid_worker_stop(worker);
        lfrfid_worker_stop_thread(worker);
    }
    lfrfid_worker_free(worker);
    return detected;
}

static int32_t scanner_thread(void* context) {
    PetScanner* scanner = context;
    furi_hal_power_insomnia_enter();
    bool detected = scanner->config.mode == PetScannerFirmware ? firmware_run(scanner) :
                                                               native_run(scanner);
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
    if(detected) atomic_store_explicit(&scanner->result, 0, memory_order_release);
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
    if((unsigned)config->mode > (unsigned)PetScannerAutomatic ||
       (config->mode == PetScannerAutomatic && config->dwell_ms == 0)) {
        fail(scanner, "Invalid scanner configuration.");
        return false;
    }
    if(protocol_dict_get_data_size(scanner->dict, 0) != PET_FDXB_BYTES ||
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
    set_carrier_status(scanner, config->mode == PetScannerNativeFDXB ||
                                        config->mode == PetScannerAutomatic ?
                                    134200u : 125000u);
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
    if(scanner->claim_owned) {
        atomic_store(&scanner_claimed, false);
        scanner->claim_owned = false;
    }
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
    unlock(scanner);
    status->acquisition_events = atomic_load_explicit(&scanner->acquisition_events, memory_order_relaxed);
    status->overruns = atomic_load_explicit(&scanner->overruns, memory_order_relaxed);
    if(atomic_load_explicit(&scanner->running, memory_order_acquire)) {
        status->scan_duration_ms = now_ms() - scanner->started_ms;
    }
}
