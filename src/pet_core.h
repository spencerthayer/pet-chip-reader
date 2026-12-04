#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Largest decoded payload (FDX-B). FDX-A uses the first PET_FDXA_SIZE bytes; the rest stay zero. */
#define PET_RAW_SIZE 11
#define PET_FDXA_SIZE 5
#define PET_PROFILE_MAX 48
#define PET_HISTORY_MAX 128
#define PET_NAME_SIZE 33
#define PET_NOTES_SIZE 97
#define PET_STORE_MAX 16384
#define PET_SETTINGS_COUNT 10

/* Values double as dictionary-local firmware protocol IDs and as the stored PET2 protocol byte. */
typedef enum { PetProtocolFdxB, PetProtocolFdxA, PetProtocolCount } PetProtocol;
/* Decoded payload bytes; 0 for an unknown protocol value. */
size_t pet_protocol_size(uint8_t protocol);
const char* pet_protocol_name(uint8_t protocol);

/* One decoded chip: protocol and its firmware payload, zero-padded to PET_RAW_SIZE. */
typedef struct {
    uint8_t protocol;
    uint8_t raw[PET_RAW_SIZE];
} PetChip;

typedef enum {
    PetContinuous, PetAutoResume, PetSuppressDuplicates, PetVibration, PetSound,
    PetLed, PetAutoSave, PetFullId, PetDecodedFields, PetSavedNames,
} PetSetting;

/* Separate scanner.cfg format. PET1 database settings and exports stay unchanged. */
#define PET_SCANNER_STORE_SIZE 16
typedef struct {
    uint8_t mode; /* Firmware=0, native 134200=1, native 125000=2, automatic=3, auto detect=4. */
    uint8_t dwell_seconds;
    bool diagnostics;
    bool scan_on_launch;
} PetScannerSettings;
void pet_scanner_settings_init(PetScannerSettings* settings);
size_t pet_scanner_settings_encode(
    const PetScannerSettings* settings, uint8_t* output, size_t capacity);
bool pet_scanner_settings_decode(
    PetScannerSettings* output, const uint8_t* input, size_t size);

/* Separate learning file. Never stored in PET1 or PSC1. Records are oldest first. */
#define PET_LEARNING_MAX 16
#define PET_LEARNING_FIRMWARE_SIZE 32
#define PET_LEARNING_STORE_MAX (16 + PET_LEARNING_MAX * (PET_RAW_SIZE + 13 + PET_LEARNING_FIRMWARE_SIZE))
typedef struct {
    uint8_t raw[PET_RAW_SIZE];
    uint8_t mode;
    uint32_t requested_hz;
    uint32_t time_to_detection_ms;
    uint32_t timestamp;
    char firmware[PET_LEARNING_FIRMWARE_SIZE];
} PetLearningRecord;
typedef struct {
    uint8_t count;
    PetLearningRecord records[PET_LEARNING_MAX];
} PetLearning;
void pet_learning_init(PetLearning* learning);
/* Only call after strict decoder validation. Raw11 is an FDX-B payload, not the frame CRC;
 * FDX-A reads are not learned, so PLR1 stays FDX-B only.
 * Mode 0 accepts firmware 125000 or 134200 Hz; modes 1/2 require 134200/125000.
 * Invalid metadata returns false without changing the learning window. */
bool pet_learning_record(
    PetLearning* learning, const uint8_t raw[PET_RAW_SIZE], uint8_t mode,
    uint32_t requested_hz, uint32_t time_to_detection_ms, uint32_t timestamp,
    const char* firmware);
/* Most successes in the last 16; ties favor lower mode, starting with firmware. */
uint8_t pet_learning_preferred(const PetLearning* learning);
size_t pet_learning_encode(const PetLearning* learning, uint8_t* output, size_t capacity);
/* Failed decoding leaves output unchanged. Missing/corrupt files fall back to init. */
bool pet_learning_decode(PetLearning* output, const uint8_t* input, size_t size);

typedef struct {
    PetChip chip;
    uint16_t code; /* FDX-B only. */
    uint64_t national; /* FDX-B only. */
    bool animal; /* FDX-B only. */
    bool extra; /* FDX-B only. */
    char id[17]; /* FDX-B: 15 or 16 decimal digits. FDX-A: 10 hex digits, parity bits removed. */
} PetTag;

typedef struct {
    PetChip chip;
    char name[PET_NAME_SIZE];
    char notes[PET_NOTES_SIZE];
    uint32_t first;
    uint32_t last;
} PetProfile;

typedef struct {
    PetChip chip;
    uint32_t timestamp;
} PetHistory;

typedef struct {
    bool settings[PET_SETTINGS_COUNT];
    uint16_t profile_count;
    uint16_t history_count;
    PetProfile profiles[PET_PROFILE_MAX];
    PetHistory history[PET_HISTORY_MAX];
} PetDatabase;

typedef enum { PetIdle, PetScanning, PetResult, PetResumePending } PetScanState;
typedef struct {
    PetScanState state;
    uint32_t started;
    uint32_t resume_at;
    bool has_last;
    PetChip last;
} PetScan;

typedef bool (*PetWrite)(const char* text, size_t size, void* context);

/* Rejects unknown protocols and FDX-A payloads with nonzero padding. */
bool pet_tag_parse(PetTag* tag, const PetChip* chip);
const char* pet_code_kind(uint16_t code);
void pet_database_init(PetDatabase* db);
int pet_profile_find(const PetDatabase* db, const PetChip* chip);
/* Returns false at profile capacity, without modifying the database. History is a rolling window. */
bool pet_record(PetDatabase* db, const PetChip* chip, uint32_t timestamp);
void pet_profile_delete(PetDatabase* db, uint16_t index);
void pet_history_clear(PetDatabase* db);
typedef enum { PetFileCurrent, PetFileBackup, PetFileTemporary } PetFile;
typedef struct {
    bool (*exists)(void* context, PetFile file);
    bool (*remove)(void* context, PetFile file);
    bool (*rename)(void* context, PetFile source, PetFile destination);
} PetStorageOps;
/* Install an already synced temporary file. Keep the old current file recoverable on failure. */
bool pet_store_replace(const PetStorageOps* ops, void* context);

/* Always writes PET2, which stores a protocol byte before each payload. */
size_t pet_store_encode(const PetDatabase* db, uint8_t* output, size_t capacity);
/* Reads PET2 and legacy PET1 (FDX-B only). On failure, output is unspecified.
 * Callers load into a separate candidate database. */
bool pet_store_decode(PetDatabase* output, const uint8_t* input, size_t size);
bool pet_export(const PetDatabase* db, bool json, PetWrite write, void* context);
void pet_scan_start(PetScan* scan, uint32_t now, bool manual);
void pet_scan_cancel(PetScan* scan);
bool pet_scan_timeout(PetScan* scan, uint32_t now, bool continuous);
bool pet_scan_accept(PetScan* scan, const PetChip* chip, bool suppress, bool resume, uint32_t now);
bool pet_scan_resume_due(PetScan* scan, uint32_t now);
