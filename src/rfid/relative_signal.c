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

uint16_t pet_signal_peak_to_peak(uint16_t* samples, size_t count) {
    if(!samples || count < 50) return 0;
    sort_samples(samples, count);
    size_t low = (count - 1) * 2 / 100;
    size_t high = (count - 1) * 98 / 100;
    uint16_t upper = samples[high];
    uint16_t lower = samples[low];
    return upper > lower ? (uint16_t)(upper - lower) : 0;
}

float pet_signal_percent(uint16_t pp, uint16_t floor_pp, uint16_t ceil_pp) {
    if(!floor_pp || ceil_pp <= floor_pp || pp <= floor_pp) return 0.f;
    float span = logf((float)ceil_pp) - logf((float)floor_pp);
    if(!(span > 0.f)) return 0.f;
    float ratio = (logf((float)pp) - logf((float)floor_pp)) / span;
    if(ratio < 0.f) ratio = 0.f;
    if(ratio > 1.f) ratio = 1.f;
    return ratio * 100.f;
}

void pet_signal_observe(PetRelativeSignal* signal, uint16_t pp, uint32_t dt_ms) {
    if(!signal) return;
    signal->last_pp = pp;
    if(!pp) return;
    if(!signal->seen) {
        signal->cal[signal->cal_count++] = pp;
        if(signal->cal_count < PET_SIGNAL_CAL_BURSTS) return;
        uint16_t ordered[PET_SIGNAL_CAL_BURSTS];
        memcpy(ordered, signal->cal, sizeof(ordered));
        sort_samples(ordered, PET_SIGNAL_CAL_BURSTS);
        size_t mid = PET_SIGNAL_CAL_BURSTS / 2;
        signal->floor_pp = (uint16_t)(((uint32_t)ordered[mid - 1] + ordered[mid]) / 2);
        signal->ceil_pp = PET_SIGNAL_FULL_SCALE;
        signal->smoothed = 0.f;
        signal->seen = true;
        return;
    }
    float percent = pet_signal_percent(pp, signal->floor_pp, signal->ceil_pp);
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
