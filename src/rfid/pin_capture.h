#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Raw ADC bursts from the RFID comparator pin (PC5, ADC1 channel 14) for offline
 * analysis. Formatting and statistics only: no HAL access.
 * One CSV row per burst. samples and offsets are space-separated lists. */

#define PET_PIN_SAMPLES 512u
/* The app configures the ADC to match these columns: 2.048 V scale, 24.5-clock
 * sample time, no oversampling, 12-bit counts. */
#define PET_PIN_ADC_SCALE_MV 2048u
#define PET_PIN_ADC_SAMPLE_CLOCKS "24.5"
/* Counts at or below this are reported as the low rail. */
#define PET_PIN_LOW_RAIL 8u

typedef bool (*PetPinWrite)(const char* text, size_t size, void* context);

typedef enum {
    PetPinSourceOff, /* No carrier, comparator or decoder. */
    PetPinSourceCarrier, /* Carrier only: no comparator capture, no decoder. */
    PetPinSourceReader, /* The firmware reader Scan Pet uses. */
} PetPinSource;

typedef struct {
    uint32_t run_epoch; /* RTC seconds at condition start; 0 when the RTC is unset. */
    uint32_t run_seq; /* Increments for each condition run in one app session. */
    const char* condition; /* Fixed slug without commas or quotes. */
    PetPinSource source;
    uint32_t carrier_hz; /* 0 when the carrier is off. */
    uint32_t burst; /* Index within this source segment. */
    uint32_t source_ms; /* Since this source last (re)started. */
    uint32_t decodes; /* Validated reader results in this segment so far. */
    bool frame_sensed;
    uint32_t cpu_hz; /* Cycle-counter clock for offsets. */
} PetPinBurst;

typedef struct {
    uint16_t min;
    uint16_t p2;
    uint16_t p50;
    uint16_t p98;
    uint16_t max;
    uint16_t low_rail; /* Samples at or below PET_PIN_LOW_RAIL. */
} PetPinStats;

const char* pet_pin_source_name(PetPinSource source);

bool pet_pin_write_header(PetPinWrite write, void* context);

/* offsets[i] is the cycle count from the burst start to sample i's conversion start.
 * Returns false as soon as write fails. */
bool pet_pin_write_burst(
    const PetPinBurst* burst,
    const uint16_t* samples,
    const uint32_t* offsets,
    size_t count,
    PetPinWrite write,
    void* context);

/* Sorts samples in place. count must be at least 1. p2/p98 use index (count-1)*p/100;
 * p50 is the upper median. */
void pet_pin_stats(uint16_t* samples, size_t count, PetPinStats* out);

/* Sorts values in place. Returns the upper median, or 0 when count is 0. */
uint16_t pet_pin_median(uint16_t* values, size_t count);
