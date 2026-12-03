#include "../src/pet_core.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void set_bits(uint8_t* raw, unsigned start, unsigned count, uint64_t value) {
    for(unsigned i = 0; i < count; ++i) {
        unsigned bit = start + i;
        raw[bit / 8] |= ((value >> i) & 1) << (7 - bit % 8);
    }
}
static void make_tag(uint8_t* raw, uint16_t code, uint64_t national) {
    memset(raw, 0, PET_RAW_SIZE);
    set_bits(raw, 0, 38, national); set_bits(raw, 38, 10, code); set_bits(raw, 63, 1, 1);
}
static uint32_t crc(const uint8_t* data, size_t size) {
    uint32_t c = UINT32_MAX;
    for(size_t i = 0; i < size; ++i) {
        c ^= data[i];
        for(unsigned j = 0; j < 8; ++j) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
    }
    return ~c;
}
static void repair_crc(uint8_t* bytes, size_t size) {
    uint32_t c = crc(bytes + 12, size - 12);
    for(unsigned i = 0; i < 4; ++i) bytes[8 + i] = c >> (i * 8);
}
static FILE* export_file;
static bool writer(const char* text, size_t size, void* context) {
    return fwrite(text, 1, size, context) == size;
}
static bool fail_writer(const char* text, size_t size, void* context) {
    (void)text; (void)size; (void)context; return false;
}
typedef struct {
    char paths[3][1024];
    int fail_rename;
    bool fail_remove;
    unsigned rename_count;
} TestStorage;
static bool disk_exists(void* context, PetFile file) {
    TestStorage* disk = context;
    return access(disk->paths[file], F_OK) == 0;
}
static bool disk_remove(void* context, PetFile file) {
    TestStorage* disk = context;
    return !disk->fail_remove && remove(disk->paths[file]) == 0;
}
static bool disk_rename(void* context, PetFile from, PetFile to) {
    TestStorage* disk = context;
    if((int)++disk->rename_count == disk->fail_rename) return false;
    /* Flipper's rename does not overwrite an existing destination. */
    if(disk_exists(context, to)) return false;
    return rename(disk->paths[from], disk->paths[to]) == 0;
}
static void disk_put(TestStorage* disk, PetFile file, const char* value) {
    FILE* f = fopen(disk->paths[file], "wb"); assert(f);
    assert(fwrite(value, 1, strlen(value), f) == strlen(value)); assert(!fclose(f));
}
static void disk_expect(TestStorage* disk, PetFile file, const char* expected) {
    FILE* f = fopen(disk->paths[file], "rb"); assert(f);
    char value[32] = {0}; size_t length = fread(value, 1, sizeof(value) - 1, f);
    assert(length == strlen(expected) && !strcmp(value, expected)); assert(!fclose(f));
}
static void test_storage(const char* directory) {
    TestStorage disk = {0};
    const PetStorageOps ops = { disk_exists, disk_remove, disk_rename };
    for(unsigned i = 0; i < 3; ++i)
        snprintf(disk.paths[i], sizeof(disk.paths[i]), "%s/store-%u", directory, i);
    assert(!pet_store_replace(&ops, &disk)); /* An absent temporary file cannot replace current. */
    disk_put(&disk, PetFileTemporary, "first");
    assert(pet_store_replace(&ops, &disk)); disk_expect(&disk, PetFileCurrent, "first");
    disk_put(&disk, PetFileTemporary, "second");
    disk.rename_count = 0; disk.fail_rename = 1;
    assert(!pet_store_replace(&ops, &disk)); disk_expect(&disk, PetFileCurrent, "first");
    disk.rename_count = 0; disk.fail_rename = 2;
    assert(!pet_store_replace(&ops, &disk)); /* Failed install rolls back old current. */
    disk_expect(&disk, PetFileCurrent, "first");
    disk.fail_rename = 0; disk.rename_count = 0;
    assert(pet_store_replace(&ops, &disk));
    disk_expect(&disk, PetFileCurrent, "second"); disk_expect(&disk, PetFileBackup, "first");
    disk_put(&disk, PetFileTemporary, "third");
    disk.fail_remove = true;
    assert(!pet_store_replace(&ops, &disk));
    disk_expect(&disk, PetFileCurrent, "second"); disk_expect(&disk, PetFileBackup, "first");
    disk.fail_remove = false;
    assert(!remove(disk.paths[PetFileCurrent])); /* Power loss after current -> backup. */
    assert(pet_store_replace(&ops, &disk));
    disk_expect(&disk, PetFileCurrent, "third"); disk_expect(&disk, PetFileBackup, "first");
}

static void test_scanner_settings(void) {
    PetScannerSettings settings, decoded;
    pet_scanner_settings_init(&settings);
    assert(settings.mode == 0 && settings.dwell_seconds == 5 && !settings.diagnostics && settings.scan_on_launch);
    uint8_t bytes[PET_SCANNER_STORE_SIZE], bad[PET_SCANNER_STORE_SIZE];
    assert(pet_scanner_settings_encode(&settings, bytes, sizeof(bytes)) == sizeof(bytes));
    assert(pet_scanner_settings_decode(&decoded, bytes, sizeof(bytes)));
    assert(decoded.mode == 0 && decoded.dwell_seconds == 5 && !decoded.diagnostics && decoded.scan_on_launch);
    assert(!pet_scanner_settings_encode(&settings, bytes, sizeof(bytes) - 1));
    const uint8_t dwells[] = {5, 10, 15};
    for(unsigned mode = 0; mode <= 4; ++mode) {
        for(unsigned dwell = 0; dwell < sizeof(dwells); ++dwell) {
            for(unsigned startup = 0; startup < 2; ++startup) {
                settings = (PetScannerSettings){mode, dwells[dwell], true, startup != 0};
                assert(pet_scanner_settings_encode(&settings, bytes, sizeof(bytes)) == sizeof(bytes));
                assert(pet_scanner_settings_decode(&decoded, bytes, sizeof(bytes)));
                assert(decoded.mode == mode && decoded.dwell_seconds == dwells[dwell] &&
                       decoded.diagnostics && decoded.scan_on_launch == (startup != 0));
            }
        }
    }
    for(size_t size = 0; size < sizeof(bytes); ++size)
        assert(!pet_scanner_settings_decode(&decoded, bytes, size));
    assert(!pet_scanner_settings_decode(&decoded, bytes, sizeof(bytes) + 1));
    for(unsigned at = 0; at < sizeof(bytes); ++at) {
        memcpy(bad, bytes, sizeof(bytes)); bad[at] ^= 1;
        assert(!pet_scanner_settings_decode(&decoded, bad, sizeof(bad)));
    }
    const unsigned invalid_offsets[] = {12, 13, 14, 15};
    const uint8_t invalid_values[] = {5, 2, 2, 2};
    for(unsigned i = 0; i < 4; ++i) {
        memcpy(bad, bytes, sizeof(bytes));
        bad[invalid_offsets[i]] = invalid_values[i];
        repair_crc(bad, sizeof(bad));
        decoded = settings;
        assert(!pet_scanner_settings_decode(&decoded, bad, sizeof(bad)));
        assert(decoded.mode == settings.mode && decoded.dwell_seconds == settings.dwell_seconds);
    }
    settings.mode = 5;
    assert(!pet_scanner_settings_encode(&settings, bytes, sizeof(bytes)));
    settings.mode = 0; settings.dwell_seconds = 2;
    assert(!pet_scanner_settings_encode(&settings, bytes, sizeof(bytes)));

    /* Previously written PSC1 values retain their manual/legacy modes. */
    uint8_t legacy_scanner[16] = {'P','S','C','1',16,0,0,0,0,0,0,0,0,10,1,0};
    for(uint8_t mode = 0; mode <= 4; ++mode) {
        legacy_scanner[12] = mode;
        repair_crc(legacy_scanner, sizeof(legacy_scanner));
        assert(pet_scanner_settings_decode(&decoded, legacy_scanner, sizeof(legacy_scanner)));
        assert(decoded.mode == mode && decoded.dwell_seconds == 10 && decoded.diagnostics && decoded.scan_on_launch);
        assert(pet_scanner_settings_encode(&decoded, bytes, sizeof(bytes)) == sizeof(bytes));
        assert(!memcmp(bytes, "PSC2", 4) && bytes[15] == 1);
        assert(pet_scanner_settings_decode(&settings, bytes, sizeof(bytes)) && settings.scan_on_launch);
    }
    legacy_scanner[15] = 1; repair_crc(legacy_scanner, sizeof(legacy_scanner));
    assert(!pet_scanner_settings_decode(&decoded, legacy_scanner, sizeof(legacy_scanner)));

    /* Literal legacy PET1 header: new scanner options never enter pets.bin. */
    uint8_t legacy[24] = {'P','E','T','1',24,0,0,0,0,0,0,0,0xed,3};
    repair_crc(legacy, sizeof(legacy));
    PetDatabase* db = malloc(sizeof(*db));
    assert(pet_store_decode(db, legacy, sizeof(legacy)));
    assert(!db->settings[PetSound]); /* Preserve explicitly saved legacy preference. */
    uint8_t encoded[24];
    assert(pet_store_encode(db, encoded, sizeof(encoded)) == sizeof(legacy));
    assert(!memcmp(encoded, legacy, sizeof(legacy)));
    pet_database_init(db);
    assert(pet_store_encode(db, encoded, sizeof(encoded)) == sizeof(legacy));
    assert(pet_store_decode(db, encoded, sizeof(encoded)) && db->settings[PetSound]);
    free(db);
}

static void test_learning(void) {
    PetLearning learning, decoded;
    uint8_t raw[PET_RAW_SIZE];
    make_tag(raw, 985, 123);
    pet_learning_init(&learning); /* Missing file takes the same cold-start path. */
    assert(learning.count == 0 && pet_learning_preferred(&learning) == 0);
    uint8_t bytes[PET_LEARNING_STORE_MAX], bad[PET_LEARNING_STORE_MAX];
    size_t size = pet_learning_encode(&learning, bytes, sizeof(bytes));
    assert(size == 16 && pet_learning_decode(&decoded, bytes, size));
    assert(decoded.count == 0 && pet_learning_preferred(&decoded) == 0);
    assert(!pet_learning_decode(&decoded, NULL, 0));
    assert(pet_learning_record(&learning, raw, 1, 134200, 900, 100, "mntm-012"));
    assert(pet_learning_preferred(&learning) == 1);
    assert(pet_learning_record(&learning, raw, 0, 125000, 2000, 101, "mntm-012"));
    assert(pet_learning_preferred(&learning) == 0); /* Tie favors firmware, not speed. */
    assert(pet_learning_record(&learning, raw, 2, 125000, 100, 102, "mntm-012"));
    assert(pet_learning_preferred(&learning) == 0);
    assert(pet_learning_record(&learning, raw, 1, 134200, 800, 103, "mntm-012"));
    assert(pet_learning_preferred(&learning) == 1);
    size = pet_learning_encode(&learning, bytes, sizeof(bytes));
    assert(size && pet_learning_decode(&decoded, bytes, size));
    assert(pet_learning_preferred(&decoded) == 1 && decoded.count == 4);
    for(unsigned i = 0; i < learning.count; ++i) {
        const PetLearningRecord* a = &learning.records[i];
        const PetLearningRecord* b = &decoded.records[i];
        assert(!memcmp(a->raw, b->raw, PET_RAW_SIZE));
        assert(a->mode == b->mode && a->requested_hz == b->requested_hz);
        assert(a->time_to_detection_ms == b->time_to_detection_ms && a->timestamp == b->timestamp);
        assert(!strcmp(a->firmware, b->firmware));
    }
    assert(!pet_learning_encode(&learning, bytes, size - 1));
    for(size_t length = 0; length < size; ++length)
        assert(!pet_learning_decode(&decoded, bytes, length));
    assert(!pet_learning_decode(&decoded, bytes, size + 1));
    for(size_t offset = 0; offset < size; ++offset) {
        memcpy(bad, bytes, size); bad[offset] ^= 1;
        assert(!pet_learning_decode(&decoded, bad, size));
        assert(decoded.count == 4 && pet_learning_preferred(&decoded) == 1);
    }
    /* Reject semantically invalid metadata even with a repaired checksum. */
    const unsigned offsets[] = {12, 13, 14, 15, 16 + PET_RAW_SIZE, 16 + PET_RAW_SIZE + 1};
    const uint8_t values[] = {PET_LEARNING_MAX + 1, 1, 1, 1, 3, 0};
    for(unsigned i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i) {
        memcpy(bad, bytes, size); bad[offsets[i]] = values[i]; repair_crc(bad, size);
        assert(!pet_learning_decode(&decoded, bad, size));
    }
    memcpy(bad, bytes, size); --bad[12]; repair_crc(bad, size);
    assert(!pet_learning_decode(&decoded, bad, size));
    memcpy(bad, bytes, size); memset(bad + 16 + PET_RAW_SIZE + 13, 'x', PET_LEARNING_FIRMWARE_SIZE);
    repair_crc(bad, size); assert(!pet_learning_decode(&decoded, bad, size));
    memcpy(bad, bytes, size); bad[16 + PET_RAW_SIZE + 13] = 0;
    repair_crc(bad, size); assert(!pet_learning_decode(&decoded, bad, size));
    assert(!pet_learning_record(&learning, raw, 3, 125000, 1, 1, "mntm-012"));
    PetLearning unleashed;
    pet_learning_init(&unleashed);
    assert(pet_learning_record(&unleashed, raw, 0, 134200, 1, 1, "unlshd-095"));
    assert(pet_learning_record(&unleashed, raw, 0, 125000, 2, 2, "mntm-012"));
    uint8_t mixed[PET_LEARNING_STORE_MAX];
    size_t mixed_size = pet_learning_encode(&unleashed, mixed, sizeof(mixed));
    assert(mixed_size && pet_learning_decode(&decoded, mixed, mixed_size));
    assert(decoded.count == 2 && decoded.records[0].requested_hz == 134200 &&
        decoded.records[1].requested_hz == 125000);
    assert(!pet_learning_record(&learning, raw, 0, 130000, 1, 1, "unlshd-095"));
    assert(!pet_learning_record(&learning, raw, 1, 125000, 1, 1, "mntm-012"));
    assert(!pet_learning_record(&learning, raw, 2, 134200, 1, 1, "mntm-012"));
    assert(!pet_learning_record(&learning, raw, 0, 125000, 1, 1, ""));
    assert(!pet_learning_record(&learning, raw, 0, 125000, 1, 1, NULL));
    char firmware[PET_LEARNING_FIRMWARE_SIZE + 1];
    memset(firmware, 'v', sizeof(firmware)); firmware[sizeof(firmware) - 1] = 0;
    assert(!pet_learning_record(&learning, raw, 0, 125000, 1, 1, firmware));
    assert(learning.count == 4 && pet_learning_preferred(&learning) == 1);
    pet_learning_init(&learning);
    assert(learning.count == 0 && pet_learning_preferred(&learning) == 0);
    firmware[PET_LEARNING_FIRMWARE_SIZE - 1] = 0;
    assert(pet_learning_record(&learning, raw, 0, 125000, UINT32_MAX, 0, firmware));
    for(unsigned i = 0; i < PET_LEARNING_MAX; ++i) {
        make_tag(raw, 840, i);
        assert(pet_learning_record(&learning, raw, 2, 125000, i, i + 1, "other-firmware"));
    }
    assert(learning.count == PET_LEARNING_MAX && pet_learning_preferred(&learning) == 2);
    assert(learning.records[0].timestamp == 1 && learning.records[15].timestamp == 16);
    assert(!strcmp(learning.records[0].firmware, "other-firmware"));
    size = pet_learning_encode(&learning, bytes, sizeof(bytes));
    assert(size == PET_LEARNING_STORE_MAX && pet_learning_decode(&decoded, bytes, size));
    assert(decoded.count == PET_LEARNING_MAX && pet_learning_preferred(&decoded) == 2);
    decoded.records[0].mode = 3;
    assert(!pet_learning_encode(&decoded, bad, sizeof(bad)));
    pet_learning_init(&learning);
    assert(pet_learning_record(&learning, raw, 2, 125000, 1, 1, "mntm-012"));
    assert(pet_learning_record(&learning, raw, 1, 134200, 999, 2, "mntm-012"));
    assert(pet_learning_preferred(&learning) == 1); /* Deterministic tie without firmware votes. */
    pet_learning_init(&learning);
    assert(!pet_learning_decode(&learning, bad, 0));
    assert(learning.count == 0 && pet_learning_preferred(&learning) == 0);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    uint8_t raw[PET_RAW_SIZE]; PetTag tag;
    test_scanner_settings();
    test_learning();
    make_tag(raw, 0, 0);
    assert(pet_tag_parse(&tag, raw, sizeof(raw)));
    assert(!strcmp(tag.id, "000000000000000") && tag.animal);
    assert(!pet_tag_parse(&tag, raw, 10)); assert(!pet_tag_parse(&tag, raw, 12));
    assert(!pet_tag_parse(&tag, NULL, 11));
    const uint16_t codes[] = {1, 840, 899, 900, 985, 998, 999, 1000, 1023};
    for(unsigned i = 0; i < sizeof(codes) / sizeof(codes[0]); ++i) {
        make_tag(raw, codes[i], 274877906943ULL);
        assert(pet_tag_parse(&tag, raw, sizeof(raw)));
        assert(tag.code == codes[i] && tag.national == 274877906943ULL);
        assert(strlen(tag.id) == (codes[i] < 1000 ? 15 : 16));
    }
    assert(!strcmp(pet_code_kind(985), "Manufacturer code"));
    assert(!strcmp(pet_code_kind(999), "Test code"));
    assert(!strcmp(pet_code_kind(1023), "Non-standard code"));
    make_tag(raw, 985, 123); pet_tag_parse(&tag, raw, sizeof(raw));
    assert(!strcmp(tag.id, "985000000000123"));
    PetDatabase* db = malloc(sizeof(*db)); PetDatabase* loaded = malloc(sizeof(*loaded));
    pet_database_init(db);
    assert(db->settings[PetSound]);
    assert(pet_record(db, raw, 0));
    assert(db->profiles[0].first == 0 && db->profiles[0].last == 0);
    raw[8] = 0x42;
    assert(pet_record(db, raw, 100)); assert(pet_record(db, raw, 90));
    assert(pet_record(db, raw, 120)); assert(db->profile_count == 1);
    assert(db->profiles[0].first == 90 && db->profiles[0].last == 120);
    assert(db->history_count == 4 && db->history[0].timestamp == 0);
    strcpy(db->profiles[0].name, "Milo, \"cat\"");
    strcpy(db->profiles[0].notes, "Line one\nLine two\\end");
    uint8_t* bytes = malloc(PET_STORE_MAX); uint8_t* bad = malloc(PET_STORE_MAX);
    size_t size = pet_store_encode(db, bytes, PET_STORE_MAX);
    assert(size > 0 && pet_store_decode(loaded, bytes, size));
    assert(loaded->profile_count == 1 && !strcmp(loaded->profiles[0].name, db->profiles[0].name));
    assert(!memcmp(loaded->history[3].raw, raw, PET_RAW_SIZE));
    for(unsigned i = 0; i < PET_SETTINGS_COUNT; ++i) assert(db->settings[i] == loaded->settings[i]);
    /* Persist both values of every toggle without changing profiles/history. */
    for(unsigned i = 0; i < PET_SETTINGS_COUNT; ++i) {
        bool original = db->settings[i];
        for(unsigned value = 0; value < 2; ++value) {
            db->settings[i] = value;
            size = pet_store_encode(db, bytes, PET_STORE_MAX);
            assert(size && pet_store_decode(loaded, bytes, size));
            assert(loaded->settings[i] == (bool)value);
            assert(loaded->profile_count == db->profile_count && loaded->history_count == db->history_count);
        }
        db->settings[i] = original;
    }
    size = pet_store_encode(db, bytes, PET_STORE_MAX);
    assert(!pet_store_encode(db, bytes, 8));
    for(size_t length = 0; length < size; ++length) assert(!pet_store_decode(loaded, bytes, length));
    for(size_t offset = 0; offset < size; ++offset) {
        memcpy(bad, bytes, size); bad[offset] ^= 1;
        assert(!pet_store_decode(loaded, bad, size));
    }
    memcpy(bad, bytes, size); bad[14] = PET_PROFILE_MAX + 1; repair_crc(bad, size);
    assert(!pet_store_decode(loaded, bad, size));
    memcpy(bad, bytes, size); memset(bad + 24 + PET_RAW_SIZE, 'x', PET_NAME_SIZE); repair_crc(bad, size);
    assert(!pet_store_decode(loaded, bad, size));
    /* A checksummed history entry whose ID has no matching profile is still corrupt. */
    memcpy(bad, bytes, size); bad[24 + PET_RAW_SIZE + PET_NAME_SIZE + PET_NOTES_SIZE + 8] ^= 1;
    repair_crc(bad, size); assert(!pet_store_decode(loaded, bad, size));
    /* Duplicate profile identities are rejected even with a valid checksum. */
    uint8_t second[PET_RAW_SIZE]; make_tag(second, 840, 456); assert(pet_record(db, second, 200));
    size = pet_store_encode(db, bytes, PET_STORE_MAX);
    memcpy(bad, bytes, size);
    memcpy(bad + 24 + PET_RAW_SIZE + PET_NAME_SIZE + PET_NOTES_SIZE + 8, bad + 24, PET_RAW_SIZE);
    repair_crc(bad, size); assert(!pet_store_decode(loaded, bad, size));
    char path[1024];
    for(unsigned json = 0; json < 2; ++json) {
        snprintf(path, sizeof(path), "%s/export.%s", argv[1], json ? "json" : "csv");
        export_file = fopen(path, "wb"); assert(export_file);
        assert(pet_export(db, json, writer, export_file)); assert(fclose(export_file) == 0);
    }
    assert(!pet_export(db, false, fail_writer, NULL));
    for(unsigned i = 0; i < PET_HISTORY_MAX + 3; ++i) assert(pet_record(db, second, 200 + i));
    assert(db->history_count == PET_HISTORY_MAX && db->history[0].timestamp == 203);
    pet_profile_delete(db, 1); assert(db->profile_count == 1 && db->history_count == 0);
    for(unsigned i = 1; i < PET_PROFILE_MAX; ++i) {
        make_tag(second, 840, i); assert(pet_record(db, second, 100));
    }
    make_tag(second, 840, 9999); assert(!pet_record(db, second, 200));
    assert(db->profile_count == PET_PROFILE_MAX);
    pet_history_clear(db); assert(db->history_count == 0 && db->profile_count == PET_PROFILE_MAX);
    PetScan scan = {0};
    pet_scan_start(&scan, 100, true); assert(scan.state == PetScanning);
    assert(!pet_scan_timeout(&scan, 30100, true));
    assert(!pet_scan_timeout(&scan, 30099, false)); assert(pet_scan_timeout(&scan, 30100, false));
    assert(!pet_scan_accept(&scan, raw, true, true, 30101)); /* Late callback after timeout. */
    pet_scan_start(&scan, 0, true); pet_scan_cancel(&scan);
    assert(!pet_scan_accept(&scan, raw, true, true, 1)); /* Cancelled completion ignored. */
    assert(!pet_scan_resume_due(&scan, 50000));
    pet_scan_start(&scan, 20, true);
    assert(pet_scan_accept(&scan, raw, true, true, 30));
    assert(!pet_scan_resume_due(&scan, 3029)); assert(pet_scan_resume_due(&scan, 3030));
    pet_scan_start(&scan, 3030, false); raw[9] ^= 1;
    assert(!pet_scan_accept(&scan, raw, true, true, 3040)); /* Changing extra data stays same chip. */
    assert(!pet_scan_resume_due(&scan, 3789)); assert(pet_scan_resume_due(&scan, 3790));
    pet_scan_start(&scan, 4000, true); assert(pet_scan_accept(&scan, raw, true, false, 4001));
    assert(scan.state == PetResult && !pet_scan_resume_due(&scan, 10000));
    pet_scan_start(&scan, UINT32_MAX - 1000, true);
    assert(!pet_scan_timeout(&scan, 1000, false)); assert(pet_scan_timeout(&scan, 29000, false));
    pet_scan_start(&scan, UINT32_MAX - 100, true);
    assert(pet_scan_accept(&scan, raw, false, true, UINT32_MAX - 50));
    assert(!pet_scan_resume_due(&scan, 2948)); assert(pet_scan_resume_due(&scan, 2949));
    pet_scan_cancel(&scan); assert(scan.state == PetIdle && !pet_scan_resume_due(&scan, 5000));
    test_storage(argv[1]);
    free(db); free(loaded); free(bytes); free(bad);
    puts("pet_core: parsing, profiles, corruption, export, storage rollback, duplicates and lifecycle assertions passed");
    return 0;
}
