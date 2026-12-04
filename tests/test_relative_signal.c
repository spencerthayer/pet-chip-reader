#include "../src/rfid/relative_signal.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT 512u
#define CPU 64000000u
#define CARRIER 125000u
/* One FDX-B half-bit at 125 kHz: 16 carrier cycles = 8192 CPU cycles. */
#define HALF 8192u

static uint16_t samples[COUNT];
static uint32_t offsets[COUNT];

/* Level flips every `period` cycles; samples every 182 cycles (about 350 kS/s) like the device. */
static float square(uint32_t period, uint16_t high, uint16_t low) {
    for(unsigned i = 0; i < COUNT; ++i) {
        offsets[i] = i * 182u;
        samples[i] = (offsets[i] / period) % 2u ? low : high;
    }
    return pet_signal_bit_score(samples, offsets, COUNT, CPU, CARRIER);
}

static void test_scores(void) {
    /* Clean half-bit crossings: every gap fits, about 10 in a 1.46 ms burst. */
    float clean = square(HALF, 2415, 0);
    assert(clean >= 9.f && clean <= 11.f);
    /* Full-bit spacing fits too. */
    assert(square(2u * HALF, 2415, 0) >= 3.f);
    /* Motion-like spacing, about 45 us: many crossings, none chip-timed. */
    assert(square(2880, 2415, 0) == 0.f);
    /* Three half-bits is not FDX-B biphase spacing. */
    assert(square(3u * HALF, 2415, 0) == 0.f);
    /* Swings that stay inside the hysteresis band are not crossings. */
    assert(square(HALF, PET_SIGNAL_THRESHOLD + 50u, PET_SIGNAL_THRESHOLD - 50u) == 0.f);
    /* The carrier on an empty desk sits near 2415 and never crosses. */
    assert(square(HALF, 2470, 2370) == 0.f);
    assert(pet_signal_bit_score(samples, offsets, COUNT, CPU, 0) == 0.f);
    /* Synthetic FDX-A half-periods at RF/8 and RF/10; no physical calibration. */
    square(2048u, 2415, 0);
    assert(pet_signal_fdxa_score(samples, offsets, COUNT, CPU, CARRIER) > 6.f);
    square(2560u, 2415, 0);
    assert(pet_signal_fdxa_score(samples, offsets, COUNT, CPU, CARRIER) > 6.f);
    square(HALF, 2415, 0);
    assert(pet_signal_fdxa_score(samples, offsets, COUNT, CPU, CARRIER) == 0.f);
    assert(pet_signal_fdxa_score(samples, offsets, COUNT, CPU, 0) == 0.f);
    /* At 134.2 kHz the half-bit is shorter; 125 kHz spacing is about 7% long and still fits. */
    float unleashed = square(HALF, 2415, 0);
    assert(pet_signal_bit_score(samples, offsets, COUNT, CPU, 134200u) == unleashed);
}

static void test_percent_and_smoothing(void) {
    assert(pet_signal_percent(0.f) == 0.f);
    assert(pet_signal_percent(PET_SIGNAL_FLOOR) == 0.f);
    assert(fabsf(pet_signal_percent(3.5f) - 50.f) < 0.01f);
    assert(pet_signal_percent(PET_SIGNAL_FULL) == 100.f);
    assert(pet_signal_percent(40.f) == 100.f);

    PetRelativeSignal signal;
    pet_signal_reset(&signal);
    pet_signal_observe(&signal, 7.f, 100);
    assert(signal.smoothed > 20.f && signal.smoothed < 35.f); /* One frame burst is not full scale. */
    for(unsigned i = 0; i < 8; ++i) pet_signal_observe(&signal, 7.f, 100);
    assert(signal.smoothed > 94.f && signal.last_score == 7.f);
    for(unsigned i = 0; i < 20; ++i) pet_signal_observe(&signal, 0.8f, 100);
    assert(signal.smoothed < 1.f);
    pet_signal_observe(&signal, 7.f, 0);
    assert(signal.smoothed > 0.f && signal.smoothed <= 100.f);

    assert(pet_signal_lines(0.f) == 0 && pet_signal_lines(-1.f) == 0);
    assert(pet_signal_lines(0.1f) == 1 && pet_signal_lines(10.f) == 1 && pet_signal_lines(10.1f) == 2);
    assert(pet_signal_lines(90.1f) == 10 && pet_signal_lines(100.f) == 10);
}

static char* field(char* line, unsigned index) {
    for(unsigned i = 0; i < index; ++i) {
        line = strchr(line, ',');
        assert(line);
        ++line;
    }
    return line;
}

/* Bursts recorded on a Flipper during a cat search, desk and hand controls. */
static void test_fixture(const char* path) {
    FILE* file = fopen(path, "r");
    assert(file);
    static char line[65536];
    assert(fgets(line, sizeof(line), file));
    unsigned roles[4] = {0};
    while(fgets(line, sizeof(line), file)) {
        char role[16] = {0};
        char* condition = field(line, 2);
        memcpy(role, condition, (size_t)(strchr(condition, ',') - condition));
        uint32_t cpu = strtoul(field(line, 9), NULL, 10);
        uint32_t carrier = strtoul(field(line, 4), NULL, 10);
        unsigned count = strtoul(field(line, 12), NULL, 10);
        assert(count == COUNT);
        char* cursor = field(line, 13);
        for(unsigned i = 0; i < count; ++i) samples[i] = (uint16_t)strtoul(cursor, &cursor, 10);
        cursor = field(line, 14);
        for(unsigned i = 0; i < count; ++i) offsets[i] = strtoul(cursor, &cursor, 10);
        float score = pet_signal_bit_score(samples, offsets, count, cpu, carrier);
        printf("%s %.6f\n", role, score);
        if(!strcmp(role, "frame")) { assert(score >= PET_SIGNAL_FULL); roles[0]++; }
        else if(!strcmp(role, "preread")) { assert(score >= 2.f); roles[1]++; }
        else if(!strcmp(role, "control")) { assert(score < PET_SIGNAL_FLOOR); roles[2]++; }
        else { assert(!strcmp(role, "motion") && score < PET_SIGNAL_FLOOR); roles[3]++; }
    }
    fclose(file);
    assert(roles[0] == 2 && roles[1] == 2 && roles[2] == 4 && roles[3] == 3);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    test_scores();
    test_percent_and_smoothing();
    test_fixture(argv[1]);
    return 0;
}
