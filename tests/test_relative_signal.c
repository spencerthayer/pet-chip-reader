#include "../src/rfid/relative_signal.h"

#include <assert.h>
#include <math.h>
#include <string.h>

static void fill(uint16_t* samples, size_t count, uint16_t value) {
    for(size_t i = 0; i < count; ++i) samples[i] = value;
}

int main(void) {
    uint16_t samples[128];
    assert(pet_signal_peak_to_peak(NULL, 128) == 0);
    assert(pet_signal_peak_to_peak(samples, 49) == 0);
    fill(samples, 100, 100);
    samples[0] = 0;
    samples[99] = 4000;
    assert(pet_signal_peak_to_peak(samples, 100) == 0);

    fill(samples, 100, 80);
    for(size_t i = 0; i < 10; ++i) samples[i] = 20;
    for(size_t i = 90; i < 100; ++i) samples[i] = 200;
    uint16_t swing = pet_signal_peak_to_peak(samples, 100);
    assert(swing == 180);

    assert(pet_signal_percent(10, 10, 1000) == 0.f);
    assert(pet_signal_percent(1000, 10, 1000) == 100.f);
    assert(pet_signal_percent(5, 10, 1000) == 0.f);
    assert(pet_signal_percent(5000, 10, 1000) == 100.f);
    assert(pet_signal_percent(100, 0, 1000) == 0.f);
    assert(pet_signal_percent(100, 10, 10) == 0.f);
    float mid = pet_signal_percent(100, 10, 1000);
    assert(mid > 49.f && mid < 51.f);

    assert(pet_signal_lines(0.f) == 0);
    assert(pet_signal_lines(-1.f) == 0);
    assert(pet_signal_lines(0.1f) == 1);
    assert(pet_signal_lines(10.f) == 1);
    assert(pet_signal_lines(10.1f) == 2);
    assert(pet_signal_lines(50.f) == 5);
    assert(pet_signal_lines(90.f) == 9);
    assert(pet_signal_lines(90.1f) == 10);
    assert(pet_signal_lines(100.f) == 10);

    PetRelativeSignal signal;
    pet_signal_reset(&signal);
    const uint16_t desk[] = {100, 110, 90, 105, 95, 100, 120, 80};
    for(size_t i = 0; i < 7; ++i) {
        pet_signal_observe(&signal, desk[i], 100);
        assert(!signal.seen && signal.smoothed == 0.f);
    }
    pet_signal_observe(&signal, desk[7], 100);
    assert(signal.seen && signal.floor_pp == 100 && signal.ceil_pp == PET_SIGNAL_FULL_SCALE);
    assert(signal.smoothed == 0.f);
    /* A desk wobble must not become 90% just because it is this scan's loudest noise. */
    pet_signal_observe(&signal, 150, 1000);
    assert(signal.floor_pp == 100 && signal.ceil_pp == PET_SIGNAL_FULL_SCALE);
    assert(signal.smoothed > 8.f && signal.smoothed < 20.f);
    pet_signal_observe(&signal, 20, 1000);
    assert(signal.floor_pp == 100 && signal.smoothed < 1.f);
    pet_signal_observe(&signal, 5000, 1000);
    assert(signal.ceil_pp == PET_SIGNAL_FULL_SCALE && signal.smoothed > 99.f);

    pet_signal_reset(&signal);
    pet_signal_observe(NULL, 10, 100);
    pet_signal_observe(&signal, 0, 100);
    assert(!signal.seen);
    memset(samples, 0, sizeof(samples));
    assert(pet_signal_peak_to_peak(samples, 50) == 0);
    return 0;
}
