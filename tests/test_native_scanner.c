#define _POSIX_C_SOURCE 200809L
#include "../src/rfid/scanner_backend.h"
#include <furi.h>
#include <furi_hal.h>
#include <lfrfid/lfrfid_worker.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#include <math.h>
#ifdef PET_REAL_FDXB
#include <toolbox/protocols/protocol.h>
extern const ProtocolBase protocol_fdx_b;
extern const ProtocolBase protocol_fdx_a;
/* Dictionary-local IDs match the app: FDX-B at 0, FDX-A at 1. */
static const ProtocolBase* const real_protocols[] = {&protocol_fdx_b, &protocol_fdx_a};
#endif

struct FuriMutex { pthread_mutex_t native; };
struct FuriThread {
    pthread_t native;
    FuriThreadCallback callback;
    void* context;
    bool joined;
};
struct LFRFIDWorker { bool started, stopped, joined; };
struct ProtocolDict {
    uint8_t data[11];
    uint32_t frames, feeds, starts;
    size_t size;
    ProtocolId protocol; /* Mock frames decode as this dictionary-local protocol. */
#ifdef PET_REAL_FDXB
    void* decoders[2];
    const ProtocolBase* encoder_protocol;
    void* encoder;
#endif
};

enum {StageEntry = 1, StageCarrier, StageStabilize, StageDecoder, StageCapture, StageReading,
      StageFirmwareAlloc, StageFirmwareStarted, StageFirmwareRead, StageDrop, StageFirmwareJoined};
enum {ScenarioQuiet, ScenarioFrames, ScenarioChanged, ScenarioOverflow, ScenarioNoise,
      ScenarioReal, ScenarioBadCRC, ScenarioBadControl, ScenarioSignal, ScenarioFirstFrame,
      ScenarioFirmwareFeedback, ScenarioFrameRecovery, ScenarioHoldFrames,
      ScenarioHoldSignal, ScenarioHoldLost, ScenarioHoldFrameLost, ScenarioHoldMismatches,
      ScenarioFirmwareSignal, ScenarioFirmwareFirstFrame, ScenarioSecondCarrierFrames, ScenarioFirmwareLateRead,
      ScenarioMixedProtocols, ScenarioRealFdxa, ScenarioRealFdxaBadParity};
static atomic_uint ticks;
static atomic_int capture_starts, carrier_starts, firmware_reads, stage_seen, join_started;
static atomic_bool tim1, tim2;
static atomic_bool firmware_active;
static atomic_int insomnia;
static pthread_mutex_t critical = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t gate_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gate_cond = PTHREAD_COND_INITIALIZER;
static int gate_stage;
static int gate_min_carriers;
static bool gate_open;
static unsigned feedback_step, feedback_ack;
static bool pause_first_frame;
static bool fail_mutex, fail_thread, fail_firmware, capture_becomes_busy;
static int scenario;
static uint32_t generated, initial_overflow_frames;
static char lifecycle[128];
static size_t lifecycle_size;
static float frequencies[16];
static uint32_t carrier_times[16], hold_epoch, next_hold_ms;
static FuriHalRfidReadCaptureCallback capture_cb;
static void* capture_context;
static LFRFIDWorkerReadCallback firmware_cb;
static void* firmware_context;
static ProtocolDict* active_dict;
uint32_t SystemCoreClock = 64000000;

static void stage(int value) {
    pthread_mutex_lock(&gate_mutex);
    if(value == gate_stage && atomic_load(&carrier_starts) >= gate_min_carriers) {
        atomic_store(&stage_seen, value);
        pthread_cond_broadcast(&gate_cond);
        while(!gate_open) pthread_cond_wait(&gate_cond, &gate_mutex);
    }
    pthread_mutex_unlock(&gate_mutex);
}
static void record(char value) {
    assert(lifecycle_size + 1 < sizeof(lifecycle));
    lifecycle[lifecycle_size++] = value;
    lifecycle[lifecycle_size] = 0;
}
static void feedback_checkpoint(void) {
    pthread_mutex_lock(&gate_mutex);
    feedback_step++;
    pthread_cond_broadcast(&gate_cond);
    while(feedback_ack < feedback_step) pthread_cond_wait(&gate_cond, &gate_mutex);
    pthread_mutex_unlock(&gate_mutex);
}
static void pair(uint32_t pulse, uint32_t period) {
    assert(capture_cb);
    capture_cb(true, pulse, capture_context);
    capture_cb(false, period, capture_context);
}
static void generate(void) {
    if(!capture_cb) return;
    stage(StageReading);
    switch(scenario) {
    case ScenarioHoldFrames:
    case ScenarioHoldFrameLost: {
        uint32_t elapsed = atomic_load(&ticks) - hold_epoch;
        if(pause_first_frame && generated == 1 && elapsed >= 5500) {
            pause_first_frame = false; feedback_checkpoint();
        }
        unsigned limit = scenario == ScenarioHoldFrames ? 4 : 3;
        if(carrier_starts == 1 && generated < limit && elapsed >= 4900u + generated * 1200u) {
            pair(128, 256); generated++;
        }
        break;
    }
    case ScenarioHoldSignal:
    case ScenarioHoldLost:
        if(carrier_starts == 1 && (uint32_t)(atomic_load(&ticks) - hold_epoch) >= next_hold_ms &&
           (scenario == ScenarioHoldSignal || !generated)) {
            for(unsigned i = 0; i < 64; ++i) pair(128, 256);
            next_hold_ms += 100; generated++;
        }
        break;
    case ScenarioHoldMismatches:
        if(carrier_starts == 1 && (uint32_t)(atomic_load(&ticks) - hold_epoch) >= 4900) {
            pair(128, 256); generated++;
        }
        break;
    case ScenarioFrames:
    case ScenarioChanged:
    case ScenarioFirstFrame:
    case ScenarioSecondCarrierFrames:
    case ScenarioMixedProtocols:
        if(scenario == ScenarioFirstFrame && generated == 1) feedback_checkpoint();
        if(generated < 8) { pair(128, 256); generated++; }
        break;
    case ScenarioOverflow:
    case ScenarioFrameRecovery:
        if(atomic_load(&capture_starts) == 1) {
            if(generated < 3) {
                pair(128, 256);
                generated++;
            } else if(generated == 3) {
                initial_overflow_frames = active_dict->frames;
                if(scenario == ScenarioFrameRecovery) feedback_checkpoint();
                for(unsigned i = 0; i < 600; i++) pair(128, 256);
                generated++;
            }
        } else if(generated < 7) {
            if(scenario == ScenarioFrameRecovery && generated == 4) feedback_checkpoint();
            pair(128, 256);
            generated++;
        }
        break;
    case ScenarioNoise:
        if(generated++ == 0) {
            capture_cb(true, 16, capture_context);
            capture_cb(false, 256, capture_context); /* dropped with noise */
            capture_cb(false, 256, capture_context); /* orphan period */
            capture_cb(true, 128, capture_context);
            capture_cb(true, 128, capture_context); /* duplicate positive */
            capture_cb(false, 256, capture_context);
            pair(128, 128); /* no negative width */
            pair(128, 127); /* avoid unsigned underflow */
            pair(128, 256); /* one complete valid pair */
        }
        break;
    case ScenarioSignal:
        switch(generated++) {
        case 0:
            feedback_checkpoint();
            for(unsigned i = 0; i < 63; i++) pair(128, 256);
            break;
        case 1:
            feedback_checkpoint(); pair(128, 256);
            break;
        case 2:
            feedback_checkpoint();
            for(unsigned i = 0; i < 63; i++) pair(32, 256);
            break;
        case 3:
            feedback_checkpoint(); pair(32, 256);
            break;
        case 4:
            feedback_checkpoint();
            for(unsigned i = 0; i < 64; i++) pair(128, 256);
            break;
        case 5:
            feedback_checkpoint();
            for(unsigned i = 0; i < 600; i++) pair(128, 256);
            break;
        case 6:
            feedback_checkpoint();
            break;
        default:
            break;
        }
        break;
#ifdef PET_REAL_FDXB
    case ScenarioReal:
    case ScenarioBadCRC:
    case ScenarioBadControl:
    case ScenarioRealFdxa:
    case ScenarioRealFdxaBadParity:
        if(pause_first_frame && active_dict->frames == 1 && !generated) {
            generated = 1;
            feedback_checkpoint();
        }
        for(unsigned i = 0; i < 16; i++) {
            const ProtocolBase* encoder = active_dict->encoder_protocol;
            LevelDuration positive = encoder->encoder.yield(active_dict->encoder);
            LevelDuration negative = encoder->encoder.yield(active_dict->encoder);
            assert(level_duration_get_level(positive));
            assert(!level_duration_get_level(negative));
            uint32_t hz = (uint32_t)frequencies[atomic_load(&carrier_starts) - 1];
            uint32_t pulse = (level_duration_get_duration(positive) * 8u * 125000u + hz / 2) / hz;
            uint32_t low = (level_duration_get_duration(negative) * 8u * 125000u + hz / 2) / hz;
            pair(pulse, pulse + low);
        }
        break;
#endif
    default: break;
    }
}

void mock_critical_enter(void) { pthread_mutex_lock(&critical); }
void mock_critical_exit(void) { pthread_mutex_unlock(&critical); }
uint32_t furi_get_tick(void) { return atomic_load(&ticks); }
uint32_t furi_kernel_get_tick_frequency(void) { return 1000; }
void furi_delay_ms(uint32_t ms) {
    atomic_fetch_add(&ticks, ms);
    if(tim1 && !capture_cb) stage(StageStabilize);
    if(!tim1 && (atomic_load(&carrier_starts) || atomic_load(&firmware_reads))) stage(StageDrop);
    generate();
    if(firmware_cb && scenario == ScenarioFrames) {
        LFRFIDWorkerReadCallback cb = firmware_cb;
        firmware_cb = NULL;
        cb(LFRFIDWorkerReadDone, 0, firmware_context);
    }
    if(firmware_cb && scenario == ScenarioFirmwareLateRead) {
        uint32_t elapsed = atomic_load(&ticks) - hold_epoch;
        if(elapsed >= 4900 && !generated++) firmware_cb(LFRFIDWorkerReadSenseCardStart, 0, firmware_context);
        if(elapsed >= 12000) {
            LFRFIDWorkerReadCallback cb = firmware_cb; firmware_cb = NULL;
            cb(LFRFIDWorkerReadDone, 0, firmware_context);
        }
    }
    if(firmware_cb && (scenario == ScenarioFirmwareSignal || scenario == ScenarioFirmwareFirstFrame) &&
       (uint32_t)(atomic_load(&ticks) - hold_epoch) >= 4900) {
        if(!generated++) {
            firmware_cb(LFRFIDWorkerReadSenseStart, PROTOCOL_NO, firmware_context);
            if(scenario == ScenarioFirmwareFirstFrame)
                firmware_cb(LFRFIDWorkerReadSenseCardStart, 0, firmware_context);
        }
    }
    if(firmware_cb && scenario == ScenarioFirmwareFeedback && generated < 8) {
        static const LFRFIDWorkerReadResult events[] = {
            LFRFIDWorkerReadSenseStart, LFRFIDWorkerReadSenseCardStart,
            LFRFIDWorkerReadSenseEnd, LFRFIDWorkerReadSenseCardEnd,
            LFRFIDWorkerReadStartASK, LFRFIDWorkerReadStartPSK,
            LFRFIDWorkerReadDone, LFRFIDWorkerReadDone,
        };
        unsigned event = generated++;
        /* ReadDone without a protocol is ignored; FDX-A (local ID 1) is a validated read. */
        firmware_cb(events[event], event == 6 ? PROTOCOL_NO : event == 7 ? 1 : 0, firmware_context);
        feedback_checkpoint();
    }
    struct timespec pause = {.tv_nsec = 10000};
    nanosleep(&pause, NULL);
}
FuriMutex* furi_mutex_alloc(FuriMutexType type) {
    UNUSED(type);
    if(fail_mutex) return NULL;
    FuriMutex* mutex = calloc(1, sizeof(*mutex));
    assert(mutex && !pthread_mutex_init(&mutex->native, NULL));
    return mutex;
}
FuriStatus furi_mutex_acquire(FuriMutex* mutex, uint32_t timeout) {
    UNUSED(timeout); return pthread_mutex_lock(&mutex->native);
}
FuriStatus furi_mutex_release(FuriMutex* mutex) { return pthread_mutex_unlock(&mutex->native); }
void furi_mutex_free(FuriMutex* mutex) {
    assert(!pthread_mutex_destroy(&mutex->native)); free(mutex);
}
FuriThread* furi_thread_alloc_ex(const char* name, uint32_t stack, FuriThreadCallback cb, void* ctx) {
    UNUSED(name); UNUSED(stack);
    if(fail_thread) return NULL;
    FuriThread* thread = calloc(1, sizeof(*thread));
    assert(thread); thread->callback = cb; thread->context = ctx;
    return thread;
}
static void* thread_entry(void* context) {
    FuriThread* thread = context;
    stage(StageEntry);
    thread->callback(thread->context);
    return NULL;
}
void furi_thread_start(FuriThread* thread) {
    assert(!pthread_create(&thread->native, NULL, thread_entry, thread));
}
bool furi_thread_join(FuriThread* thread) {
    atomic_fetch_add(&join_started, 1);
    assert(!pthread_join(thread->native, NULL)); thread->joined = true; return true;
}
void furi_thread_free(FuriThread* thread) { assert(thread->joined); free(thread); }
bool furi_hal_bus_is_enabled(FuriHalBus bus) { return bus == FuriHalBusTIM1 ? tim1 : tim2; }
void furi_hal_rfid_tim_read_start(float hz, float duty) {
    assert(!tim1 && !tim2 && !firmware_active && duty == 0.5f);
    int index = atomic_fetch_add(&carrier_starts, 1);
    assert(index < (int)COUNT_OF(frequencies)); frequencies[index] = hz;
    carrier_times[index] = atomic_load(&ticks);
    tim1 = true; record('A'); stage(StageCarrier);
}
void furi_hal_rfid_tim_read_stop(void) {
    assert(tim1 && !capture_cb); tim1 = false; record('a');
}
void furi_hal_rfid_pins_reset(void) { assert(!tim1 && !capture_cb); record('p'); }
void furi_hal_rfid_tim_read_capture_start(FuriHalRfidReadCaptureCallback cb, void* context) {
    assert(tim1 && !tim2 && !capture_cb);
    tim2 = true; capture_cb = cb; capture_context = context;
    atomic_fetch_add(&capture_starts, 1); record('C'); stage(StageCapture);
}
void furi_hal_rfid_tim_read_capture_stop(void) {
    assert(tim2 && capture_cb); capture_cb = NULL; capture_context = NULL;
    tim2 = false; record('c');
}
void furi_hal_power_insomnia_enter(void) { assert(atomic_fetch_add(&insomnia, 1) == 0); }
void furi_hal_power_insomnia_exit(void) { assert(atomic_fetch_sub(&insomnia, 1) == 1); }
size_t protocol_dict_get_data_size(ProtocolDict* dict, size_t protocol) {
    assert(protocol <= 1); return protocol ? 5 : dict->size;
}
uint32_t protocol_dict_get_validate_count(ProtocolDict* dict, size_t protocol) {
    UNUSED(dict); assert(protocol <= 1); return 3;
}
void protocol_dict_get_data(ProtocolDict* dict, size_t protocol, uint8_t* data, size_t size) {
    size_t protocol_size = protocol_dict_get_data_size(dict, protocol);
    assert(size >= protocol_size); /* Firmware furi_checks this. */
#ifdef PET_REAL_FDXB
    if(dict->decoders[protocol])
        memcpy(dict->data, real_protocols[protocol]->get_data(dict->decoders[protocol]), protocol_size);
#endif
    memcpy(data, dict->data, protocol_size);
}
void protocol_dict_decoders_start(ProtocolDict* dict) {
    dict->starts++;
    if(capture_becomes_busy) tim2 = true;
    stage(StageDecoder);
#ifdef PET_REAL_FDXB
    for(size_t i = 0; i < COUNT_OF(dict->decoders); ++i)
        if(dict->decoders[i]) real_protocols[i]->decoder.start(dict->decoders[i]);
#endif
}
ProtocolId protocol_dict_decoders_feed(ProtocolDict* dict, bool level, uint32_t duration) {
    dict->feeds++;
#ifdef PET_REAL_FDXB
    if(dict->decoders[0]) {
        /* Like the firmware: every decoder sees every edge; the first ready one wins. */
        ProtocolId ready = PROTOCOL_NO;
        for(size_t i = 0; i < COUNT_OF(dict->decoders); ++i)
            if(real_protocols[i]->decoder.feed(dict->decoders[i], level, duration) && ready == PROTOCOL_NO)
                ready = (ProtocolId)i;
        if(ready != PROTOCOL_NO) dict->frames++;
        return ready;
    }
#endif
    if(scenario == ScenarioSignal || scenario == ScenarioHoldSignal || scenario == ScenarioHoldLost)
        return PROTOCOL_NO;
    assert(duration == 128);
    if(level) return PROTOCOL_NO;
    dict->frames++;
    /* Four equal frames must follow the changed candidate, not just four total. */
    dict->data[0] = scenario == ScenarioHoldMismatches ? (uint8_t)(dict->frames % 2) :
                    scenario == ScenarioChanged && dict->frames >= 3 ? 2 : 1;
    /* Equal payloads under alternating protocols are never repeats. */
    return scenario == ScenarioMixedProtocols ? (ProtocolId)(dict->frames % 2) : dict->protocol;
}
LFRFIDWorker* lfrfid_worker_alloc(ProtocolDict* dict) {
    UNUSED(dict); stage(StageFirmwareAlloc);
    return fail_firmware ? NULL : calloc(1, sizeof(LFRFIDWorker));
}
void lfrfid_worker_free(LFRFIDWorker* worker) {
    assert(!worker->started || worker->joined); record('f'); free(worker);
}
void lfrfid_worker_start_thread(LFRFIDWorker* worker) {
    assert(!tim1 && !tim2 && !atomic_exchange(&firmware_active, true));
    worker->started = true; stage(StageFirmwareStarted);
}
void lfrfid_worker_read_start(LFRFIDWorker* worker, LFRFIDWorkerReadType type, LFRFIDWorkerReadCallback cb, void* ctx) {
#ifdef PET_FIRMWARE_UNLEASHED
    assert(worker->started && type == LFRFIDWorkerReadTypeASK134 && !tim1 && !tim2);
#else
    assert(worker->started && type == LFRFIDWorkerReadTypeASKOnly && !tim1 && !tim2);
#endif
    firmware_cb = cb; firmware_context = ctx;
    atomic_fetch_add(&firmware_reads, 1); stage(StageFirmwareRead);
}
void lfrfid_worker_stop(LFRFIDWorker* worker) { worker->stopped = true; record('s'); }
void lfrfid_worker_stop_thread(LFRFIDWorker* worker) {
    assert(worker->stopped); worker->joined = true; firmware_cb = NULL; firmware_context = NULL; record('j');
    assert(atomic_exchange(&firmware_active, false));
    stage(StageFirmwareJoined);
}

static void reset(void) {
    assert(!tim1 && !tim2 && !capture_cb && !firmware_active);
    assert(atomic_load(&insomnia) == 0);
    atomic_store(&ticks, 0); atomic_store(&capture_starts, 0); atomic_store(&carrier_starts, 0);
    atomic_store(&firmware_reads, 0); atomic_store(&stage_seen, 0); atomic_store(&join_started, 0);
    gate_stage = 0; gate_min_carriers = 0; gate_open = false; fail_mutex = fail_thread = fail_firmware = false;
    capture_becomes_busy = false; scenario = ScenarioQuiet; generated = 0;
    initial_overflow_frames = 0; lifecycle_size = 0; lifecycle[0] = 0;
    firmware_cb = NULL; firmware_context = NULL; SystemCoreClock = 64000000;
    feedback_step = feedback_ack = 0; pause_first_frame = false;
    hold_epoch = 0; next_hold_ms = 4900;
}
static PetScannerStatus await_terminal(PetScanner* scanner) {
    PetScannerStatus status;
    for(unsigned i = 0; i < 20000; i++) {
        pet_scanner_get_status(scanner, &status);
        if(status.cleanup_complete) {
            pet_scanner_stop(scanner);
            assert(atomic_load(&insomnia) == 0);
            return status;
        }
        struct timespec pause = {.tv_nsec = 100000}; nanosleep(&pause, NULL);
    }
    assert(!"scanner failed to terminate"); return status;
}
static PetScannerConfig config(PetScannerMode mode, uint32_t timeout) {
    return (PetScannerConfig){.mode = mode, .dwell_ms = 5000, .timeout_ms = timeout, .diagnostics = true};
}
static PetScanner* allocate(ProtocolDict* dict) {
    memset(dict, 0, sizeof(*dict)); dict->size = 11; active_dict = dict;
    PetScanner* scanner = pet_scanner_alloc(dict); assert(scanner); return scanner;
}
static PetScannerStatus await_feedback(PetScanner* scanner, unsigned step) {
    pthread_mutex_lock(&gate_mutex);
    while(feedback_step < step) pthread_cond_wait(&gate_cond, &gate_mutex);
    pthread_mutex_unlock(&gate_mutex);
    PetScannerStatus status; pet_scanner_get_status(scanner, &status);
    return status;
}
static void release_feedback(unsigned step) {
    pthread_mutex_lock(&gate_mutex);
    feedback_ack = step;
    pthread_cond_broadcast(&gate_cond);
    pthread_mutex_unlock(&gate_mutex);
}
static void* stop_thread(void* context) { pet_scanner_stop(context); return NULL; }
static void* free_thread(void* context) { pet_scanner_free(context); return NULL; }
static void cancel_at(int target, PetScannerMode mode, int min_carriers) {
    reset(); gate_stage = target; gate_min_carriers = min_carriers;
    ProtocolDict dict; PetScanner* scanner = allocate(&dict);
    PetScannerConfig cfg = config(mode, 0); assert(pet_scanner_start(scanner, &cfg));
    pthread_mutex_lock(&gate_mutex);
    while(atomic_load(&stage_seen) != target) pthread_cond_wait(&gate_cond, &gate_mutex);
    pthread_mutex_unlock(&gate_mutex);
    bool free_active = target == StageReading;
    pthread_t stopper;
    assert(!pthread_create(&stopper, NULL, free_active ? free_thread : stop_thread, scanner));
    while(!atomic_load(&join_started)) { struct timespec p = {.tv_nsec = 10000}; nanosleep(&p, NULL); }
    pthread_mutex_lock(&gate_mutex); gate_open = true;
    pthread_cond_broadcast(&gate_cond); pthread_mutex_unlock(&gate_mutex);
    assert(!pthread_join(stopper, NULL));
    assert(!tim1 && !tim2 && !capture_cb && atomic_load(&insomnia) == 0);
    if(free_active) return;
    PetScannerStatus status; pet_scanner_get_status(scanner, &status);
    assert(status.state == PetScannerStopped && status.cleanup_complete);
    ProtocolId id; assert(!pet_scanner_take_result(scanner, &id));
    assert(!tim1 && !tim2 && !capture_cb);
    if(target == StageFirmwareStarted) assert(firmware_reads == 0);
    pet_scanner_stop(scanner); pet_scanner_free(scanner);
}
static void test_config_and_faults(void) {
    reset(); ProtocolDict dict; PetScanner* scanner = allocate(&dict);
    PetScannerConfig cfg = config((PetScannerMode)99, 1000);
    assert(!pet_scanner_start(scanner, &cfg));
    cfg = config(PetScannerAutomatic, 1000); cfg.dwell_ms = 0;
    assert(!pet_scanner_start(scanner, &cfg));
    cfg = config(PetScannerAutoDetect, 1000); cfg.preferred_mode = PetScannerAutomatic;
    assert(!pet_scanner_start(scanner, &cfg));
    cfg.preferred_mode = PetScannerFirmware; cfg.dwell_ms = UINT32_MAX;
    assert(!pet_scanner_start(scanner, &cfg));
    cfg = config(PetScannerNativeFDXB, 1000); dict.size = 10;
    assert(!pet_scanner_start(scanner, &cfg)); dict.size = 11;
    SystemCoreClock = 32000000; assert(!pet_scanner_start(scanner, &cfg)); SystemCoreClock = 64000000;
    fail_thread = true; assert(!pet_scanner_start(scanner, &cfg)); fail_thread = false;
    tim1 = true; assert(pet_scanner_start(scanner, &cfg));
    PetScannerStatus s = await_terminal(scanner); assert(s.state == PetScannerError && tim1 && !lifecycle_size);
    tim1 = false; tim2 = true; assert(pet_scanner_start(scanner, &cfg));
    s = await_terminal(scanner); assert(s.state == PetScannerError && tim2 && !lifecycle_size); tim2 = false;
    capture_becomes_busy = true; assert(pet_scanner_start(scanner, &cfg));
    s = await_terminal(scanner); assert(s.state == PetScannerError && tim2 && !tim1);
    assert(strcmp(lifecycle, "Aap") == 0); tim2 = false;
    pet_scanner_free(scanner);
    reset(); fail_mutex = true; assert(!pet_scanner_alloc(&dict)); assert(!pet_scanner_alloc(NULL));
    reset(); scanner = allocate(&dict); fail_firmware = true;
    cfg = config(PetScannerFirmware, 1000); assert(pet_scanner_start(scanner, &cfg));
    s = await_terminal(scanner); assert(s.state == PetScannerError && s.cleanup_complete);
    pet_scanner_free(scanner);
}
static void test_policy_and_results(void) {
    for(int mode = PetScannerFirmware; mode <= PetScannerAutoDetect; mode++) {
        reset(); scenario = ScenarioFrames;
        ProtocolDict dict; PetScanner* scanner = allocate(&dict);
        PetScannerConfig cfg = config((PetScannerMode)mode, 1000);
        assert(pet_scanner_start(scanner, &cfg));
        assert(!pet_scanner_start(scanner, &cfg));
        ProtocolDict other_dict = {.size = 11}; PetScanner* other = pet_scanner_alloc(&other_dict);
        assert(!pet_scanner_start(other, &cfg)); pet_scanner_free(other);
        PetScannerStatus s = await_terminal(scanner);
        assert(s.state == PetScannerDetected && s.validated_detections == 1 && s.cleanup_complete);
        uint32_t expected_hz = (mode == PetScannerFirmware || mode == PetScannerAutoDetect) ?
            PET_FIRMWARE_CARRIER_HZ : (mode == PetScannerNativeFDXB ? 134200u : 125000u);
        assert(s.requested_hz == expected_hz);
        assert(s.timer_clock_hz == 64000000 && s.prescaler == 0);
        assert(s.autoreload == (s.requested_hz == 125000 ? 511u : 475u));
        assert(s.compare == (s.requested_hz == 125000 ? 255u : 237u));
        assert(fabs(s.calculated_hz - (s.requested_hz == 125000 ? 125000.0 : 134453.781512605)) < 0.001);
        assert(s.time_to_first_ms <= s.scan_duration_ms);
        ProtocolId id = -1; assert(pet_scanner_take_result(scanner, &id) && id == 0);
        assert(!pet_scanner_take_result(scanner, &id));
        if(mode == PetScannerFirmware || mode == PetScannerAutoDetect) {
            assert(strcmp(lifecycle, "sjf") == 0 && !carrier_starts && s.active_mode == PetScannerFirmware);
            assert(s.configurations[PetScannerFirmware].attempts == 1);
        } else {
            assert(dict.frames == 4 && s.decoder_events == 4 && strcmp(lifecycle, "ACcap") == 0);
            assert(s.active_mode == (mode == PetScannerAutomatic ? PetScannerNativeStandard : (PetScannerMode)mode));
            assert(s.configurations[s.active_mode].decoder_events == 4);
            assert(s.configurations[s.active_mode].decoded_matches == 3);
            assert(s.configurations[s.active_mode].acquisition_events == s.acquisition_events);
        }
        scenario = ScenarioQuiet; cfg.timeout_ms = 250; cfg.diagnostics = false;
        assert(pet_scanner_start(scanner, &cfg));
        s = await_terminal(scanner);
        assert(s.state == PetScannerTimedOut && s.validated_detections == 0);
        assert(!s.signal_sensed && !s.frame_sensed);
        assert(!pet_scanner_take_result(scanner, &id));
        pet_scanner_free(scanner);
    }
    /* Native modes report any validated dictionary protocol: FDX-A is local ID 1. */
    for(int mode = PetScannerNativeFDXB; mode <= PetScannerNativeStandard; mode++) {
        reset(); scenario = ScenarioFrames;
        ProtocolDict dict; PetScanner* scanner = allocate(&dict); dict.protocol = 1;
        PetScannerConfig cfg = config((PetScannerMode)mode, 1000);
        assert(pet_scanner_start(scanner, &cfg));
        PetScannerStatus s = await_terminal(scanner);
        assert(s.state == PetScannerDetected && dict.frames == 4 && s.decoder_events == 4);
        ProtocolId id = -1; assert(pet_scanner_take_result(scanner, &id) && id == 1);
        reset(); scenario = ScenarioMixedProtocols; dict.frames = 0;
        assert(pet_scanner_start(scanner, &cfg));
        s = await_terminal(scanner);
        assert(s.state == PetScannerTimedOut && dict.frames == 8 && s.decoder_events == 8);
        assert(!s.configurations[mode].decoded_matches && !pet_scanner_take_result(scanner, &id));
        pet_scanner_free(scanner);
    }
    reset(); ProtocolDict dict; PetScanner* scanner = allocate(&dict);
    PetScannerConfig cfg = config(PetScannerAutomatic, 10400);
    assert(pet_scanner_start(scanner, &cfg)); PetScannerStatus s = await_terminal(scanner);
    assert(s.state == PetScannerTimedOut && s.frequency_switches == 2 && carrier_starts == 3);
    assert(frequencies[0] == 125000 && frequencies[1] == 134200 && frequencies[2] == 125000);
    assert(strcmp(lifecycle, "ACcapACcapAap") == 0); pet_scanner_free(scanner);
    reset(); scanner = allocate(&dict); cfg = config(PetScannerNativeStandard, 950);
    atomic_store(&ticks, UINT32_MAX - 500u); assert(pet_scanner_start(scanner, &cfg));
    s = await_terminal(scanner); assert(s.state == PetScannerTimedOut && s.scan_duration_ms >= 950);
    assert(carrier_starts == 1); pet_scanner_free(scanner);
}
static void test_carrier_only(void) {
    reset();
    ProtocolDict dict; PetScanner* scanner = allocate(&dict);
    assert(pet_scanner_carrier_start(scanner, 125000));
    PetScannerStatus s; pet_scanner_get_status(scanner, &s);
    assert(s.state == PetScannerReading && s.requested_hz == 125000 && !s.cleanup_complete);
    assert(tim1 && !tim2 && !capture_cb && carrier_starts == 1 && frequencies[0] == 125000);
    assert(!pet_scanner_carrier_start(scanner, 125000) && carrier_starts == 1);
    PetScannerConfig cfg = config(PetScannerNativeFDXB, 0);
    assert(!pet_scanner_start(scanner, &cfg) && tim1); /* The carrier keeps the claim. */
    pet_scanner_stop(scanner); pet_scanner_get_status(scanner, &s);
    assert(!tim1 && s.state == PetScannerStopped && s.cleanup_complete && !strcmp(lifecycle, "Aap"));
    tim2 = true;
    assert(!pet_scanner_carrier_start(scanner, 134200));
    pet_scanner_get_status(scanner, &s);
    assert(s.state == PetScannerError && strstr(s.error, "busy") && !tim1 && carrier_starts == 1);
    tim2 = false; /* A refused start must release the claim. */
    assert(pet_scanner_carrier_start(scanner, 134200) && frequencies[1] == 134200);
    pet_scanner_stop(scanner); assert(!tim1);
    pet_scanner_free(scanner);
}
static void test_carrier_hold(void) {
    const int cases[] = {ScenarioHoldFrames, ScenarioHoldSignal, ScenarioHoldLost, ScenarioHoldFrameLost};
    for(unsigned wrap = 0; wrap < 2; ++wrap) {
        for(unsigned i = 0; i < COUNT_OF(cases); ++i) {
            reset(); scenario = cases[i];
            if(wrap) { hold_epoch = UINT32_MAX - 5000u; atomic_store(&ticks, hold_epoch); }
            ProtocolDict dict; PetScanner* scanner = allocate(&dict);
            PetScannerConfig cfg = config(PetScannerAutomatic, 10000);
            assert(pet_scanner_start(scanner, &cfg));
            PetScannerStatus s = await_terminal(scanner);
            if(scenario == ScenarioHoldFrames) {
                assert(s.state == PetScannerDetected && s.decoder_events == 4 && s.validated_detections == 1);
                assert(carrier_starts == 1 && s.frequency_switches == 0 && s.time_to_first_ms >= 8500);
            } else {
                assert(s.state == PetScannerTimedOut && !s.validated_detections && s.frequency_switches == 1);
                uint32_t switched = carrier_times[1] - hold_epoch;
                uint32_t expected = scenario == ScenarioHoldFrameLost ? 9350 : 5050;
                assert(switched >= expected && switched < expected + 10);
                assert(frequencies[0] == 125000 && frequencies[1] == 134200);
            }
            assert(s.cleanup_complete && !tim1 && !tim2);
            pet_scanner_free(scanner);
        }
    }
    reset(); scenario = ScenarioHoldFrameLost; pause_first_frame = true;
    ProtocolDict dict; PetScanner* scanner = allocate(&dict);
    PetScannerConfig cfg = config(PetScannerAutomatic, 10000);
    assert(pet_scanner_start(scanner, &cfg));
    PetScannerStatus s = await_feedback(scanner, 1);
    assert(s.state == PetScannerReading && s.decoder_events == 1 && !s.frequency_switches);
    release_feedback(1); pet_scanner_stop(scanner); pet_scanner_get_status(scanner, &s);
    assert(s.state == PetScannerStopped && s.cleanup_complete && !tim1 && !tim2);
    pet_scanner_free(scanner);

    for(unsigned wrap = 0; wrap < 2; ++wrap) {
        reset(); scenario = ScenarioHoldMismatches;
        if(wrap) { hold_epoch = UINT32_MAX - 7000u; atomic_store(&ticks, hold_epoch); }
        scanner = allocate(&dict); cfg = config(PetScannerAutoDetect, 11500);
        cfg.preferred_mode = PET_FIRMWARE_CARRIER_HZ == 134200u ?
            PetScannerNativeStandard : PetScannerNativeFDXB;
        assert(pet_scanner_start(scanner, &cfg));
        s = await_terminal(scanner);
        assert(s.state == PetScannerTimedOut && !s.validated_detections && s.frequency_switches == 1);
        assert(firmware_reads == 1 && carrier_starts == 1);
        assert(s.configurations[cfg.preferred_mode].duration_ms >= 10000 &&
               s.configurations[cfg.preferred_mode].duration_ms < 10010);
        assert(s.configurations[cfg.preferred_mode].decoder_events > 100);
        assert(!s.configurations[cfg.preferred_mode].decoded_matches);
        assert(s.cleanup_complete && !tim1 && !tim2 && !firmware_active);
        pet_scanner_free(scanner);
    }
}

static void test_noise_change_overflow(void) {
    int cases[] = {ScenarioNoise, ScenarioChanged, ScenarioOverflow};
    for(size_t i = 0; i < COUNT_OF(cases); i++) {
        reset(); scenario = cases[i]; ProtocolDict dict; PetScanner* scanner = allocate(&dict);
        PetScannerConfig cfg = config(PetScannerNativeFDXB, 1600);
        assert(pet_scanner_start(scanner, &cfg)); PetScannerStatus s = await_terminal(scanner);
        if(scenario == ScenarioNoise) {
            assert(s.state == PetScannerTimedOut && dict.feeds == 2 && dict.frames == 1);
            assert(s.acquisition_events == 12);
        } else if(scenario == ScenarioChanged) {
            assert(s.state == PetScannerDetected && dict.frames == 6 && dict.data[0] == 2);
        } else {
            assert(initial_overflow_frames == 3 && s.overruns == 88 && capture_starts == 2);
            assert(s.state == PetScannerTimedOut && dict.frames == 6 && s.validated_detections == 0);
            assert(strcmp(lifecycle, "ACcapACcap") == 0);
        }
        pet_scanner_free(scanner);
    }
}

static void test_signal_feedback(void) {
    reset(); scenario = ScenarioSignal;
    ProtocolDict dict; PetScanner* scanner = allocate(&dict);
    PetScannerConfig cfg = config(PetScannerNativeFDXB, 1500);
    assert(pet_scanner_start(scanner, &cfg));
    const bool expected[] = {false, false, true, true, false, true, false};
    for(unsigned i = 0; i < COUNT_OF(expected); i++) {
        PetScannerStatus s = await_feedback(scanner, i + 1);
        assert(s.state == PetScannerReading && s.signal_sensed == expected[i]);
        assert(!s.frame_sensed && !s.decoder_events && !s.validated_detections);
        if(i == 0) assert(!s.acquisition_events);
        if(i == 6) assert(s.overruns == 88 && capture_starts == 2);
        ProtocolId id; assert(!pet_scanner_take_result(scanner, &id));
        release_feedback(i + 1);
    }
    PetScannerStatus s = await_terminal(scanner);
    assert(s.state == PetScannerTimedOut && !s.signal_sensed && !s.frame_sensed);
    pet_scanner_free(scanner);

    reset(); scenario = ScenarioFirstFrame; scanner = allocate(&dict);
    cfg = config(PetScannerNativeFDXB, 10000);
    atomic_store(&ticks, UINT32_MAX - 500u);
    assert(pet_scanner_start(scanner, &cfg));
    s = await_feedback(scanner, 1);
    assert(s.state == PetScannerReading && s.frame_sensed && !s.signal_sensed);
    assert(s.decoder_events == 1 && !s.validated_detections);
    ProtocolId id; assert(!pet_scanner_take_result(scanner, &id));
    atomic_fetch_add(&ticks, 1500u);
    pet_scanner_get_status(scanner, &s);
    assert(s.frame_sensed); /* Fresh feedback survives tick wrap; mock acquisition has already advanced time. */
    atomic_fetch_add(&ticks, 500u);
    pet_scanner_get_status(scanner, &s);
    assert(!s.frame_sensed && s.decoder_events == 1 && !s.validated_detections);
    release_feedback(1);
    s = await_terminal(scanner);
    assert(s.state == PetScannerDetected && s.decoder_events == 4);
    pet_scanner_free(scanner);

    reset(); scenario = ScenarioFrameRecovery; scanner = allocate(&dict);
    cfg = config(PetScannerNativeFDXB, 1500);
    assert(pet_scanner_start(scanner, &cfg));
    s = await_feedback(scanner, 1);
    assert(s.state == PetScannerReading && s.frame_sensed && s.decoder_events == 3);
    assert(!s.validated_detections);
    release_feedback(1);
    s = await_feedback(scanner, 2);
    assert(s.state == PetScannerReading && !s.frame_sensed && !s.signal_sensed);
    assert(s.decoder_events == 3 && s.overruns == 88 && capture_starts == 2);
    release_feedback(2);
    s = await_terminal(scanner);
    assert(s.state == PetScannerTimedOut && s.decoder_events == 6 && !s.validated_detections);
    pet_scanner_free(scanner);
}

static void test_firmware_feedback(void) {
    reset(); scenario = ScenarioFirmwareFeedback;
    ProtocolDict dict; PetScanner* scanner = allocate(&dict);
    PetScannerConfig cfg = config(PetScannerFirmware, 1000);
    assert(pet_scanner_start(scanner, &cfg));
    const bool signal[] = {true, true, false, false, false, false, false, false};
    const bool frame[] = {false, true, true, false, false, false, false, false};
    for(unsigned i = 0; i < COUNT_OF(signal); i++) {
        PetScannerStatus s = await_feedback(scanner, i + 1);
        assert(s.state == PetScannerReading && s.signal_sensed == signal[i]);
        assert(s.frame_sensed == frame[i]);
        assert(!s.acquisition_events && !s.decoder_events && !s.validated_detections);
        ProtocolId id; assert(!pet_scanner_take_result(scanner, &id));
        release_feedback(i + 1);
    }
    PetScannerStatus s = await_terminal(scanner);
    assert(s.state == PetScannerDetected && s.validated_detections == 1);
    assert(!s.signal_sensed && !s.frame_sensed);
    ProtocolId id; assert(pet_scanner_take_result(scanner, &id) && id == 1);
    pet_scanner_free(scanner);
}

static void test_auto_detect(void) {
    for(unsigned wrap = 0; wrap < 2; ++wrap) {
        for(PetScannerMode preferred = PetScannerFirmware; preferred <= PetScannerNativeStandard; ++preferred) {
            reset();
            if(wrap) atomic_store(&ticks, UINT32_MAX - 2000u);
            ProtocolDict dict; PetScanner* scanner = allocate(&dict);
            PetScannerConfig cfg = config(PetScannerAutoDetect, 10400);
            cfg.preferred_mode = preferred;
            assert(pet_scanner_start(scanner, &cfg));
            PetScannerStatus s = await_terminal(scanner);
            assert(s.state == PetScannerTimedOut && s.frequency_switches == 2 && s.cleanup_complete);
            const PetScannerMode fallback = PET_FIRMWARE_CARRIER_HZ == 134200u ?
                PetScannerNativeStandard : PetScannerNativeFDXB;
            const uint32_t fallback_hz = fallback == PetScannerNativeFDXB ? 134200u : 125000u;
            if(preferred == PetScannerFirmware) {
                assert(firmware_reads == 2 && carrier_starts == 1 && frequencies[0] == fallback_hz);
                assert(s.active_mode == PetScannerFirmware);
                assert(strcmp(lifecycle, "sjfACcapsjf") == 0);
            } else if(preferred == fallback) {
                assert(carrier_starts == 2 && firmware_reads == 1);
                assert(frequencies[0] == fallback_hz && frequencies[1] == fallback_hz);
                assert(s.active_mode == fallback);
                assert(strcmp(lifecycle, "ACcapsjfAap") == 0);
            } else {
                assert(carrier_starts == 2 && firmware_reads == 1);
                assert(frequencies[0] == (preferred == PetScannerNativeFDXB ? 134200u : 125000u) &&
                    frequencies[1] == fallback_hz);
                assert(s.active_mode == PetScannerFirmware);
                assert(strcmp(lifecycle, "ACcapACcapsjf") == 0);
            }
            uint32_t duration = 0;
            for(unsigned i = 0; i < 3; ++i) duration += s.configurations[i].duration_ms;
            assert(duration + 100 == s.scan_duration_ms); /* Two field-drop intervals. */
            assert(!tim1 && !tim2 && !firmware_active);
            pet_scanner_free(scanner);
        }
    }
    for(int activity = ScenarioFirmwareSignal; activity <= ScenarioFirmwareFirstFrame; ++activity) {
        reset(); scenario = activity;
        ProtocolDict dict; PetScanner* scanner = allocate(&dict);
        PetScannerConfig cfg = config(PetScannerAutoDetect, 8000);
        assert(pet_scanner_start(scanner, &cfg));
        PetScannerStatus s = await_terminal(scanner);
        uint32_t expected = activity == ScenarioFirmwareSignal ? 5050 : 6950;
        assert(s.state == PetScannerTimedOut && s.frequency_switches == 1 && carrier_starts == 1);
        assert(carrier_times[0] >= expected && carrier_times[0] < expected + 10);
        assert(!s.configurations[PetScannerFirmware].acquisition_events);
        assert(s.configurations[PetScannerFirmware].decoder_events ==
               (activity == ScenarioFirmwareFirstFrame ? 1u : 0u));
        assert(!s.configurations[PetScannerFirmware].decoded_matches);
        pet_scanner_free(scanner);
    }
    for(PetScannerMode preferred = PetScannerFirmware; preferred <= PetScannerNativeStandard; ++preferred) {
        reset(); scenario = preferred == PetScannerFirmware ? ScenarioSecondCarrierFrames : ScenarioFrames;
        ProtocolDict dict; PetScanner* scanner = allocate(&dict);
        PetScannerConfig cfg = config(PetScannerAutoDetect, 7000); cfg.preferred_mode = preferred;
        assert(pet_scanner_start(scanner, &cfg));
        PetScannerStatus s = await_terminal(scanner);
        PetScannerMode fallback = PET_FIRMWARE_CARRIER_HZ == 134200u ? PetScannerNativeStandard : PetScannerNativeFDXB;
        PetScannerMode winner = preferred == PetScannerFirmware ? fallback : preferred;
        assert(s.state == PetScannerDetected && s.active_mode == winner && s.decoder_events == 4);
        assert(s.frequency_switches == (preferred == PetScannerFirmware ? 1u : 0u));
        assert(s.configurations[winner].decoded_matches == 3);
        assert(s.time_to_first_ms < (preferred == PetScannerFirmware ? 6000u : cfg.dwell_ms));
        pet_scanner_free(scanner);
    }
}

static void test_uninterrupted_firmware(void) {
    for(unsigned wrap = 0; wrap < 2; ++wrap) {
        reset(); scenario = ScenarioFirmwareLateRead;
        if(wrap) { hold_epoch = UINT32_MAX - 7000u; atomic_store(&ticks, hold_epoch); }
        ProtocolDict dict; PetScanner* scanner = allocate(&dict);
        PetScannerConfig cfg = config(PetScannerFirmware, 20000);
        cfg.preferred_mode = PetScannerNativeFDXB; /* Learning must not redirect firmware mode. */
        assert(pet_scanner_start(scanner, &cfg));
        PetScannerStatus s = await_terminal(scanner);
        assert(s.state == PetScannerDetected && s.time_to_first_ms >= 12000);
        assert(s.active_mode == PetScannerFirmware && !s.frequency_switches && !carrier_starts);
        assert(firmware_reads == 1 && s.configurations[PetScannerFirmware].attempts == 1);
        assert(s.cleanup_complete && !tim1 && !tim2 && !firmware_active);
        ProtocolId protocol; assert(pet_scanner_take_result(scanner, &protocol) && protocol == 0);
        pet_scanner_free(scanner);
    }
}

#ifdef PET_REAL_FDXB
/* Only rendering/storage dependencies are stubbed. Encoder, decoder, CRC and
 * bit operations come unmodified from the pinned firmware source at test time. */
void* furi_record_open(const char* name) { UNUSED(name); return NULL; }
void furi_record_close(const char* name) { UNUSED(name); }
FuriString* furi_string_alloc(void) { return NULL; }
void furi_string_free(FuriString* string) { UNUSED(string); }
const char* furi_string_get_cstr(FuriString* string) { UNUSED(string); return ""; }
void furi_string_printf(FuriString* string, const char* format, ...) { UNUSED(string); UNUSED(format); }
void furi_string_cat_printf(FuriString* string, const char* format, ...) { UNUSED(string); UNUSED(format); }
void furi_string_cat(FuriString* string, const char* value) { UNUSED(string); UNUSED(value); }
bool iso_3166_get_full_name(void* storage, uint16_t code, FuriString* string) { UNUSED(storage); UNUSED(code); UNUSED(string); return false; }
bool iso_3166_get_two_letter(void* storage, uint16_t code, FuriString* string) { UNUSED(storage); UNUSED(code); UNUSED(string); return false; }
int furi_hal_rtc_get_locale_units(void) { return 0; }
static void test_real_decoder(void) {
    static const uint8_t fdxb[11] = {0xDE,0xC0,0,0,0x2F,0xB8,0,1,0,0,0};
    /* FDX-A bytes carry odd parity in bit 7; 0x33 has even parity and must be rejected. */
    static const uint8_t fdxa[5] = {0x01,0x23,0xB3,0x67,0x89};
    static const uint8_t fdxa_bad_parity[5] = {0x01,0x23,0x33,0x67,0x89};
    const int kinds[] = {ScenarioReal, ScenarioBadCRC, ScenarioBadControl, ScenarioRealFdxa, ScenarioRealFdxaBadParity};
    for(unsigned k = 0; k < COUNT_OF(kinds); k++) {
    for(PetScannerMode mode = PetScannerNativeFDXB; mode <= PetScannerNativeStandard; ++mode) {
        int kind = kinds[k];
        reset(); scenario = kind; ProtocolDict dict; PetScanner* scanner = allocate(&dict);
        ProtocolId expected_id = kind >= ScenarioRealFdxa ? 1 : 0;
        const uint8_t* expected = expected_id ? (kind == ScenarioRealFdxa ? fdxa : fdxa_bad_parity) : fdxb;
        size_t size = expected_id ? sizeof(fdxa) : sizeof(fdxb);
        bool valid = kind == ScenarioReal || kind == ScenarioRealFdxa;
        /* Both real decoders see every capture, as in the app's dictionary. */
        for(size_t i = 0; i < COUNT_OF(dict.decoders); ++i) dict.decoders[i] = real_protocols[i]->alloc();
        dict.encoder_protocol = real_protocols[expected_id];
        dict.encoder = dict.encoder_protocol->alloc();
        memcpy(dict.encoder_protocol->get_data(dict.encoder), expected, size);
        assert(dict.encoder_protocol->encoder.start(dict.encoder));
        /* These fields are only used by a test fixture to corrupt over-air bits.
         * The decoder itself remains the real, unmodified firmware function. */
        if(kind == ScenarioBadCRC || kind == ScenarioBadControl) {
            struct EncoderLayout { bool last_short, last_level; size_t encoded_index; uint8_t encoded[18]; };
            struct EncoderLayout* encoder = dict.encoder;
            unsigned bit = kind == ScenarioBadCRC ? 84u : 11u;
            encoder->encoded[bit / 8] ^= (uint8_t)(1u << (7u - bit % 8));
        }
        PetScannerConfig cfg = config(mode, 2000);
        pause_first_frame = valid;
        assert(pet_scanner_start(scanner, &cfg));
        if(valid) {
            PetScannerStatus first = await_feedback(scanner, 1);
            assert(first.state == PetScannerReading && first.frame_sensed);
            assert(first.decoder_events == 1 && !first.validated_detections);
            ProtocolId id; assert(!pet_scanner_take_result(scanner, &id));
            release_feedback(1);
        }
        PetScannerStatus s = await_terminal(scanner);
        if(valid) {
            assert(s.state == PetScannerDetected && dict.frames == 4);
            assert(memcmp(dict.data, expected, size) == 0);
            ProtocolId id; assert(pet_scanner_take_result(scanner, &id) && id == expected_id);
        } else {
            assert(s.state == PetScannerTimedOut && dict.frames == 0 && s.validated_detections == 0);
            assert(!s.decoder_events && !s.frame_sensed);
        }
        for(size_t i = 0; i < COUNT_OF(dict.decoders); ++i) real_protocols[i]->free(dict.decoders[i]);
        dict.encoder_protocol->free(dict.encoder);
        pet_scanner_free(scanner);
    }
    }
}
#endif

int main(void) {
    test_config_and_faults(); test_policy_and_results(); test_noise_change_overflow();
    test_signal_feedback(); test_firmware_feedback(); test_auto_detect();
    test_carrier_hold(); test_carrier_only();
    test_uninterrupted_firmware();
    for(int stage_id = StageEntry; stage_id <= StageReading; stage_id++) cancel_at(stage_id, PetScannerNativeFDXB, 0);
    for(int stage_id = StageFirmwareAlloc; stage_id <= StageFirmwareRead; stage_id++) cancel_at(stage_id, PetScannerFirmware, 0);
    cancel_at(StageDrop, PetScannerAutomatic, 1);
    cancel_at(StageCarrier, PetScannerAutomatic, 2);
    cancel_at(StageCapture, PetScannerAutomatic, 2);
    cancel_at(StageFirmwareJoined, PetScannerAutoDetect, 0);
    cancel_at(StageDrop, PetScannerAutoDetect, 0);
    cancel_at(StageCarrier, PetScannerAutoDetect, 1);
    cancel_at(StageCapture, PetScannerAutoDetect, 1);
    cancel_at(StageFirmwareRead, PetScannerAutoDetect, 1);
#ifdef PET_REAL_FDXB
    test_real_decoder();
    puts("native scanner: pinned firmware FDX-B/FDX-A timings, CRC, control and parity rejection passed");
#endif
    puts("native scanner: HAL seams, cancellation stages, auto policy, overflow, validation and cleanup passed");
    return 0;
}
