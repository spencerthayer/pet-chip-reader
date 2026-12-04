#include "relative_signal.h"

#include <math.h>
#include <string.h>

void pet_signal_reset(PetRelativeSignal* signal) {
    memset(signal, 0, sizeof(*signal));
}

static void sort_samples(uint16_t* samples, size_t count) {
    for(size_t gap = count / 2; gap; gap /= 2) {
        for(size_t i = gap; i < count; ++i) {
            uint16_t value = samples[i];
            size_t j = i;
            while(j >= gap && samples[j - gap] > value) {
                samples[j] = samples[j - gap];
                j -= gap;
            }
            samples[j] = value;
        }
    }
}

uint16_t pet_signal_carrier_peak(uint16_t* samples, size_t count) {
    if(!samples || count < 50) return 0;
    sort_samples(samples, count);
    return samples[(count - 1) * 98 / 100];
}

float pet_signal_percent(uint16_t peak, uint16_t baseline) {
    if(!baseline || peak >= baseline) return 0.f;
    uint32_t drop = (uint32_t)baseline - peak;
    uint32_t dead = (uint32_t)baseline * PET_SIGNAL_DEADBAND_PERCENT / 100u;
    uint32_t full = (uint32_t)baseline / 2u;
    if(drop <= dead || full <= dead) return 0.f;
    float ratio = (float)(drop - dead) / (float)(full - dead);
    if(ratio > 1.f) ratio = 1.f;
    return ratio * 100.f;
}

static uint16_t median_of(const uint16_t* values, size_t count) {
    uint16_t ordered[PET_SIGNAL_MEDIAN];
    memcpy(ordered, values, count * sizeof(uint16_t));
    sort_samples(ordered, count);
    return ordered[count / 2];
}

static uint16_t median_push(PetRelativeSignal* signal, uint16_t peak) {
    signal->recent[signal->recent_at] = peak;
    signal->recent_at = (uint8_t)((signal->recent_at + 1u) % PET_SIGNAL_MEDIAN);
    if(signal->recent_count < PET_SIGNAL_MEDIAN) signal->recent_count++;
    return median_of(signal->recent, signal->recent_count);
}

void pet_signal_observe(PetRelativeSignal* signal, uint16_t peak, uint32_t dt_ms) {
    if(!signal) return;
    signal->last_peak = peak;
    if(!signal->seen) {
        if(!peak) return;
        signal->cal[signal->cal_count++] = peak;
        if(signal->cal_count < PET_SIGNAL_CAL_BURSTS) return;
        signal->baseline = median_of(signal->cal, PET_SIGNAL_CAL_BURSTS);
        for(uint8_t i = 0; i < PET_SIGNAL_MEDIAN; ++i) signal->recent[i] = signal->baseline;
        signal->recent_count = PET_SIGNAL_MEDIAN;
        signal->recent_at = 0;
        signal->smoothed = 0.f;
        signal->seen = true;
        return;
    }
    uint16_t stable = median_push(signal, peak);
    float percent = pet_signal_percent(stable, signal->baseline);
    if(!dt_ms) dt_ms = 1;
    float alpha = 1.f - expf(-(float)dt_ms / 150.f);
    signal->smoothed += alpha * (percent - signal->smoothed);
    if(signal->smoothed < 0.f) signal->smoothed = 0.f;
    if(signal->smoothed > 100.f) signal->smoothed = 100.f;
}

unsigned pet_signal_lines(float percent) {
    if(!(percent > 0.f)) return 0;
    if(percent >= 100.f) return 10;
    unsigned band = (unsigned)((percent - 0.0001f) / 10.f) + 1u;
    return band > 10u ? 10u : band;
}
