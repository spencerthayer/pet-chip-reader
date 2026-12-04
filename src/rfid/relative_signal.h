#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Relative modulation swing for one device and tag. Not RSSI and not distance.
 * 0% is the opening carrier swing. 100% is the pin's full stated range. */

#define PET_SIGNAL_CAL_BURSTS 8
/* 12-bit counts across 1.24 V on the 2.048 V ADC scale. */
#define PET_SIGNAL_FULL_SCALE 2479

typedef struct {
    uint16_t floor_pp;
    uint16_t ceil_pp;
    uint16_t last_pp;
    float smoothed; /* 0..100 */
    bool seen;
    uint8_t cal_count;
    uint16_t cal[PET_SIGNAL_CAL_BURSTS];
} PetRelativeSignal;

void pet_signal_reset(PetRelativeSignal* signal);

/* Sorts samples. Needs at least 50. Returns 98th percentile minus 2nd, or 0. */
uint16_t pet_signal_peak_to_peak(uint16_t* samples, size_t count);

/* 100 * clamp((ln pp - ln floor) / (ln ceil - ln floor), 0, 1). */
float pet_signal_percent(uint16_t pp, uint16_t floor_pp, uint16_t ceil_pp);

/* The first bursts set a frozen floor. The ceiling stays at full scale.
 * smoothed is an exponential average with a 150 ms time constant. */
void pet_signal_observe(PetRelativeSignal* signal, uint16_t pp, uint32_t dt_ms);

/* 0 at 0%. Then one line per 10% band, through 10 at 100%. */
unsigned pet_signal_lines(float percent);
