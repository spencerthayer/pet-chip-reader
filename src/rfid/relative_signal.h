#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Carrier-peak drop for one Flipper. Not RSSI and not distance.
 * The low rail of the unloaded carrier is ignored. 0% means the peak is still
 * at the opening reading. 100% means it has fallen halfway to zero. */

#define PET_SIGNAL_CAL_BURSTS 8
#define PET_SIGNAL_MEDIAN 9
#define PET_SIGNAL_DEADBAND_PERCENT 3

typedef struct {
    uint16_t baseline;
    uint16_t last_peak;
    float smoothed; /* 0..100 */
    bool seen;
    uint8_t cal_count;
    uint16_t cal[PET_SIGNAL_CAL_BURSTS];
    uint16_t recent[PET_SIGNAL_MEDIAN];
    uint8_t recent_count;
    uint8_t recent_at;
} PetRelativeSignal;

void pet_signal_reset(PetRelativeSignal* signal);

/* Sorts samples. Needs at least 50. Returns the 98th percentile, or 0. */
uint16_t pet_signal_carrier_peak(uint16_t* samples, size_t count);

/* 0 at or above the baseline. 100 when the peak has fallen halfway to zero.
 * Drops of PET_SIGNAL_DEADBAND_PERCENT or less stay at 0. */
float pet_signal_percent(uint16_t peak, uint16_t baseline);

/* Opening bursts set the baseline. Later peaks pass a 9-deep median, then a
 * 150 ms average. One short trough does not move the result. */
void pet_signal_observe(PetRelativeSignal* signal, uint16_t peak, uint32_t dt_ms);

/* 0 at 0%. Then one line per 10% band, through 10 at 100%. */
unsigned pet_signal_lines(float percent);
