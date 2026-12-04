#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <toolbox/protocols/protocol_dict.h>
#include "firmware_target.h"

typedef enum {
    PetScannerFirmware = 0,
    PetScannerNativeFDXB = 1,
    PetScannerNativeStandard = 2,
    PetScannerAutomatic = 3,
    PetScannerAutoDetect = 4,
} PetScannerMode;

typedef struct {
    PetScannerMode mode;
    uint32_t dwell_ms;
    uint32_t timeout_ms; /* Zero means scan until a result or explicit stop. */
    bool diagnostics;
    PetScannerMode preferred_mode; /* AutoDetect only: firmware125/native134/native125. */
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

/* Indexed by concrete mode 0..2. Duration includes startup and teardown.
 * Native counts capture callbacks, validated decoder frames and matching repeats.
 * Firmware exports only first-frame SenseCardStart, not every decoded frame.
 * Firmware acquisition_events/decoded_matches are unavailable and remain zero.
 * Neither backend exports partial-frame, CRC-failure, RSSI or field-strength data. */
typedef struct {
    uint32_t duration_ms;
    uint32_t acquisition_events;
    uint32_t decoder_events;
    uint32_t attempts;
    uint32_t decoded_matches;
} PetScannerConfigurationStats;

typedef struct {
    PetScannerMode mode;
    PetScannerMode active_mode; /* Concrete 0..2; retained after successful cleanup. */
    PetScannerConfigurationStats configurations[3];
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
    bool frame_sensed; /* Decoder-accepted frame within 2s, not repeated-ID validation. */
    PetScannerState state;
} PetScannerStatus;

typedef struct PetScanner PetScanner;

/* The dictionary must hold firmware FDX-B at local protocol zero. Further protocols
 * (FDX-A) may follow; each payload must fit 11 bytes. A validated read of any of them
 * is reported with its dictionary-local ID. Ownership remains with the caller.
 * Do not access it until stop has joined.
 * Lifecycle methods run on the owning UI thread; status/result polling is safe. */
PetScanner* pet_scanner_alloc(ProtocolDict* dict);
bool pet_scanner_start(PetScanner* scanner, const PetScannerConfig* config);
void pet_scanner_stop(PetScanner* scanner);
/* Carrier only, for pin diagnostics: no comparator capture, decoder or thread.
 * Same claim and busy-timer checks as a scan. State is Reading once the carrier
 * runs. pet_scanner_stop turns it off and resets the pins. */
bool pet_scanner_carrier_start(PetScanner* scanner, uint32_t hz);
void pet_scanner_free(PetScanner* scanner);
bool pet_scanner_take_result(PetScanner* scanner, ProtocolId* protocol);
void pet_scanner_get_status(PetScanner* scanner, PetScannerStatus* status);
