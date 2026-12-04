#include "pet_core.h"
#include <stdio.h>
#include <string.h>
#include <inttypes.h>

static uint64_t bits_le(const uint8_t* raw, unsigned start, unsigned count) {
    uint64_t value = 0;
    for(unsigned i = 0; i < count; ++i)
        value |= (uint64_t)((raw[(start + i) / 8] >> (7 - (start + i) % 8)) & 1) << i;
    return value;
}

static void decimal_digits(char* out, uint64_t value, unsigned digits) {
    while(digits) {
        out[--digits] = '0' + value % 10;
        value /= 10;
    }
}

size_t pet_protocol_size(uint8_t protocol) {
    if(protocol == PetProtocolFdxB) return PET_RAW_SIZE;
    return protocol == PetProtocolFdxA ? PET_FDXA_SIZE : 0;
}

const char* pet_protocol_name(uint8_t protocol) {
    if(protocol == PetProtocolFdxB) return "FDX-B";
    return protocol == PetProtocolFdxA ? "FDX-A" : "Unknown";
}

static bool chip_valid(const PetChip* chip) {
    size_t size = pet_protocol_size(chip->protocol);
    if(!size) return false;
    for(size_t i = size; i < PET_RAW_SIZE; ++i)
        if(chip->raw[i]) return false;
    return true;
}

bool pet_tag_parse(PetTag* tag, const PetChip* chip) {
    if(!tag || !chip || !chip_valid(chip)) return false;
    memset(tag, 0, sizeof(*tag));
    tag->chip = *chip;
    const uint8_t* raw = chip->raw;
    if(chip->protocol == PetProtocolFdxA) {
        /* Bit 7 of each byte is odd parity. Firmware and Proxmark show the other 35 bits as 10 hex digits. */
        for(unsigned i = 0; i < PET_FDXA_SIZE; ++i) snprintf(tag->id + 2 * i, 3, "%02X", raw[i] & 0x7F);
        return true;
    }
    tag->national = bits_le(raw, 0, 38);
    tag->code = (uint16_t)bits_le(raw, 38, 10);
    tag->extra = bits_le(raw, 48, 1) != 0;
    tag->animal = bits_le(raw, 63, 1) != 0;
    unsigned code_digits = tag->code < 1000 ? 3 : 4;
    decimal_digits(tag->id, tag->code, code_digits);
    decimal_digits(tag->id + code_digits, tag->national, 12);
    tag->id[code_digits + 12] = 0;
    return true;
}

const char* pet_code_kind(uint16_t code) {
    if(code >= 1000) return "Non-standard code";
    if(code == 999) return "Test code";
    if(code >= 900) return "Manufacturer code";
    return "Country allocation";
}

void pet_database_init(PetDatabase* db) {
    memset(db, 0, sizeof(*db));
    for(unsigned i = 0; i < PET_SETTINGS_COUNT; ++i) db->settings[i] = true;
    db->settings[PetAutoResume] = false;
}

static bool same_id(const PetChip* a, const PetChip* b) {
    /* FDX-B temperature and extra fields may change, but they do not identify a different animal. */
    return a->protocol == b->protocol &&
           memcmp(a->raw, b->raw, a->protocol == PetProtocolFdxB ? 6 : PET_FDXA_SIZE) == 0;
}

int pet_profile_find(const PetDatabase* db, const PetChip* chip) {
    for(unsigned i = 0; i < db->profile_count; ++i)
        if(same_id(&db->profiles[i].chip, chip)) return (int)i;
    return -1;
}

bool pet_record(PetDatabase* db, const PetChip* chip, uint32_t timestamp) {
    int index = pet_profile_find(db, chip);
    if(index < 0) {
        if(db->profile_count == PET_PROFILE_MAX) return false;
        index = db->profile_count++;
        memset(&db->profiles[index], 0, sizeof(PetProfile));
    }
    PetProfile* profile = &db->profiles[index];
    profile->chip = *chip;
    if(timestamp) {
        if(!profile->first || timestamp < profile->first) profile->first = timestamp;
        if(timestamp > profile->last) profile->last = timestamp;
    }
    if(db->history_count == PET_HISTORY_MAX) {
        memmove(db->history, db->history + 1, (PET_HISTORY_MAX - 1) * sizeof(PetHistory));
        --db->history_count;
    }
    PetHistory* entry = &db->history[db->history_count++];
    entry->chip = *chip;
    entry->timestamp = timestamp;
    return true;
}

void pet_profile_delete(PetDatabase* db, uint16_t index) {
    if(index >= db->profile_count) return;
    uint16_t out = 0;
    for(unsigned i = 0; i < db->history_count; ++i) {
        if(!same_id(&db->history[i].chip, &db->profiles[index].chip))
            db->history[out++] = db->history[i];
    }
    db->history_count = out;
    --db->profile_count;
    memmove(&db->profiles[index], &db->profiles[index + 1],
            (db->profile_count - index) * sizeof(PetProfile));
}

void pet_history_clear(PetDatabase* db) {
    db->history_count = 0;
}

static uint32_t checksum(const uint8_t* data, size_t size) {
    uint32_t crc = UINT32_MAX;
    for(size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for(unsigned j = 0; j < 8; ++j)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
static void put32(uint8_t* out, uint32_t v) {
    for(unsigned i = 0; i < 4; ++i) out[i] = (uint8_t)(v >> (8 * i));
}
static uint32_t get32(const uint8_t* in) {
    return (uint32_t)in[0] | (uint32_t)in[1] << 8 | (uint32_t)in[2] << 16 |
           (uint32_t)in[3] << 24;
}

void pet_scanner_settings_init(PetScannerSettings* settings) {
    *settings = (PetScannerSettings){ .mode = 0, .dwell_seconds = 5, .diagnostics = false, .scan_on_launch = true };
}

static bool scanner_settings_valid(const PetScannerSettings* settings) {
    return settings->mode <= 4 &&
           (settings->dwell_seconds == 5 || settings->dwell_seconds == 10 ||
            settings->dwell_seconds == 15);
}

size_t pet_scanner_settings_encode(
    const PetScannerSettings* settings, uint8_t* out, size_t capacity) {
    if(capacity < PET_SCANNER_STORE_SIZE || !scanner_settings_valid(settings)) return 0;
    memcpy(out, "PSC2", 4);
    put32(out + 4, PET_SCANNER_STORE_SIZE);
    out[12] = settings->mode;
    out[13] = settings->dwell_seconds;
    out[14] = settings->diagnostics;
    out[15] = settings->scan_on_launch;
    put32(out + 8, checksum(out + 12, 4));
    return PET_SCANNER_STORE_SIZE;
}

bool pet_scanner_settings_decode(
    PetScannerSettings* settings, const uint8_t* in, size_t size) {
    bool legacy = size == PET_SCANNER_STORE_SIZE && !memcmp(in, "PSC1", 4);
    if(size != PET_SCANNER_STORE_SIZE || (!legacy && memcmp(in, "PSC2", 4)) ||
       get32(in + 4) != PET_SCANNER_STORE_SIZE ||
       get32(in + 8) != checksum(in + 12, 4) || in[14] > 1 ||
       (legacy ? in[15] != 0 : in[15] > 1)) return false;
    PetScannerSettings candidate = {
        .mode = in[12], .dwell_seconds = in[13], .diagnostics = in[14] != 0,
        .scan_on_launch = legacy || in[15] != 0,
    };
    if(!scanner_settings_valid(&candidate)) return false;
    *settings = candidate;
    return true;
}

#define LEARNING_DISK_SIZE (PET_RAW_SIZE + 13 + PET_LEARNING_FIRMWARE_SIZE)

void pet_learning_init(PetLearning* learning) {
    memset(learning, 0, sizeof(*learning));
}

static bool learning_record_valid(const PetLearningRecord* record) {
    return record->mode <= 2 &&
           (record->mode == 0 ?
                (record->requested_hz == 125000u || record->requested_hz == 134200u) :
                record->requested_hz == (record->mode == 1 ? 134200u : 125000u)) &&
           record->firmware[0] && memchr(record->firmware, 0, sizeof(record->firmware));
}

bool pet_learning_record(
    PetLearning* learning, const uint8_t raw[PET_RAW_SIZE], uint8_t mode,
    uint32_t requested_hz, uint32_t time_to_detection_ms, uint32_t timestamp,
    const char* firmware) {
    if(!learning || !raw || !firmware || learning->count > PET_LEARNING_MAX) return false;
    PetLearningRecord record = {
        .mode = mode, .requested_hz = requested_hz,
        .time_to_detection_ms = time_to_detection_ms, .timestamp = timestamp,
    };
    size_t length = 0;
    while(length < sizeof(record.firmware) && firmware[length]) ++length;
    if(!length || length == sizeof(record.firmware)) return false;
    memcpy(record.firmware, firmware, length);
    if(!learning_record_valid(&record)) return false;
    memcpy(record.raw, raw, PET_RAW_SIZE);
    if(learning->count == PET_LEARNING_MAX) {
        memmove(learning->records, learning->records + 1,
                (PET_LEARNING_MAX - 1) * sizeof(PetLearningRecord));
        --learning->count;
    }
    learning->records[learning->count++] = record;
    return true;
}

uint8_t pet_learning_preferred(const PetLearning* learning) {
    unsigned successes[3] = {0};
    for(unsigned i = 0; i < learning->count; ++i) ++successes[learning->records[i].mode];
    uint8_t preferred = 0;
    for(uint8_t mode = 1; mode < 3; ++mode)
        if(successes[mode] > successes[preferred]) preferred = mode;
    return preferred;
}

size_t pet_learning_encode(const PetLearning* learning, uint8_t* out, size_t capacity) {
    if(!learning || !out || learning->count > PET_LEARNING_MAX) return 0;
    size_t size = 16u + learning->count * LEARNING_DISK_SIZE;
    if(capacity < size) return 0;
    memcpy(out, "PLR1", 4);
    put32(out + 4, (uint32_t)size);
    out[12] = learning->count;
    memset(out + 13, 0, 3);
    size_t at = 16;
    for(unsigned i = 0; i < learning->count; ++i) {
        const PetLearningRecord* record = &learning->records[i];
        if(!learning_record_valid(record)) return 0;
        memcpy(out + at, record->raw, PET_RAW_SIZE); at += PET_RAW_SIZE;
        out[at++] = record->mode;
        put32(out + at, record->requested_hz); at += 4;
        put32(out + at, record->time_to_detection_ms); at += 4;
        put32(out + at, record->timestamp); at += 4;
        memcpy(out + at, record->firmware, PET_LEARNING_FIRMWARE_SIZE);
        at += PET_LEARNING_FIRMWARE_SIZE;
    }
    put32(out + 8, checksum(out + 12, size - 12));
    return size;
}

bool pet_learning_decode(PetLearning* learning, const uint8_t* in, size_t size) {
    if(!learning || !in || size < 16 || size > PET_LEARNING_STORE_MAX ||
       memcmp(in, "PLR1", 4) || get32(in + 4) != size ||
       get32(in + 8) != checksum(in + 12, size - 12) ||
       in[12] > PET_LEARNING_MAX || in[13] || in[14] || in[15] ||
       size != 16u + in[12] * LEARNING_DISK_SIZE) return false;
    PetLearning candidate;
    pet_learning_init(&candidate);
    candidate.count = in[12];
    size_t at = 16;
    for(unsigned i = 0; i < candidate.count; ++i) {
        PetLearningRecord* record = &candidate.records[i];
        memcpy(record->raw, in + at, PET_RAW_SIZE); at += PET_RAW_SIZE;
        record->mode = in[at++];
        record->requested_hz = get32(in + at); at += 4;
        record->time_to_detection_ms = get32(in + at); at += 4;
        record->timestamp = get32(in + at); at += 4;
        memcpy(record->firmware, in + at, PET_LEARNING_FIRMWARE_SIZE);
        at += PET_LEARNING_FIRMWARE_SIZE;
        if(!learning_record_valid(record)) return false;
    }
    *learning = candidate;
    return true;
}

/* PET2 prefixes every payload with its protocol byte. Legacy PET1 payloads are FDX-B. */
#define CHIP_DISK_SIZE (1 + PET_RAW_SIZE)
#define PROFILE_TAIL_SIZE (PET_NAME_SIZE + PET_NOTES_SIZE + 8)

size_t pet_store_encode(const PetDatabase* db, uint8_t* out, size_t capacity) {
    if(db->profile_count > PET_PROFILE_MAX || db->history_count > PET_HISTORY_MAX) return 0;
    size_t size = 24 + db->profile_count * (CHIP_DISK_SIZE + PROFILE_TAIL_SIZE) +
                  db->history_count * (CHIP_DISK_SIZE + 4);
    if(size > capacity) return 0;
    memcpy(out, "PET2", 4);
    put32(out + 4, (uint32_t)size);
    uint16_t flags = 0;
    for(unsigned i = 0; i < PET_SETTINGS_COUNT; ++i) flags |= db->settings[i] << i;
    out[12] = flags; out[13] = flags >> 8;
    out[14] = db->profile_count; out[15] = db->history_count;
    memset(out + 16, 0, 8);
    size_t at = 24;
    for(unsigned i = 0; i < db->profile_count; ++i) {
        const PetProfile* p = &db->profiles[i];
        out[at++] = p->chip.protocol;
        memcpy(out + at, p->chip.raw, PET_RAW_SIZE); at += PET_RAW_SIZE;
        memcpy(out + at, p->name, PET_NAME_SIZE); at += PET_NAME_SIZE;
        memcpy(out + at, p->notes, PET_NOTES_SIZE); at += PET_NOTES_SIZE;
        put32(out + at, p->first); put32(out + at + 4, p->last); at += 8;
    }
    for(unsigned i = 0; i < db->history_count; ++i) {
        out[at++] = db->history[i].chip.protocol;
        memcpy(out + at, db->history[i].chip.raw, PET_RAW_SIZE); at += PET_RAW_SIZE;
        put32(out + at, db->history[i].timestamp); at += 4;
    }
    put32(out + 8, checksum(out + 12, size - 12));
    return size;
}

static size_t get_chip(PetChip* chip, const uint8_t* in, bool legacy) {
    chip->protocol = legacy ? PetProtocolFdxB : in[0];
    memcpy(chip->raw, in + !legacy, PET_RAW_SIZE);
    return PET_RAW_SIZE + !legacy;
}

bool pet_store_decode(PetDatabase* db, const uint8_t* in, size_t size) {
    if(size < 24 || size > PET_STORE_MAX) return false;
    bool legacy = memcmp(in, "PET1", 4) == 0;
    if((!legacy && memcmp(in, "PET2", 4) != 0) ||
       get32(in + 4) != size || get32(in + 8) != checksum(in + 12, size - 12)) return false;
    uint16_t flags = in[12] | (uint16_t)in[13] << 8;
    if(flags >> PET_SETTINGS_COUNT || in[14] > PET_PROFILE_MAX || in[15] > PET_HISTORY_MAX)
        return false;
    for(unsigned i = 16; i < 24; ++i) if(in[i]) return false;
    size_t chip_size = legacy ? PET_RAW_SIZE : CHIP_DISK_SIZE;
    if(size != 24u + in[14] * (chip_size + PROFILE_TAIL_SIZE) + in[15] * (chip_size + 4)) return false;
    pet_database_init(db);
    for(unsigned i = 0; i < PET_SETTINGS_COUNT; ++i) db->settings[i] = (flags >> i) & 1;
    db->profile_count = in[14]; db->history_count = in[15];
    size_t at = 24;
    for(unsigned i = 0; i < db->profile_count; ++i) {
        PetProfile* p = &db->profiles[i];
        at += get_chip(&p->chip, in + at, legacy);
        memcpy(p->name, in + at, PET_NAME_SIZE); at += PET_NAME_SIZE;
        memcpy(p->notes, in + at, PET_NOTES_SIZE); at += PET_NOTES_SIZE;
        p->first = get32(in + at); p->last = get32(in + at + 4); at += 8;
        if(!chip_valid(&p->chip) || !memchr(p->name, 0, PET_NAME_SIZE) ||
           !memchr(p->notes, 0, PET_NOTES_SIZE) || (!p->first != !p->last) || p->first > p->last)
            return false;
        for(unsigned j = 0; j < i; ++j) if(same_id(&p->chip, &db->profiles[j].chip)) return false;
    }
    for(unsigned i = 0; i < db->history_count; ++i) {
        at += get_chip(&db->history[i].chip, in + at, legacy);
        db->history[i].timestamp = get32(in + at); at += 4;
        int p = pet_profile_find(db, &db->history[i].chip);
        if(p < 0 || !chip_valid(&db->history[i].chip)) return false;
        uint32_t t = db->history[i].timestamp;
        if(t && (t < db->profiles[p].first || t > db->profiles[p].last)) return false;
    }
    return true;
}

static bool emit(PetWrite write, void* ctx, const char* text) {
    return write(text, strlen(text), ctx);
}
static bool quoted(PetWrite write, void* ctx, const char* text, bool json) {
    if(!emit(write, ctx, "\"")) return false;
    for(const unsigned char* p = (const unsigned char*)text; *p; ++p) {
        char escaped[8];
        if(*p == '"') strcpy(escaped, json ? "\\\"" : "\"\"");
        else if(json && *p == '\\') strcpy(escaped, "\\\\");
        else if(json && *p < 32) snprintf(escaped, sizeof(escaped), "\\u%04x", *p);
        else { escaped[0] = *p; escaped[1] = 0; }
        if(!emit(write, ctx, escaped)) return false;
    }
    return emit(write, ctx, "\"");
}

bool pet_export(const PetDatabase* db, bool json, PetWrite write, void* ctx) {
    if(!emit(write, ctx, json ? "{\"profiles\":[\n" :
        "type,protocol,id,raw,name,notes,first_rtc_epoch,last_rtc_epoch,scan_rtc_epoch\r\n")) return false;
    for(unsigned type = 0; type < 2; ++type) {
        unsigned count = type ? db->history_count : db->profile_count;
        for(unsigned i = 0; i < count; ++i) {
            const PetChip* chip = type ? &db->history[i].chip : &db->profiles[i].chip;
            int index = pet_profile_find(db, chip);
            PetTag tag;
            if(index < 0 || !pet_tag_parse(&tag, chip)) return false;
            const PetProfile* p = &db->profiles[index];
            const char* protocol = pet_protocol_name(chip->protocol);
            char hex[PET_RAW_SIZE * 2 + 1];
            size_t raw_size = pet_protocol_size(chip->protocol);
            for(unsigned j = 0; j < raw_size; ++j) snprintf(hex + j * 2, 3, "%02X", chip->raw[j]);
            char text[160];
            if(json) snprintf(text, sizeof(text), "%s{\"protocol\":\"%s\",\"id\":\"%s\",\"raw\":\"%s\",\"name\":", i ? ",\n" : "", protocol, tag.id, hex);
            else snprintf(text, sizeof(text), "%s,%s,\"%s\",\"%s\",", type ? "scan" : "profile", protocol, tag.id, hex);
            if(!emit(write, ctx, text) || !quoted(write, ctx, p->name, json) ||
               !emit(write, ctx, json ? ",\"notes\":" : ",") || !quoted(write, ctx, p->notes, json)) return false;
            uint32_t stamp = type ? db->history[i].timestamp : 0;
            if(json) snprintf(text, sizeof(text), ",\"first\":%" PRIu32 ",\"last\":%" PRIu32 ",\"scan\":%" PRIu32 "}", p->first, p->last, stamp);
            else snprintf(text, sizeof(text), ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 "\r\n", p->first, p->last, stamp);
            if(!emit(write, ctx, text)) return false;
        }
        if(json && !emit(write, ctx, type ? "\n]}\n" : "\n],\"history\":[\n")) return false;
    }
    return true;
}

void pet_scan_start(PetScan* scan, uint32_t now, bool manual) {
    scan->state = PetScanning;
    scan->started = now;
    if(manual) scan->has_last = false;
}
void pet_scan_cancel(PetScan* scan) { scan->state = PetIdle; }
bool pet_scan_timeout(PetScan* scan, uint32_t now, bool continuous) {
    if(scan->state != PetScanning || continuous || (uint32_t)(now - scan->started) < 30000) return false;
    scan->state = PetIdle;
    return true;
}
bool pet_scan_accept(PetScan* scan, const PetChip* chip, bool suppress, bool resume, uint32_t now) {
    if(scan->state != PetScanning) return false;
    bool duplicate = suppress && scan->has_last && same_id(&scan->last, chip);
    scan->last = *chip;
    scan->has_last = true;
    scan->state = resume ? PetResumePending : PetResult;
    scan->resume_at = now + (duplicate ? 750 : 3000);
    return !duplicate;
}
bool pet_scan_resume_due(PetScan* scan, uint32_t now) {
    return scan->state == PetResumePending && (int32_t)(now - scan->resume_at) >= 0;
}

bool pet_store_replace(const PetStorageOps* ops, void* context) {
    if(!ops->exists(context, PetFileTemporary)) return false;
    if(ops->exists(context, PetFileCurrent)) {
        if(ops->exists(context, PetFileBackup) && !ops->remove(context, PetFileBackup)) return false;
        if(!ops->rename(context, PetFileCurrent, PetFileBackup)) return false;
    }
    if(ops->rename(context, PetFileTemporary, PetFileCurrent)) return true;
    if(!ops->exists(context, PetFileCurrent) && ops->exists(context, PetFileBackup))
        ops->rename(context, PetFileBackup, PetFileCurrent);
    return false;
}
