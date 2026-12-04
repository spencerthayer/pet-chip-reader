#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Chip bit-timing on the RFID receive pin (PC5, ADC channel 14). Not RSSI or distance.
 *
 * The comparator that feeds the decoder switches near 1/2 VREFINT (about 0.606 V,
 * 1212 counts on the 2.048 V ADC scale). A coupled FDX-B chip makes the pin cross that
 * level every half-bit (16 carrier cycles) or bit (32 cycles). Motion and contact
 * transients cross it too, but at irregular spacing. Each burst's score counts the
 * crossing gaps that fit chip timing, weighted by how clean the fit is.
 *
 * On recorded cat and desk bursts: no desk or hand control burst scored above 0.8.
 * Decoder-frame bursts scored 7, and bursts just before them about 3. */

#define PET_SIGNAL_THRESHOLD 1212u
#define PET_SIGNAL_HYSTERESIS 60u
/* A gap fits when it is within this fraction of a half-bit of 1 or 2 half-bits. */
#define PET_SIGNAL_TOLERANCE 0.2f
/* Score at 0% and at 100%. */
#define PET_SIGNAL_FLOOR 1.0f
#define PET_SIGNAL_FULL 6.0f
#define PET_SIGNAL_SMOOTH_MS 300.f

typedef struct {
    float last_score;
    float smoothed; /* 0..100 */
} PetRelativeSignal;

void pet_signal_reset(PetRelativeSignal* signal);

/* offsets[i] is the cycle count at sample i, at cpu_hz. Returns good^2 / gaps,
 * where gaps are intervals between hysteretic threshold crossings and good gaps
 * fit 1 or 2 half-bits at carrier_hz. 0 with fewer than two crossings. */
float pet_signal_bit_score(
    const uint16_t* samples,
    const uint32_t* offsets,
    size_t count,
    uint32_t cpu_hz,
    uint32_t carrier_hz);

/* Experimental FDX-A FSK half-period timing; not calibrated on a real chip. */
float pet_signal_fdxa_score(
    const uint16_t* samples, const uint32_t* offsets, size_t count,
    uint32_t cpu_hz, uint32_t carrier_hz);

/* 0 at or below PET_SIGNAL_FLOOR, 100 at or above PET_SIGNAL_FULL, linear between. */
float pet_signal_percent(float score);

/* Exponential average of the percent with a PET_SIGNAL_SMOOTH_MS time constant. */
void pet_signal_observe(PetRelativeSignal* signal, float score, uint32_t dt_ms);

/* 0 at 0%. Then one line per 10% band, through 10 at 100%. */
unsigned pet_signal_lines(float percent);
