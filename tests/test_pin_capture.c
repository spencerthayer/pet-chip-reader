#include "../src/rfid/pin_capture.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char* text;
    size_t size;
    size_t capacity;
    unsigned calls;
    unsigned fail_at; /* 1-based call that fails; 0 never fails. */
} Sink;

static bool sink_write(const char* text, size_t size, void* context) {
    Sink* sink = context;
    if(++sink->calls == sink->fail_at) return false;
    assert(sink->size + size < sink->capacity);
    memcpy(sink->text + sink->size, text, size);
    sink->size += size;
    sink->text[sink->size] = 0;
    return true;
}

static bool file_write(const char* text, size_t size, void* context) {
    return fwrite(text, 1, size, context) == size;
}

static void test_stats(void) {
    uint16_t values[100];
    for(unsigned i = 0; i < 100; ++i) values[i] = (uint16_t)(99 - i);
    PetPinStats stats;
    pet_pin_stats(values, 100, &stats);
    assert(stats.min == 0 && stats.p2 == 1 && stats.p50 == 50 && stats.p98 == 97 && stats.max == 99);
    assert(stats.low_rail == PET_PIN_LOW_RAIL + 1);
    for(unsigned i = 1; i < 100; ++i) assert(values[i - 1] <= values[i]);
    uint16_t odd[] = {3, 1, 2}, even[] = {4, 1, 3, 2};
    assert(pet_pin_median(odd, 3) == 2 && pet_pin_median(even, 4) == 3 && pet_pin_median(NULL, 0) == 0);
}

static void test_format(void) {
    char text[16384];
    Sink sink = {.text = text, .capacity = sizeof(text)};
    assert(pet_pin_write_header(sink_write, &sink));
    const uint16_t samples[] = {0, 2440, 4095};
    const uint32_t offsets[] = {0, 97, 4294967295u};
    PetPinBurst burst = {.run_epoch = 1764800000, .run_seq = 3, .condition = "chip_1cm",
        .source = PetPinSourceReader, .carrier_hz = 125000, .burst = 7, .source_ms = 1200,
        .decodes = 2, .frame_sensed = true, .cpu_hz = 64000000};
    assert(pet_pin_write_burst(&burst, samples, offsets, 3, sink_write, &sink));
    assert(!strcmp(text,
        "run_epoch,run_seq,condition,source,carrier_hz,burst,source_ms,decodes,frame_sensed,"
        "cpu_hz,adc_scale_mv,adc_sample_clocks,count,samples,offsets\n"
        "1764800000,3,chip_1cm,reader,125000,7,1200,2,1,64000000,2048,24.5,3,0 2440 4095,0 97 4294967295\n"));

    /* Rows larger than the internal chunk must match byte for byte. */
    uint16_t many[PET_PIN_SAMPLES];
    uint32_t times[PET_PIN_SAMPLES];
    char expected[16384];
    int used = snprintf(expected, sizeof(expected), "0,1,no_chip,carrier,134200,0,0,0,0,64000000,2048,24.5,%u,",
        PET_PIN_SAMPLES);
    for(unsigned i = 0; i < PET_PIN_SAMPLES; ++i) {
        many[i] = (uint16_t)(1000 + i * 7);
        used += snprintf(expected + used, sizeof(expected) - used, i ? " %u" : "%u", many[i]);
    }
    expected[used++] = ',';
    for(unsigned i = 0; i < PET_PIN_SAMPLES; ++i) {
        times[i] = i * 96u;
        used += snprintf(expected + used, sizeof(expected) - used, i ? " %u" : "%u", times[i]);
    }
    snprintf(expected + used, sizeof(expected) - used, "\n");
    PetPinBurst large = {.run_seq = 1, .condition = "no_chip", .source = PetPinSourceCarrier,
        .carrier_hz = 134200, .cpu_hz = 64000000};
    sink = (Sink){.text = text, .capacity = sizeof(text)};
    assert(pet_pin_write_burst(&large, many, times, PET_PIN_SAMPLES, sink_write, &sink));
    assert(!strcmp(text, expected) && sink.calls > 1);

    /* A failed write stops the row: no later chunks are sent. */
    sink = (Sink){.text = text, .capacity = sizeof(text), .fail_at = 2};
    assert(!pet_pin_write_burst(&large, many, times, PET_PIN_SAMPLES, sink_write, &sink));
    assert(sink.calls == 2);
}

static uint32_t noise_state = 12345;
static int noise(void) {
    noise_state = noise_state * 1103515245u + 12345u;
    return (int)((noise_state >> 16) % 7u) - 3;
}

/* Synthetic carrier ripple, optional 2 kHz chip modulation and, for the reader,
 * a low-rail dip in every third burst like the desk trace. A "search" carries the
 * modulation and decoder frames only in odd bursts, as if passing over the chip. */
static void write_rows(FILE* file, const char* condition, PetPinSource source, int base, int modulation) {
    bool search = !strcmp(condition, "search");
    uint16_t samples[PET_PIN_SAMPLES];
    uint32_t offsets[PET_PIN_SAMPLES];
    for(uint32_t burst = 0; burst < 40; ++burst) {
        bool frame = search && burst % 2u;
        int depth = search && !frame ? 0 : modulation;
        for(unsigned i = 0; i < PET_PIN_SAMPLES; ++i) {
            offsets[i] = i * 96u;
            int value = base + noise();
            if(source != PetPinSourceOff) value += (int)lround(40.0 * sin(6.283185307179586 * offsets[i] / 512.0));
            uint32_t phase = (offsets[i] + burst * 7919u) / 16000u;
            value += phase % 2u ? depth : -depth;
            if(source == PetPinSourceReader && burst % 3u == 0 && i >= 200 && i < 220) value = 0;
            samples[i] = (uint16_t)(value < 0 ? 0 : value);
        }
        PetPinBurst row = {.run_seq = 1, .condition = condition, .source = source,
            .carrier_hz = source == PetPinSourceOff ? 0 : 125000, .burst = burst,
            .source_ms = burst * 100u, .frame_sensed = frame, .decodes = frame, .cpu_hz = 64000000};
        assert(pet_pin_write_burst(&row, samples, offsets, PET_PIN_SAMPLES, file_write, file));
    }
}

static void write_dataset(const char* directory, const char* name, bool chip) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", directory, name);
    FILE* file = fopen(path, "w");
    assert(file && pet_pin_write_header(file_write, file));
    write_rows(file, "carrier_off", PetPinSourceOff, 1240, 0);
    static const char* chips[] = {"chip_0cm", "chip_1cm", "chip_2cm", "chip_3cm", "chip_5cm"};
    static const int depth[] = {300, 150, 75, 35, 0};
    for(PetPinSource source = PetPinSourceCarrier; source <= PetPinSourceReader; ++source) {
        write_rows(file, "no_chip", source, 1240, 0);
        write_rows(file, "hand", source, 1270, 0);
        for(unsigned i = 0; i < 5; ++i) write_rows(file, chips[i], source, 1240, chip ? depth[i] : 0);
    }
    if(chip) write_rows(file, "search", PetPinSourceReader, 1240, 200);
    assert(!fclose(file));
}

int main(int argc, char** argv) {
    assert(argc == 2);
    test_stats();
    test_format();
    write_dataset(argv[1], "visible.csv", true);
    write_dataset(argv[1], "flat.csv", false);
    puts("pin capture: stats, CSV format, chunked rows and write failure passed");
    return 0;
}
