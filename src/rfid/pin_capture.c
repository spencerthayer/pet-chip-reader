#include "pin_capture.h"

#include <string.h>

typedef struct {
    char buffer[512];
    size_t used;
    PetPinWrite write;
    void* context;
    bool ok;
} Output;

static void flush(Output* out) {
    if(out->ok && out->used) out->ok = out->write(out->buffer, out->used, out->context);
    out->used = 0;
}

static void put(Output* out, const char* text, size_t size) {
    while(out->ok && size) {
        size_t room = sizeof(out->buffer) - out->used;
        size_t take = size < room ? size : room;
        memcpy(out->buffer + out->used, text, take);
        out->used += take;
        text += take;
        size -= take;
        if(out->used == sizeof(out->buffer)) flush(out);
    }
}

static void text(Output* out, const char* value) {
    put(out, value, strlen(value));
}

static void number(Output* out, uint32_t value) {
    char digits[10];
    size_t count = 0;
    do {
        digits[sizeof(digits) - 1 - count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while(value);
    put(out, digits + sizeof(digits) - count, count);
}

const char* pet_pin_source_name(PetPinSource source) {
    switch(source) {
    case PetPinSourceCarrier: return "carrier";
    case PetPinSourceReader: return "reader";
    default: return "off";
    }
}

bool pet_pin_write_header(PetPinWrite write, void* context) {
    static const char header[] =
        "run_epoch,run_seq,condition,source,carrier_hz,burst,source_ms,decodes,frame_sensed,"
        "cpu_hz,adc_scale_mv,adc_sample_clocks,count,samples,offsets\n";
    return write(header, sizeof(header) - 1, context);
}

bool pet_pin_write_burst(
    const PetPinBurst* burst,
    const uint16_t* samples,
    const uint32_t* offsets,
    size_t count,
    PetPinWrite write,
    void* context) {
    Output out = {.used = 0, .write = write, .context = context, .ok = true};
    const uint32_t fields[] = {burst->run_epoch, burst->run_seq};
    for(size_t i = 0; i < 2; ++i) {
        number(&out, fields[i]);
        text(&out, ",");
    }
    text(&out, burst->condition);
    text(&out, ",");
    text(&out, pet_pin_source_name(burst->source));
    const uint32_t numbers[] = {burst->carrier_hz, burst->burst, burst->source_ms, burst->decodes,
        burst->frame_sensed, burst->cpu_hz, PET_PIN_ADC_SCALE_MV};
    for(size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); ++i) {
        text(&out, ",");
        number(&out, numbers[i]);
    }
    text(&out, "," PET_PIN_ADC_SAMPLE_CLOCKS ",");
    number(&out, (uint32_t)count);
    text(&out, ",");
    for(size_t i = 0; i < count; ++i) {
        if(i) text(&out, " ");
        number(&out, samples[i]);
    }
    text(&out, ",");
    for(size_t i = 0; i < count; ++i) {
        if(i) text(&out, " ");
        number(&out, offsets[i]);
    }
    text(&out, "\n");
    flush(&out);
    return out.ok;
}

static void sort(uint16_t* values, size_t count) {
    for(size_t gap = count / 2; gap; gap /= 2) {
        for(size_t i = gap; i < count; ++i) {
            uint16_t value = values[i];
            size_t j = i;
            while(j >= gap && values[j - gap] > value) {
                values[j] = values[j - gap];
                j -= gap;
            }
            values[j] = value;
        }
    }
}

void pet_pin_stats(uint16_t* samples, size_t count, PetPinStats* out) {
    uint16_t low = 0;
    for(size_t i = 0; i < count; ++i) low += samples[i] <= PET_PIN_LOW_RAIL;
    sort(samples, count);
    out->min = samples[0];
    out->p2 = samples[(count - 1) * 2 / 100];
    out->p50 = samples[count / 2];
    out->p98 = samples[(count - 1) * 98 / 100];
    out->max = samples[count - 1];
    out->low_rail = low;
}

uint16_t pet_pin_median(uint16_t* values, size_t count) {
    if(!count) return 0;
    sort(values, count);
    return values[count / 2];
}
