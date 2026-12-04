#include "../src/rfid/relative_signal.h"

#include <assert.h>
#include <math.h>
#include <string.h>

static void fill(uint16_t* samples, size_t count, uint16_t value) {
    for(size_t i = 0; i < count; ++i) samples[i] = value;
}

static void calibrate(PetRelativeSignal* signal, uint16_t peak) {
    pet_signal_reset(signal);
    for(unsigned i = 0; i < PET_SIGNAL_CAL_BURSTS; ++i) {
        pet_signal_observe(signal, peak, 100);
        if(i + 1 < PET_SIGNAL_CAL_BURSTS) assert(!signal->seen && signal->smoothed == 0.f);
    }
    assert(signal->seen && signal->baseline == peak && signal->smoothed == 0.f);
}

int main(void) {
    uint16_t samples[128];
    assert(pet_signal_carrier_peak(NULL, 128) == 0);
    assert(pet_signal_carrier_peak(samples, 49) == 0);
    fill(samples, 100, 2440);
    samples[0] = 0;
    samples[99] = 4000;
    /* One trough and one spike must not move the carrier peak. */
    assert(pet_signal_carrier_peak(samples, 100) == 2440);

    fill(samples, 100, 80);
    for(size_t i = 0; i < 10; ++i) samples[i] = 20;
    for(size_t i = 90; i < 100; ++i) samples[i] = 200;
    assert(pet_signal_carrier_peak(samples, 100) == 200);
    memset(samples, 0, sizeof(samples));
    assert(pet_signal_carrier_peak(samples, 50) == 0);

    assert(pet_signal_percent(2000, 2000) == 0.f);
    assert(pet_signal_percent(2100, 2000) == 0.f);
    assert(pet_signal_percent(1970, 2000) == 0.f); /* 1.5% drop, inside the 3% deadband */
    assert(pet_signal_percent(1000, 2000) == 100.f); /* halfway to zero */
    assert(pet_signal_percent(0, 2000) == 100.f);
    assert(pet_signal_percent(100, 0) == 0.f);
    float partial = pet_signal_percent(1900, 2000); /* 100 count drop, deadband 60, full drop 1000 */
    assert(partial > 4.f && partial < 5.f);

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
    calibrate(&signal, 2442);
    /* The desk trace's worst trough cluster: four bursts, then the peak returns. */
    const uint16_t cluster[] = {915, 68, 357, 1325};
    for(size_t i = 0; i < 4; ++i) pet_signal_observe(&signal, cluster[i], 1000);
    pet_signal_observe(&signal, 2442, 1000);
    assert(signal.baseline == 2442);
    assert(signal.smoothed < 1.f);

    /* A peak that stays down fills the median and reaches the top of the scale. */
    for(unsigned i = 0; i < PET_SIGNAL_MEDIAN; ++i) pet_signal_observe(&signal, 1000, 1000);
    assert(signal.baseline == 2442);
    assert(signal.smoothed > 99.f);

    pet_signal_reset(&signal);
    pet_signal_observe(NULL, 10, 100);
    pet_signal_observe(&signal, 0, 100);
    assert(!signal.seen);
    return 0;
}
