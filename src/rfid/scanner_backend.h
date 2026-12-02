#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <toolbox/protocols/protocol_dict.h>

typedef enum {
    PetScannerFirmware,
    PetScannerNativeFDXB,
    PetScannerNativeStandard,
    PetScannerAutomatic,
} PetScannerMode;

typedef struct {
    PetScannerMode mode;
    uint32_t dwell_ms;
    uint32_t timeout_ms; /* Zero means scan until a result or explicit stop. */
    bool diagnostics;
} PetScannerConfig;

typedef enum {
    PetScannerIdle,
    PetScannerStarting,
    PetScannerReading,
    PetScannerSwitching,
    PetScannerDetected,
    PetScannerTimedOut,
    PetScannerStopped,
    PetScannerError,
} PetScannerState;

typedef struct {
    PetScannerMode mode;
    uint32_t requested_hz;
    double calculated_hz; /* Pinned HAL calculation, not a physical measurement. */
    uint32_t timer_clock_hz;
    uint32_t prescaler;
    uint32_t autoreload;
    uint32_t compare;
    uint32_t scan_duration_ms;
    uint32_t acquisition_events;
    uint32_t decoder_events;
    uint32_t validated_detections;
    uint32_t time_to_first_ms;
    uint32_t frequency_switches;
    uint32_t overruns;
    char error[80];
    bool cleanup_complete;
    bool signal_sensed; /* Qualified pulse/period activity, not a decoded chip. */
    bool frame_sensed; /* First valid frame, before repeated-frame validation. */
    PetScannerState state;
} PetScannerStatus;

typedef struct PetScanner PetScanner;

/* The dictionary must contain only firmware FDX-B at local protocol zero.
 * Its ownership remains with the caller. Do not access it until stop has joined.
 * Lifecycle methods run on the owning UI thread; status/result polling is safe. */
PetScanner* pet_scanner_alloc(ProtocolDict* dict);
bool pet_scanner_start(PetScanner* scanner, const PetScannerConfig* config);
void pet_scanner_stop(PetScanner* scanner);
void pet_scanner_free(PetScanner* scanner);
bool pet_scanner_take_result(PetScanner* scanner, ProtocolId* protocol);
void pet_scanner_get_status(PetScanner* scanner, PetScannerStatus* status);
