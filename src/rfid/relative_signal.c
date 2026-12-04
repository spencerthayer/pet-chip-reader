#include "relative_signal.h"

#include <math.h>
#include <string.h>

void pet_signal_reset(PetRelativeSignal* signal) {
    memset(signal, 0, sizeof(*signal));
}

float pet_signal_bit_score(
    const uint16_t* samples,
    const uint32_t* offsets,
    size_t count,
    uint32_t cpu_hz,
    uint32_t carrier_hz) {
    if(!carrier_hz) return 0.f;
    const float half = 16.f * (float)cpu_hz / (float)carrier_hz;
    int state = -1;
    bool crossed = false;
    uint32_t last = 0;
    unsigned gaps = 0, good = 0;
    for(size_t i = 0; i < count; ++i) {
        int level;
        if(samples[i] > PET_SIGNAL_THRESHOLD + PET_SIGNAL_HYSTERESIS) level = 1;
        else if(samples[i] < PET_SIGNAL_THRESHOLD - PET_SIGNAL_HYSTERESIS) level = 0;
        else continue;
        if(state >= 0 && level != state) {
            if(crossed) {
                float units = (float)(offsets[i] - last) / half;
                float nearest = roundf(units);
                gaps++;
                good += (nearest == 1.f || nearest == 2.f) && fabsf(units - nearest) < PET_SIGNAL_TOLERANCE;
            }
            crossed = true;
            last = offsets[i];
        }
        state = level;
    }
    return gaps ? (float)good * (float)good / (float)gaps : 0.f;
}

float pet_signal_fdxa_score(
    const uint16_t* samples, const uint32_t* offsets, size_t count,
    uint32_t cpu_hz, uint32_t carrier_hz) {
    if(!carrier_hz) return 0.f;
    float cycle = (float)cpu_hz / (float)carrier_hz;
    int state = -1;
    bool crossed = false;
    uint32_t last = 0;
    unsigned gaps = 0, good = 0;
    for(size_t i = 0; i < count; ++i) {
        int level;
        if(samples[i] > PET_SIGNAL_THRESHOLD + PET_SIGNAL_HYSTERESIS) level = 1;
        else if(samples[i] < PET_SIGNAL_THRESHOLD - PET_SIGNAL_HYSTERESIS) level = 0;
        else continue;
        if(state >= 0 && level != state) {
            if(crossed) {
                float units = (float)(offsets[i] - last) / cycle;
                ++gaps;
                good += fabsf(units - 4.f) < 0.8f || fabsf(units - 5.f) < 0.8f;
            }
            crossed = true;
            last = offsets[i];
        }
        state = level;
    }
    return gaps ? (float)good * (float)good / (float)gaps : 0.f;
}

float pet_signal_percent(float score) {
    if(!(score > PET_SIGNAL_FLOOR)) return 0.f;
    if(score >= PET_SIGNAL_FULL) return 100.f;
    return (score - PET_SIGNAL_FLOOR) / (PET_SIGNAL_FULL - PET_SIGNAL_FLOOR) * 100.f;
}

void pet_signal_observe(PetRelativeSignal* signal, float score, uint32_t dt_ms) {
    signal->last_score = score;
    if(!dt_ms) dt_ms = 1;
    float alpha = 1.f - expf(-(float)dt_ms / PET_SIGNAL_SMOOTH_MS);
    signal->smoothed += alpha * (pet_signal_percent(score) - signal->smoothed);
}

unsigned pet_signal_lines(float percent) {
    if(!(percent > 0.f)) return 0;
    if(percent >= 100.f) return 10;
    unsigned band = (unsigned)((percent - 0.0001f) / 10.f) + 1u;
    return band > 10u ? 10u : band;
}
