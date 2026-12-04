#include "pet_core.h"
#include "rfid/scanner_backend.h"
#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_adc.h>
#include "rfid/relative_signal.h"
#include "rfid/pin_capture.h"
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/elements.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <gui/modules/variable_item_list.h>
#include <gui/modules/text_input.h>
#include <gui/modules/text_box.h>
#include <notification/notification_messages.h>
#include <storage/storage.h>
#include <lfrfid/lfrfid_worker.h>
#include <toolbox/protocols/protocol_dict.h>
#include <datetime/datetime.h>
#include <toolbox/version.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

#ifndef PET_DIR
#define PET_DIR EXT_PATH("apps_data/pet_chip_reader")
#endif
#define PET_FILE PET_DIR "/pets.bin"
#define PET_BACKUP PET_DIR "/pets.bak"
#define PET_TEMP PET_DIR "/pets.tmp"
#define PET_SCANNER_FILE PET_DIR "/scanner.cfg"
#define PET_SCANNER_BACKUP PET_DIR "/scanner.bak"
#define PET_SCANNER_TEMP PET_DIR "/scanner.tmp"
#define PET_LEARNING_FILE PET_DIR "/learning.bin"
#define PET_LEARNING_BACKUP PET_DIR "/learning.bak"
#define PET_LEARNING_TEMP PET_DIR "/learning.tmp"
#define PET_PIN_FILE PET_DIR "/pin_capture.csv"
#define PET_PIN_BACKUP PET_DIR "/pin_capture.bak"
#define AAHA_URL "https://www.aaha.org/for-veterinary-professionals/microchip-search/"

enum { ViewMenu, ViewScan, ViewWidget, ViewSettings, ViewInput, ViewText, ViewCount };
typedef enum {
    PageHome, PageScan, PageResult, PageActions, PageProfiles, PageHistory,
    PageProfile, PageDetails, PageLookup, PageSettings, PageExport, PageInput,
    PageConfirmDelete, PageConfirmClear, PageMessage, PageDiagnostics,
    PageAdvanced, PageConfirmLearning, PagePinMenu, PagePinCapture,
} PetPage;
enum {
    EventScan = 1, EventProfiles, EventHistory, EventSettings, EventHelp,
    EventActions, EventDetails, EventLookup, EventSave, EventName, EventNotes,
    EventDelete, EventConfirm, EventExport, EventCsv, EventJson, EventClear,
    EventEditDone, EventResultBack, EventDiagnostics, EventDiagnosticExport,
    EventProfileActions, EventAdvanced, EventManualScan, EventResetLearning, EventStartup,
    EventPinCapture, EventPinHelp, EventPinNewFile,
    EventScannerSettingBase = 500,
    EventProfileBase = 100, EventHistoryBase = 200, EventSettingBase = 400, EventPinConditionBase = 700,
};
enum { ScannerMode, ScannerDwell, ScannerDiagnostics, ScannerSettingCount };
typedef struct {
    uint32_t seconds;
    uint32_t requested_hz;
    uint8_t lines; /* 0..10 from chip bit-timing on the receive pin, not distance. */
    uint8_t percent_a, percent_b;
} ScanModel;
/* Each carrier condition records this long per source; summaries skip the settle time. */
#define PIN_SEGMENT_MS 4000u
#define PIN_SETTLE_MS 1000u
#define PIN_STEADY_MAX 48u
typedef struct {
    bool active;
    bool source_running;
    uint8_t condition;
    uint8_t segment; /* Index into the condition's source list. */
    uint8_t steady; /* Bursts after the settle time, summarized on screen. */
    uint32_t segment_ms;
    uint32_t source_ms; /* Reader restarts after each validated read reset this. */
    uint32_t bursts;
    uint32_t decodes;
    uint32_t restarts;
    uint32_t run_epoch;
    uint32_t run_seq;
    uint32_t low_rail;
    uint32_t low_bursts;
    uint32_t found_ms; /* Search: time of the first validated read. */
    uint32_t frame_bursts;
    File* file;
    uint16_t* samples;
    uint32_t* offsets;
    FuriString* summary;
    uint16_t p2[PIN_STEADY_MAX], p98[PIN_STEADY_MAX], min[PIN_STEADY_MAX], max[PIN_STEADY_MAX];
} PinCapture;
typedef struct {
    ViewDispatcher* dispatcher;
    Gui* gui;
    Storage* storage;
    NotificationApp* notifications;
    Submenu* menu;
    VariableItem* startup_item;
    Widget* widget;
    VariableItemList* settings;
    VariableItem* setting_items[PET_SETTINGS_COUNT];
    VariableItem* scanner_items[ScannerSettingCount];
    TextInput* input;
    TextBox* text;
    View* scan_view;
    FuriString* content;
    ProtocolDict* dict;
    PetScanner* worker;
    PetScannerSettings scanner_settings;
    PetScannerStatus scanner_status;
    bool scanner_settings_locked;
    PetLearning learning;
    bool learning_locked;
    const NotificationSequence* scan_led;
    uint32_t scan_led_hz;
    bool frame_feedback_active;
    uint32_t frame_feedback_ms;
    bool scan_cancelled;
    bool scan_diagnostics;
    bool scan_attempted;
    bool diagnostics_saved;
    bool read_diagnostics_saved;
    PetDatabase* db;
    PetScan scan;
    PetTag tag;
    PetPage page;
    PetPage return_page;
    int profile;
    bool editing_notes;
    bool storage_locked;
    bool dirty;
    bool detection_saved;
    bool detection_recorded;
    bool recognized_temperature;
    bool fdxa_available; /* Firmware FDX-A descriptor found: dictionary-local ID 1. */
    bool backlight_held;
    FuriHalAdcHandle* adc;
    uint16_t* signal_samples;
    uint32_t* signal_offsets;
    PetRelativeSignal relative;
    PetRelativeSignal relative_a;
    uint32_t relative_at_ms;
    uint32_t signal_click_ms;
    PinCapture pin;
    uint32_t pin_runs;
    char temperature[32];
    char edit[PET_NOTES_SIZE];
    char status[80];
} PetApp;

static void show_home(PetApp* app);
#ifdef PET_DOCUMENTATION_BUILD
void pet_documentation_ready(void* context, void* argument);
#endif
static void show_result(PetApp* app);
static void show_profiles(PetApp* app);
static void show_history(PetApp* app);
static void show_profile(PetApp* app);
static void show_settings(PetApp* app);
static void start_scan(PetApp* app, bool manual);
static void show_advanced(PetApp* app);
static void start_scan_mode(PetApp* app, bool manual, PetScannerMode mode);
static void show_diagnostics(PetApp* app);
static void persist_diagnostics(PetApp* app);
static void show_pin_menu(PetApp* app);

static uint32_t now_ms(void) {
    return (uint32_t)((uint64_t)furi_get_tick() * 1000u / furi_kernel_get_tick_frequency());
}
static uint32_t timestamp(void) {
    DateTime date;
    furi_hal_rtc_get_datetime(&date);
    if(date.year < 2020 || date.year > 2099) return 0;
    return datetime_datetime_to_timestamp(&date);
}
static void format_date(uint32_t value, char* out, size_t size) {
    if(!value) { snprintf(out, size, "Unknown (RTC unset)"); return; }
    DateTime date;
    datetime_timestamp_to_datetime(value, &date);
    snprintf(out, size, "%04u-%02u-%02u %02u:%02u", date.year, date.month, date.day, date.hour, date.minute);
}

static bool exists(PetApp* app, const char* path) {
    return storage_common_stat(app->storage, path, NULL) == FSE_OK;
}
typedef struct { PetApp* app; const char* paths[3]; } StoragePaths;
static bool file_exists(void* context, PetFile file) {
    StoragePaths* paths = context;
    return exists(paths->app, paths->paths[file]);
}
static bool file_remove(void* context, PetFile file) {
    StoragePaths* paths = context;
    return storage_common_remove(paths->app->storage, paths->paths[file]) == FSE_OK;
}
static bool file_rename(void* context, PetFile from, PetFile to) {
    StoragePaths* paths = context;
    return storage_common_rename(paths->app->storage, paths->paths[from], paths->paths[to]) == FSE_OK;
}
static const PetStorageOps storage_ops = {
    .exists = file_exists, .remove = file_remove, .rename = file_rename,
};
static bool save_database(PetApp* app, const PetDatabase* db) {
    if(app->storage_locked) {
        snprintf(app->status, sizeof(app->status), "Corrupt storage preserved. Changes are RAM only.");
        return false;
    }
    if(storage_sd_status(app->storage) != FSE_OK ||
       (storage_common_mkdir(app->storage, PET_DIR) != FSE_OK && !exists(app, PET_DIR))) {
        snprintf(app->status, sizeof(app->status), "SD unavailable. Changes are RAM only.");
        return false;
    }
    uint8_t* data = malloc(PET_STORE_MAX);
    size_t size = pet_store_encode(db, data, PET_STORE_MAX);
    File* file = storage_file_alloc(app->storage);
    bool ok = size && storage_file_open(file, PET_TEMP, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    if(ok) ok = storage_file_write(file, data, size) == size && storage_file_sync(file);
    if(storage_file_is_open(file) && !storage_file_close(file)) ok = false;
    storage_file_free(file);
    free(data);
    StoragePaths paths = { app, { PET_FILE, PET_BACKUP, PET_TEMP } };
    if(ok) ok = pet_store_replace(&storage_ops, &paths);
    snprintf(app->status, sizeof(app->status), "%s", ok ? "Saved to SD" : "SD write failed. Changes are RAM only.");
    if(ok) app->dirty = false;
    return ok;
}

static void load_database(PetApp* app) {
    pet_database_init(app->db);
    if(storage_sd_status(app->storage) != FSE_OK) {
        snprintf(app->status, sizeof(app->status), "No SD. Scanning is available; storage is not.");
        return;
    }
    const char* path = PET_FILE;
    bool recovered = false;
    if(!exists(app, path)) {
        if(exists(app, PET_BACKUP)) { path = PET_BACKUP; recovered = true; }
        else { snprintf(app->status, sizeof(app->status), "New local database"); return; }
    }
    File* file = storage_file_alloc(app->storage);
    bool ok = storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING);
    size_t size = ok ? storage_file_size(file) : 0;
    uint8_t* bytes = malloc(PET_STORE_MAX);
    PetDatabase* candidate = malloc(sizeof(PetDatabase));
    ok = ok && size >= 24 && size <= PET_STORE_MAX && storage_file_read(file, bytes, size) == size;
    if(ok) ok = pet_store_decode(candidate, bytes, size);
    if(storage_file_is_open(file)) storage_file_close(file);
    storage_file_free(file);
    free(bytes);
    if(ok) {
        memcpy(app->db, candidate, sizeof(PetDatabase));
        snprintf(app->status, sizeof(app->status), "%s", recovered ? "Recovered previous saved database" : "Local database loaded");
    } else {
        app->storage_locked = true;
        snprintf(app->status, sizeof(app->status), "Unreadable database preserved. Storage locked.");
    }
    free(candidate);
}

static void load_scanner_settings(PetApp* app) {
    pet_scanner_settings_init(&app->scanner_settings);
    const char* path = PET_SCANNER_FILE;
    if(!exists(app, path)) {
        if(exists(app, PET_SCANNER_BACKUP)) path = PET_SCANNER_BACKUP;
        else return;
    }
    uint8_t bytes[PET_SCANNER_STORE_SIZE];
    File* file = storage_file_alloc(app->storage);
    bool ok = storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING);
    ok = ok && storage_file_size(file) == sizeof(bytes) &&
         storage_file_read(file, bytes, sizeof(bytes)) == sizeof(bytes) &&
         pet_scanner_settings_decode(&app->scanner_settings, bytes, sizeof(bytes));
    if(storage_file_is_open(file)) storage_file_close(file);
    storage_file_free(file);
    if(!ok) {
        app->scanner_settings_locked = true;
        snprintf(app->status, sizeof(app->status), "Invalid scanner.cfg preserved. Firmware defaults; settings RAM only.");
    }
}

static bool save_scanner_settings(PetApp* app) {
    if(app->scanner_settings_locked) {
        snprintf(app->status, sizeof(app->status), "Invalid scanner.cfg preserved. Scanner settings are RAM only.");
        return false;
    }
    uint8_t bytes[PET_SCANNER_STORE_SIZE];
    size_t size = pet_scanner_settings_encode(&app->scanner_settings, bytes, sizeof(bytes));
    storage_common_mkdir(app->storage, PET_DIR);
    File* file = storage_file_alloc(app->storage);
    bool ok = size && storage_file_open(file, PET_SCANNER_TEMP, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    if(ok) ok = storage_file_write(file, bytes, size) == size && storage_file_sync(file);
    if(storage_file_is_open(file) && !storage_file_close(file)) ok = false;
    storage_file_free(file);
    StoragePaths paths = { app, { PET_SCANNER_FILE, PET_SCANNER_BACKUP, PET_SCANNER_TEMP } };
    if(ok) ok = pet_store_replace(&storage_ops, &paths);
    if(!ok) snprintf(app->status, sizeof(app->status), "Scanner settings not saved. Check SD; changes are RAM only.");
    return ok;
}

static void load_learning(PetApp* app) {
    pet_learning_init(&app->learning);
    const char* path = PET_LEARNING_FILE;
    if(!exists(app, path)) {
        if(exists(app, PET_LEARNING_BACKUP)) path = PET_LEARNING_BACKUP;
        else return;
    }
    uint8_t bytes[PET_LEARNING_STORE_MAX];
    File* file = storage_file_alloc(app->storage);
    bool ok = storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING);
    size_t size = ok ? storage_file_size(file) : 0;
    ok = ok && size >= 16 && size <= sizeof(bytes) && storage_file_read(file, bytes, size) == size &&
         pet_learning_decode(&app->learning, bytes, size);
    if(storage_file_is_open(file)) storage_file_close(file);
    storage_file_free(file);
    if(!ok) {
        pet_learning_init(&app->learning);
        app->learning_locked = true;
        snprintf(app->status, sizeof(app->status), "Invalid learning.bin kept. Auto uses defaults; learning RAM only.");
    }
}

static bool save_learning(PetApp* app) {
    if(app->learning_locked) return false;
    uint8_t bytes[PET_LEARNING_STORE_MAX];
    size_t size = pet_learning_encode(&app->learning, bytes, sizeof(bytes));
    storage_common_mkdir(app->storage, PET_DIR);
    File* file = storage_file_alloc(app->storage);
    bool ok = size && storage_file_open(file, PET_LEARNING_TEMP, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    if(ok) ok = storage_file_write(file, bytes, size) == size && storage_file_sync(file);
    if(storage_file_is_open(file) && !storage_file_close(file)) ok = false;
    storage_file_free(file);
    StoragePaths paths = { app, { PET_LEARNING_FILE, PET_LEARNING_BACKUP, PET_LEARNING_TEMP } };
    return ok && pet_store_replace(&storage_ops, &paths);
}

static void learn_detection(PetApp* app, const uint8_t* raw) {
    const PetScannerStatus* s = &app->scanner_status;
    const Version* version = version_get();
    char firmware[32];
    snprintf(firmware, sizeof(firmware), "%.19s %.10s",
        version_get_version(version), version_get_githash(version));
    if(pet_learning_record(&app->learning, raw, s->active_mode, s->requested_hz,
        s->time_to_first_ms, timestamp(), firmware) && !save_learning(app))
        snprintf(app->status, sizeof(app->status), "Scan preference RAM only. Check SD or reset corrupt preferences.");
}

static void backlight_hold(PetApp* app, bool hold) {
    if(app->backlight_held == hold) return;
    notification_message(app->notifications, hold ? &sequence_display_backlight_enforce_on :
                                                    &sequence_display_backlight_enforce_auto);
    app->backlight_held = hold;
}

static void signal_meter_stop(PetApp* app) {
    if(app->adc) furi_hal_adc_release(app->adc);
    app->adc = NULL;
}

static void signal_meter_start(PetApp* app) {
    pet_signal_reset(&app->relative);
    pet_signal_reset(&app->relative_a);
    app->relative_at_ms = 0;
    app->signal_click_ms = 0;
    if(app->adc) return;
    app->adc = furi_hal_adc_acquire();
    if(!app->adc) return;
    /* No oversampling. Averaging would collapse the envelope to its midpoint. */
    furi_hal_adc_configure_ex(app->adc, FuriHalAdcScale2048, FuriHalAdcClockSync64,
        FuriHalAdcOversampleNone, FuriHalAdcSamplingtime24_5);
}

/* One burst of the receive pin with each sample's cycle offset. The meter and pin
 * capture share this, so captured data matches what rel % sees. */
static void read_pin_burst(PetApp* app, uint16_t* samples, uint32_t* offsets) {
    uint32_t start = furi_hal_cortex_timer_get(0).start;
    for(unsigned i = 0; i < PET_PIN_SAMPLES; ++i) {
        offsets[i] = furi_hal_cortex_timer_get(0).start - start;
        samples[i] = furi_hal_adc_read(app->adc, FuriHalAdcChannel14);
    }
}

static const NotificationMessage solid_blue = {
    .type = NotificationMessageTypeLedBlue, .data.led.value = 255,
};
static const NotificationSequence scan_blue_solid = {
    &solid_blue, &message_red_0, &message_green_0, &message_do_not_reset, NULL,
};
static const NotificationMessage solid_purple_red = {
    .type = NotificationMessageTypeLedRed, .data.led.value = 128,
};
static const NotificationSequence scan_purple_solid = {
    &solid_purple_red, &message_green_0, &solid_blue, &message_do_not_reset, NULL,
};
static const NotificationSequence scan_lights_off = {
    &message_red_0, &message_green_0, &message_blue_0, NULL,
};

static void stop_scan_led(PetApp* app) {
    if(app->scan_led) {
        notification_message(app->notifications, &sequence_blink_stop);
        notification_message(app->notifications, &scan_lights_off);
    }
    app->scan_led = NULL;
    app->scan_led_hz = 0;
}
/* Volume is set per click to half the rel percentage (0..0.5) just before it is queued. */
static NotificationMessage signal_click_on = {
    .type = NotificationMessageTypeSoundOn,
    .data.sound = {.frequency = 660.0f, .volume = 0.0f},
};
static const NotificationSequence signal_click = {
    &signal_click_on, &message_delay_10, &message_sound_off, NULL,
};

static const NotificationMessage orange_red = {
    .type = NotificationMessageTypeLedRed, .data.led.value = 255,
};
static const NotificationMessage orange_green = {
    .type = NotificationMessageTypeLedGreen, .data.led.value = 48,
};
static const NotificationSequence scan_orange = {
    &orange_red, &orange_green, &message_blue_0, &message_delay_100, NULL,
};
static const NotificationMessage frame_chirp = {
    .type = NotificationMessageTypeSoundOn,
    .data.sound = {.frequency = 880.0f, .volume = 0.5f},
};
static const NotificationSequence frame_tone = {
    &frame_chirp, &message_delay_25, &message_sound_off, NULL,
};

static void update_scan_led(PetApp* app) {
    const PetScannerStatus* status = &app->scanner_status;
    bool frame = status->state == PetScannerReading && status->frame_sensed;
    uint32_t now = now_ms();
    bool pulse = frame && (!app->frame_feedback_active ||
        (uint32_t)(now - app->frame_feedback_ms) >= 300u);
    app->frame_feedback_active = frame;
    if(pulse) {
        app->frame_feedback_ms = now;
        if(app->db->settings[PetSound]) notification_message(app->notifications, &frame_tone);
    }
    if(!app->db->settings[PetLed] ||
       (status->state != PetScannerStarting && status->state != PetScannerReading)) {
        stop_scan_led(app);
        return;
    }
    if(app->scan_led && app->scan_led_hz != status->requested_hz) stop_scan_led(app);
    /* Orange signals an accepted frame; otherwise the color indicates carrier. */
    const NotificationSequence* sequence =
        status->requested_hz >= 130000 ? &scan_purple_solid : &scan_blue_solid;
    if(frame) sequence = &scan_orange;
    if(app->scan_led != sequence) {
        if(frame || app->scan_led == &scan_orange) stop_scan_led(app);
        app->scan_led = sequence;
        if(!frame) notification_message(app->notifications, sequence);
    }
    if(frame && pulse) notification_message(app->notifications, &scan_orange);
    app->scan_led_hz = status->requested_hz;
}

static void stop_worker(PetApp* app) {
    pet_scanner_get_status(app->worker, &app->scanner_status);
    if(app->scanner_status.state == PetScannerStarting ||
       app->scanner_status.state == PetScannerReading ||
       app->scanner_status.state == PetScannerSwitching) app->scan_cancelled = true;
    pet_scanner_stop(app->worker);
    stop_scan_led(app);
    signal_meter_stop(app);
    backlight_hold(app, false);
    app->frame_feedback_active = false;
    pet_scanner_get_status(app->worker, &app->scanner_status);
    persist_diagnostics(app);
}
static const NotificationSequence result_tone = {
    &message_note_c5, &message_delay_100, &message_note_e5, &message_delay_100,
    &message_note_g5, &message_delay_100, &message_sound_off, NULL,
};
static const NotificationSequence result_haptic = {
    &message_vibro_on, &message_delay_250, &message_vibro_off, NULL,
};
static void notify_result(PetApp* app) {
    if(app->db->settings[PetVibration]) notification_message(app->notifications, &result_haptic);
    if(app->db->settings[PetLed]) notification_message(app->notifications, &sequence_blink_green_100);
    if(app->db->settings[PetSound]) notification_message(app->notifications, &result_tone);
}

static void send_event(PetApp* app, uint32_t event) {
    view_dispatcher_send_custom_event(app->dispatcher, event);
}
static void menu_callback(void* context, uint32_t event) { send_event(context, event); }
static void button_callback(GuiButtonType button, InputType type, void* context) {
    if(type != InputTypeShort) return;
    PetApp* app = context;
    if(app->page == PageConfirmDelete || app->page == PageConfirmClear || app->page == PageConfirmLearning)
        send_event(app, button == GuiButtonTypeRight ? EventConfirm : EventResultBack);
    else if(app->page == PageResult)
        send_event(app, button == GuiButtonTypeRight ? EventScan : EventActions);
    else if(app->page == PageProfile)
        send_event(app, button == GuiButtonTypeRight ? EventProfileActions : EventResultBack);
}
static void input_done(void* context) { send_event(context, EventEditDone); }
static void menu_begin(PetApp* app, PetPage page, const char* title) {
    app->page = page;
    submenu_reset(app->menu);
    submenu_set_header(app->menu, title);
}
static void menu_item(PetApp* app, const char* label, uint32_t event) {
    submenu_add_item(app->menu, label, event, menu_callback, app);
}
static void menu_show(PetApp* app) { view_dispatcher_switch_to_view(app->dispatcher, ViewMenu); }
static void show_text(PetApp* app, PetPage page, PetPage back) {
    app->page = page; app->return_page = back;
    text_box_set_text(app->text, furi_string_get_cstr(app->content));
    text_box_set_focus(app->text, TextBoxFocusStart);
    view_dispatcher_switch_to_view(app->dispatcher, ViewText);
}
static void show_message(PetApp* app, const char* message, PetPage back) {
    furi_string_set(app->content, message);
    show_text(app, PageMessage, back);
}
static void show_home(PetApp* app) {
    pet_scan_cancel(&app->scan);
    menu_begin(app, PageHome, "Pet Chip");
    menu_item(app, "Scan Pet", EventScan);
    menu_item(app, "Saved Pets", EventProfiles);
    menu_item(app, "History", EventHistory);
    menu_item(app, "Settings", EventSettings);
    menu_item(app, "Help / storage status", EventHelp);
    menu_show(app);
}

static void scan_draw(Canvas* canvas, void* context) {
    ScanModel* model = context;
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 9, AlignCenter, AlignBottom, "Pet Chip");
    canvas_set_font(canvas, FontSecondary);
    char elapsed[40];
    snprintf(elapsed, sizeof(elapsed), "Searching... %lus", (unsigned long)model->seconds);
    canvas_draw_str_aligned(canvas, 64, 20, AlignCenter, AlignBottom, elapsed);
    /* Side lines are chip bit-timing on the receive pin, not RSSI or distance. */
    canvas_draw_rframe(canvas, 47, 24, 34, 16, 7);
    canvas_draw_line(canvas, 55, 25, 55, 39);
    canvas_draw_line(canvas, 73, 25, 73, 39);
    for(unsigned i = 0; i < model->lines && i < 10; ++i) {
        int half = 2 + (int)i;
        int y = 32;
        canvas_draw_line(canvas, 43 - (int)i * 3, y - half, 43 - (int)i * 3, y + half);
        canvas_draw_line(canvas, 85 + (int)i * 3, y - half, 85 + (int)i * 3, y + half);
    }
    const char* freq = model->requested_hz >= 130000 ? "134.2 kHz" :
                       model->requested_hz ? "125 kHz" : "Carrier";
    snprintf(elapsed, sizeof(elapsed), "%s A:%u%% B:%u%%", freq, model->percent_a, model->percent_b);
    canvas_draw_str_aligned(canvas, 64, 50, AlignCenter, AlignBottom, elapsed);
    elements_button_left(canvas, "Cancel");
    elements_button_right(canvas, "Restart");
}
static bool scan_input(InputEvent* input, void* context) {
    PetApp* app = context;
    if(input->type == InputTypeShort && input->key == InputKeyRight) { send_event(app, EventScan); return true; }
    if(input->type == InputTypeShort && input->key == InputKeyLeft) { send_event(app, EventResultBack); return true; }
    return false;
}
static void start_scan(PetApp* app, bool manual) {
    start_scan_mode(app, manual, app->scanner_settings.mode);
}
static void show_initial(PetApp* app) {
    if(app->scanner_settings.scan_on_launch) start_scan(app, true);
    else show_home(app);
}
static void start_scan_mode(PetApp* app, bool manual, PetScannerMode mode) {
    stop_worker(app);
    if(!app->worker) {
        show_message(app, "Firmware FDX-B decoder unavailable or incompatible. Install the app built for this firmware/SDK.", PageHome);
        return;
    }
    app->scan_cancelled = false;
    app->scan_diagnostics = app->scanner_settings.diagnostics;
    app->scan_attempted = true;
    app->diagnostics_saved = false;
    app->read_diagnostics_saved = false;
    pet_scan_start(&app->scan, now_ms(), manual);
    app->recognized_temperature = false;
    PetScannerConfig config = {
        .mode = mode,
        .preferred_mode = pet_learning_preferred(&app->learning),
        .dwell_ms = (uint32_t)app->scanner_settings.dwell_seconds * 1000u,
        .timeout_ms = app->db->settings[PetContinuous] ? 0 : 30000,
        .diagnostics = app->scanner_settings.diagnostics,
    };
    if(!pet_scanner_start(app->worker, &config)) {
        stop_worker(app);
        pet_scan_cancel(&app->scan);
        char error[224];
        snprintf(error, sizeof(error), "Scanner start failed: %s\nUse Advanced > Scan strategy > Firmware for a manual compatibility test.",
            app->scanner_status.error);
        show_message(app, error, PageHome);
        return;
    }
    pet_scanner_get_status(app->worker, &app->scanner_status);
    update_scan_led(app);
    app->page = PageScan;
    signal_meter_start(app);
    backlight_hold(app, true);
    with_view_model(app->scan_view, ScanModel * model, {
        model->seconds = 0; model->lines = 0; model->percent_a = 0; model->percent_b = 0;
        model->requested_hz = app->scanner_status.requested_hz;
    }, true);
    view_dispatcher_switch_to_view(app->dispatcher, ViewScan);
}
static void show_result(PetApp* app) {
    app->page = PageResult;
    widget_reset(app->widget);
    char detected[24];
    snprintf(detected, sizeof(detected), "%s detected", pet_protocol_name(app->tag.chip.protocol));
    const char* title = detected;
    int p = pet_profile_find(app->db, &app->tag.chip);
    if(app->db->settings[PetSavedNames] && p >= 0 && app->db->profiles[p].name[0]) title = app->db->profiles[p].name;
    widget_add_text_box_element(app->widget, 0, 0, 128, 14, AlignCenter, AlignTop, title, true);
    const char* id = app->db->settings[PetFullId] ? app->tag.id : "Identifier hidden";
    widget_add_string_element(app->widget, 64, 27, AlignCenter, AlignBottom, FontPrimary, id);
    char extra[48];
    if(!app->db->settings[PetDecodedFields])
        snprintf(extra, sizeof(extra), "%s decoder validated", pet_protocol_name(app->tag.chip.protocol));
    else if(app->tag.chip.protocol == PetProtocolFdxA) snprintf(extra, sizeof(extra), "No country or maker code");
    else snprintf(extra, sizeof(extra), "%s %u", pet_code_kind(app->tag.code), app->tag.code);
    widget_add_string_element(app->widget, 64, 39, AlignCenter, AlignBottom, FontSecondary, extra);
    widget_add_string_element(app->widget, 64, 49, AlignCenter, AlignBottom, FontSecondary,
        app->scan.state == PetResumePending ? "Resuming in 3s. OK: details." : (app->detection_saved ? "Saved Pet" : "Not saved"));
    widget_add_button_element(app->widget, GuiButtonTypeCenter, "Details", button_callback, app);
    widget_add_button_element(app->widget, GuiButtonTypeRight, "Scan", button_callback, app);
    view_dispatcher_switch_to_view(app->dispatcher, ViewWidget);
}
static void show_actions(PetApp* app) {
    pet_scan_cancel(&app->scan);
    menu_begin(app, PageActions, "Detected chip");
    menu_item(app, "Details / raw data", EventDetails);
    menu_item(app, "AAHA lookup URL", EventLookup);
    menu_item(app, "Save / open pet profile", EventSave);
    menu_item(app, "Scan again", EventScan);
    menu_show(app);
}
static void show_profiles(PetApp* app) {
    menu_begin(app, PageProfiles, "Pet profiles (max 48)");
    for(unsigned i = 0; i < app->db->profile_count; ++i) {
        PetProfile* p = &app->db->profiles[i];
        PetTag tag; pet_tag_parse(&tag, &p->chip);
        menu_item(app, app->db->settings[PetSavedNames] && p->name[0] ? p->name : tag.id, EventProfileBase + i);
    }
    if(!app->db->profile_count) menu_item(app, "No saved profiles", EventResultBack);
    menu_show(app);
}
static void show_history(PetApp* app) {
    menu_begin(app, PageHistory, "Recent scans (max 128)");
    for(int i = app->db->history_count - 1; i >= 0; --i) {
        PetTag tag; pet_tag_parse(&tag, &app->db->history[i].chip);
        menu_item(app, tag.id, EventHistoryBase + i);
    }
    if(!app->db->history_count) menu_item(app, "No saved scans", EventResultBack);
    menu_show(app);
}
static void show_profile_actions(PetApp* app) {
    if(app->profile < 0 || app->profile >= app->db->profile_count) { show_profiles(app); return; }
    PetProfile* p = &app->db->profiles[app->profile];
    pet_tag_parse(&app->tag, &p->chip);
    menu_begin(app, PageProfile, p->name[0] ? p->name : app->tag.id);
    menu_item(app, "Details / dates / notes", EventDetails);
    menu_item(app, "Edit pet name", EventName);
    menu_item(app, "Edit notes", EventNotes);
    menu_item(app, "AAHA lookup URL", EventLookup);
    menu_item(app, "Delete profile + its scans", EventDelete);
    menu_show(app);
}
static void show_profile(PetApp* app) {
    if(app->profile < 0 || app->profile >= app->db->profile_count) { show_profiles(app); return; }
    PetProfile* p = &app->db->profiles[app->profile];
    pet_tag_parse(&app->tag, &p->chip);
    app->page = PageProfile;
    widget_reset(app->widget);
    char chip_title[24];
    snprintf(chip_title, sizeof(chip_title), "%s chip ID", pet_protocol_name(app->tag.chip.protocol));
    widget_add_text_box_element(app->widget, 0, 0, 128, 12, AlignCenter, AlignTop,
        app->db->settings[PetSavedNames] && p->name[0] ? p->name : chip_title, true);
    if(!app->db->settings[PetFullId]) {
        widget_add_string_element(app->widget, 64, 32, AlignCenter, AlignBottom, FontSecondary, "Identifier hidden");
    } else if(app->tag.chip.protocol == PetProtocolFdxA) {
        /* FontBigNumbers has no hex letters. */
        widget_add_string_element(app->widget, 64, 36, AlignCenter, AlignBottom, FontPrimary, app->tag.id);
    } else {
        char first[9];
        snprintf(first, sizeof(first), "%.8s", app->tag.id);
        widget_add_string_element(app->widget, 64, 31, AlignCenter, AlignBottom, FontBigNumbers, first);
        widget_add_string_element(app->widget, 64, 51, AlignCenter, AlignBottom, FontBigNumbers, app->tag.id + 8);
    }
    widget_add_button_element(app->widget, GuiButtonTypeLeft, "Back", button_callback, app);
    widget_add_button_element(app->widget, GuiButtonTypeRight, "Actions", button_callback, app);
    view_dispatcher_switch_to_view(app->dispatcher, ViewWidget);
}
static void show_details(PetApp* app, PetPage back) {
    uint8_t protocol = app->tag.chip.protocol;
    furi_string_printf(app->content, "Protocol: %s\n", pet_protocol_name(protocol));
    if(app->db->settings[PetFullId]) furi_string_cat_printf(app->content, "ID: %s\n", app->tag.id);
    if(app->db->settings[PetDecodedFields] && protocol == PetProtocolFdxA) {
        furi_string_cat(app->content, "FECAVA ID: 35 data bits as hex. Per-byte odd parity checked at read, not shown.\n"
            "No country, manufacturer, flags or temperature.\n");
    } else if(app->db->settings[PetDecodedFields]) {
        furi_string_cat_printf(app->content, "%s: %u\nNational: %012" PRIu64 "\nAnimal: %s\nExtra-data flag: %s\n",
            pet_code_kind(app->tag.code), app->tag.code, app->tag.national,
            app->tag.animal ? "Yes" : "No", app->tag.extra ? "Yes" : "No");
        if(app->tag.code >= 1000) furi_string_cat(app->content, "Not a standard 15-digit ID\n");
        furi_string_cat_printf(app->content, "Extra bytes: %02X%02X%02X\n", app->tag.chip.raw[8], app->tag.chip.raw[9], app->tag.chip.raw[10]);
        if(app->recognized_temperature && app->tag.extra)
            furi_string_cat_printf(app->content, "Firmware temperature: %s\nNot a clinical measurement.\n", app->temperature);
    }
    furi_string_cat(app->content, "Raw decoded (not RF frame):\n");
    size_t raw_size = pet_protocol_size(protocol);
    for(unsigned i = 0; i < raw_size; ++i) furi_string_cat_printf(app->content, "%02X%s", app->tag.chip.raw[i], (i + 1) % 6 ? " " : "\n");
    int index = pet_profile_find(app->db, &app->tag.chip);
    if(index >= 0) {
        PetProfile* p = &app->db->profiles[index];
        char first[32], last[32]; format_date(p->first, first, sizeof(first)); format_date(p->last, last, sizeof(last));
        if(app->db->settings[PetSavedNames]) furi_string_cat_printf(app->content, "\nPet: %s", p->name);
        furi_string_cat_printf(app->content, "\nFirst: %s\nLast: %s\nNotes: %s\n", first, last, p->notes);
    }
    show_text(app, PageDetails, back);
}

static const char* setting_names[PET_SETTINGS_COUNT] = {
    "Continuous scan", "Auto resume", "Suppress duplicates", "Vibration", "Sound", "LED",
    "Auto save scans", "Show full ID", "Show decoded fields", "Show pet names",
};
static void setting_changed(VariableItem* item) {
    PetApp* app = variable_item_get_context(item);
    if(app->startup_item == item) {
        variable_item_set_current_value_text(item, variable_item_get_current_value_index(item) ? "On" : "Off");
        send_event(app, EventStartup);
        return;
    }
    for(unsigned i = 0; i < PET_SETTINGS_COUNT; ++i) {
        if(app->setting_items[i] == item) {
            bool value = variable_item_get_current_value_index(item);
            variable_item_set_current_value_text(item, value ? "On" : "Off");
            send_event(app, EventSettingBase + i);
            return;
        }
    }
    for(unsigned i = 0; i < ScannerSettingCount; ++i) {
        if(app->scanner_items[i] == item) {
            send_event(app, EventScannerSettingBase + i);
            return;
        }
    }
}
static void settings_enter(void* context, uint32_t index) {
    PetApp* app = context;
    if(app->page == PageAdvanced) {
        if(index < ScannerSettingCount) {
            VariableItem* item = variable_item_list_get(app->settings, index);
            uint8_t count = index == ScannerMode ? 5 : index == ScannerDwell ? 3 : 2;
            variable_item_set_current_value_index(item, (variable_item_get_current_value_index(item) + 1) % count);
            setting_changed(item);
        } else {
            static const uint32_t events[] = {EventManualScan, EventDiagnostics, EventDiagnosticExport, EventResetLearning, EventPinCapture};
            if(index - ScannerSettingCount < COUNT_OF(events)) send_event(app, events[index - ScannerSettingCount]);
        }
    } else if(index <= PET_SETTINGS_COUNT) {
        VariableItem* item = variable_item_list_get(app->settings, index);
        variable_item_set_current_value_index(item, !variable_item_get_current_value_index(item));
        setting_changed(item);
    } else {
        static const uint32_t events[] = {EventAdvanced, EventExport, EventClear};
        if(index - PET_SETTINGS_COUNT - 1 < COUNT_OF(events)) send_event(app, events[index - PET_SETTINGS_COUNT - 1]);
    }
}
static void show_settings(PetApp* app) {
    app->page = PageSettings;
    variable_item_list_reset(app->settings);
    memset(app->scanner_items, 0, sizeof(app->scanner_items));
    for(unsigned i = 0; i < PET_SETTINGS_COUNT; ++i) {
        VariableItem* item = variable_item_list_add(app->settings, setting_names[i], 2, setting_changed, app);
        variable_item_set_current_value_index(item, app->db->settings[i]);
        variable_item_set_current_value_text(item, app->db->settings[i] ? "On" : "Off");
    }
    VariableItem* startup = variable_item_list_add(app->settings, "Scan on launch", 2, setting_changed, app);
    variable_item_set_current_value_index(startup, app->scanner_settings.scan_on_launch);
    variable_item_set_current_value_text(startup, app->scanner_settings.scan_on_launch ? "On" : "Off");
    variable_item_list_add(app->settings, "Advanced / diagnostics", 1, NULL, app);
    variable_item_list_add(app->settings, "Export history", 1, NULL, app);
    variable_item_list_add(app->settings, "Clear scan history", 1, NULL, app);
    for(unsigned i = 0; i < PET_SETTINGS_COUNT; ++i)
        app->setting_items[i] = variable_item_list_get(app->settings, i);
    app->startup_item = variable_item_list_get(app->settings, PET_SETTINGS_COUNT);
    variable_item_list_set_selected_item(app->settings, 0);
    variable_item_list_set_enter_callback(app->settings, settings_enter, app);
    view_dispatcher_switch_to_view(app->dispatcher, ViewSettings);
}
static void show_advanced(PetApp* app) {
    app->page = PageAdvanced;
    variable_item_list_reset(app->settings);
    memset(app->setting_items, 0, sizeof(app->setting_items));
    app->startup_item = NULL;
    static const char* mode_names[] = {"Auto Detect", PET_FIRMWARE_STRATEGY_NAME, "Native 125k", "Native 134.2k", "Native alternating"};
    static const uint8_t mode_indices[] = {1, 3, 2, 4, 0};
    uint8_t indices[] = {mode_indices[app->scanner_settings.mode],
        app->scanner_settings.dwell_seconds / 5 - 1, app->scanner_settings.diagnostics};
    static const char* dwells[] = {"5 seconds", "10 seconds", "15 seconds"};
    const char* values[] = {mode_names[indices[ScannerMode]], dwells[indices[ScannerDwell]],
        app->scanner_settings.diagnostics ? "On" : "Off"};
    static const char* names[] = {"Scan strategy", "Minimum dwell", "Diagnostics"};
    static const uint8_t counts[] = {5, 3, 2};
    for(unsigned i = 0; i < ScannerSettingCount; ++i) {
        VariableItem* item = variable_item_list_add(app->settings, names[i], counts[i], setting_changed, app);
        variable_item_set_current_value_index(item, indices[i]);
        variable_item_set_current_value_text(item, values[i]);
    }
    variable_item_list_add(app->settings, "Run selected strategy", 1, NULL, app);
    variable_item_list_add(app->settings, "View scan diagnostics", 1, NULL, app);
    variable_item_list_add(app->settings, "Export scan diagnostics", 1, NULL, app);
    variable_item_list_add(app->settings, "Reset learned preferences", 1, NULL, app);
    variable_item_list_add(app->settings, "Pin capture (raw ADC)", 1, NULL, app);
    /* The SDK growable array can relocate on every append. */
    for(unsigned i = 0; i < ScannerSettingCount; ++i)
        app->scanner_items[i] = variable_item_list_get(app->settings, i);
    variable_item_list_set_selected_item(app->settings, 0);
    variable_item_list_set_enter_callback(app->settings, settings_enter, app);
    view_dispatcher_switch_to_view(app->dispatcher, ViewSettings);
}
static void show_confirm(PetApp* app, bool profile) {
    app->page = profile ? PageConfirmDelete : PageConfirmClear;
    widget_reset(app->widget);
    widget_add_string_multiline_element(app->widget, 64, 8, AlignCenter, AlignTop, FontSecondary,
        profile ? "Delete this pet profile\nand all its scan history?\nCannot be undone." : "Clear all scan history?\nPet profiles are retained.\nCannot be undone.");
    widget_add_button_element(app->widget, GuiButtonTypeLeft, "Cancel", button_callback, app);
    widget_add_button_element(app->widget, GuiButtonTypeRight, "Delete", button_callback, app);
    view_dispatcher_switch_to_view(app->dispatcher, ViewWidget);
}
static bool export_write(const char* data, size_t size, void* context) {
    return storage_file_write(context, data, size) == size;
}
static void export_database(PetApp* app, bool json) {
    const char* target = json ? PET_DIR "/export.json" : PET_DIR "/export.csv";
    const char* temp = PET_DIR "/export.tmp";
    storage_common_mkdir(app->storage, PET_DIR);
    File* file = storage_file_alloc(app->storage);
    bool ok = storage_file_open(file, temp, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    if(ok) ok = pet_export(app->db, json, export_write, file) && storage_file_sync(file);
    if(storage_file_is_open(file) && !storage_file_close(file)) ok = false;
    storage_file_free(file);
    StoragePaths paths = { app, { target, PET_DIR "/export.bak", temp } };
    if(ok) ok = pet_store_replace(&storage_ops, &paths);
    furi_string_printf(app->content, "%s\n%s\n\nIDs and raw bytes are strings. Dates are RTC epoch seconds; 0 means unknown. Export contains private pet names and notes. Keep it local.", ok ? "Export saved:" : "Export failed:", target);
    show_text(app, PageMessage, PageExport);
}

static void render_diagnostics(PetApp* app) {
    const PetScannerStatus* s = &app->scanner_status;
    const Version* version = version_get();
    static const char* modes[] = {PET_FIRMWARE_DIAGNOSTIC_NAME, "Native 134200", "Native 125000",
        "Native alternating", "Auto Detect"};
    static const char* states[] = {"Idle", "Starting", "Reading", "Switching", "Detected", "Timed out", "Stopped", "Error"};
    furi_string_printf(app->content,
        "Running firmware: %s %s\nCommit: %s\nBuild SDK: " PET_BUILD_SDK "\n"
        "Runtime API: not queried\nMeasured carrier / RSSI: unavailable\n"
        "Native RF verification: pending\nLearned successes: %u / 16\nPreferred: %s\nLearning SD: %s\n",
        version_get_firmware_origin(version), version_get_version(version), version_get_githash(version),
        app->learning.count, modes[pet_learning_preferred(&app->learning)],
        app->learning_locked ? "corrupt file preserved; RAM only" : "check save status");
    if(!app->scan_attempted) {
        furi_string_cat(app->content, "\nNo scan attempted this session.\n");
        return;
    }
    furi_string_cat_printf(app->content,
        "\nStrategy: %s\nActive backend/carrier: %s\nState: %s\n"
        "Scan duration: %" PRIu32 " ms\nValidated detections: %" PRIu32 "\n"
        "Frequency switches: %" PRIu32 "\nInit/acquisition error: %s\n"
        "Cancellation requested: %s\nCleanup complete: %s\n"
        "Chip bit-timing: %u%%\nLast burst score: %.1f (0%% at %.1f, 100%% at %.1f)\n"
        "Not RSSI or distance. Score counts receive-pin crossings at FDX-B half-bit or bit spacing.\n",
        modes[s->mode], modes[s->active_mode], states[s->state], s->scan_duration_ms,
        s->validated_detections, s->frequency_switches, s->error[0] ? s->error : "none reported",
        app->scan_cancelled ? "yes" : "no", s->cleanup_complete ? "yes" : "no",
        (unsigned)(app->relative.smoothed + 0.5f), (double)app->relative.last_score,
        (double)PET_SIGNAL_FLOOR, (double)PET_SIGNAL_FULL);
    if(s->validated_detections)
        furi_string_cat_printf(app->content, "Time to first detection: %" PRIu32 " ms\n", s->time_to_first_ms);
    if(!app->scan_diagnostics) {
        furi_string_cat(app->content, "Detailed diagnostics disabled. Enable in Advanced before scanning.\n");
        return;
    }
    if(s->active_mode == PetScannerFirmware)
        furi_string_cat_printf(app->content, "Requested carrier: firmware-controlled %" PRIu32 " Hz\nCalculated carrier: unavailable\n", (uint32_t)PET_FIRMWARE_CARRIER_HZ);
    else
        furi_string_cat_printf(app->content,
            "Requested carrier: %" PRIu32 " Hz\nCalculated carrier: %.3f Hz\nTimer clock: %" PRIu32 " Hz\n"
            "PSC: %" PRIu32 "\nARR: %" PRIu32 "\nCCR: %" PRIu32 "\n",
            s->requested_hz, s->calculated_hz, s->timer_clock_hz, s->prescaler, s->autoreload, s->compare);
    for(unsigned i = 0; i < 3; ++i) {
        const PetScannerConfigurationStats* c = &s->configurations[i];
        furi_string_cat_printf(app->content, "\n%s\nSessions: %" PRIu32 "\nDuration: %" PRIu32 " ms\n",
            modes[i], c->attempts, c->duration_ms);
        if(i == PetScannerFirmware)
            furi_string_cat_printf(app->content,
                "First accepted-frame callbacks: %" PRIu32 "\nPulse/per-frame/repeat counts: unavailable\n",
                c->decoder_events);
        else
            furi_string_cat_printf(app->content,
                "Capture events (may be noise): %" PRIu32 "\nAccepted frames: %" PRIu32 "\n"
                "Matching repeats: %" PRIu32 "\n",
                c->acquisition_events, c->decoder_events, c->decoded_matches);
    }
    furi_string_cat_printf(app->content,
        "\nNative overruns: %" PRIu32 "\nMinimum dwell: %u seconds\n"
        "Partial sync / CRC failures: unavailable\nNo ISR logging. No proximity or confidence estimate.\n",
        s->overruns, app->scanner_settings.dwell_seconds);
}

static bool load_saved_diagnostics(PetApp* app) {
    static const char* paths[] = {
        PET_DIR "/diagnostics-last-read.txt", PET_DIR "/diagnostics.txt",
    };
    File* file = storage_file_alloc(app->storage);
    bool ok = false;
    for(unsigned i = 0; i < COUNT_OF(paths); ++i) {
        if(!storage_file_open(file, paths[i], FSAM_READ, FSOM_OPEN_EXISTING)) continue;
        uint64_t size = storage_file_size(file);
        if(size && size <= 8192) {
            furi_string_printf(app->content, "Saved %s (previous session)\n\n",
                i == 0 ? "validated read" : "scan");
            uint64_t total = 0;
            char buffer[129];
            while(total < size) {
                uint16_t count = storage_file_read(file, buffer, size - total > 128 ? 128 : size - total);
                if(!count) break;
                buffer[count] = 0;
                furi_string_cat(app->content, buffer);
                total += count;
            }
            ok = total == size;
        }
        storage_file_close(file);
        if(ok) break;
    }
    storage_file_free(file);
    return ok;
}

static void show_diagnostics(PetApp* app) {
    if(app->scan_attempted || !load_saved_diagnostics(app)) render_diagnostics(app);
    show_text(app, PageDiagnostics, PageAdvanced);
}

static bool save_diagnostic_file(PetApp* app, bool last_read) {
    storage_common_mkdir(app->storage, PET_DIR);
    File* file = storage_file_alloc(app->storage);
    const char* target = last_read ? PET_DIR "/diagnostics-last-read.txt" : PET_DIR "/diagnostics.txt";
    const char* backup = last_read ? PET_DIR "/diagnostics-last-read.bak" : PET_DIR "/diagnostics.bak";
    const char* temp = PET_DIR "/diagnostics.tmp";
    bool ok = storage_file_open(file, temp, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    if(ok) ok = export_write(furi_string_get_cstr(app->content), furi_string_size(app->content), file) &&
                storage_file_sync(file);
    if(storage_file_is_open(file) && !storage_file_close(file)) ok = false;
    storage_file_free(file);
    StoragePaths paths = { app, { target, backup, temp } };
    return ok && pet_store_replace(&storage_ops, &paths);
}

static bool save_scan_diagnostics(PetApp* app) {
    if(!app->scan_attempted) return false;
    if(app->scanner_status.validated_detections && !app->read_diagnostics_saved)
        app->read_diagnostics_saved = save_diagnostic_file(app, true);
    if(!app->diagnostics_saved) app->diagnostics_saved = save_diagnostic_file(app, false);
    return app->diagnostics_saved &&
           (!app->scanner_status.validated_detections || app->read_diagnostics_saved);
}

static void persist_diagnostics(PetApp* app) {
    if(!app->scan_attempted || !app->scan_diagnostics || !app->scanner_status.cleanup_complete ||
       (app->scanner_status.state != PetScannerDetected && app->scanner_status.state != PetScannerStopped &&
        app->scanner_status.state != PetScannerTimedOut && app->scanner_status.state != PetScannerError) ||
       (app->diagnostics_saved &&
        (!app->scanner_status.validated_detections || app->read_diagnostics_saved))) return;
    /* Keep any currently displayed text alive; persistence never changes the view. */
    FuriString* displayed = app->content;
    app->content = furi_string_alloc();
    render_diagnostics(app);
    if(!save_scan_diagnostics(app)) FURI_LOG_W("PetChipReader", "Scan diagnostics could not be saved");
    furi_string_free(app->content);
    app->content = displayed;
}

static void export_diagnostics(PetApp* app) {
    if(!app->scan_attempted) {
        show_message(app, "No scan in this session.\nSaved diagnostics retained.\nUse View scan diagnostics.", PageAdvanced);
        return;
    }
    render_diagnostics(app);
    bool ok = save_scan_diagnostics(app);
    show_message(app, ok ? "Diagnostics saved to\napps_data/pet_chip_reader/diagnostics.txt" :
        "Diagnostics export failed. Check SD.", PageAdvanced);
}

typedef struct {
    const char* slug;
    const char* label;
    bool carrier;
    bool search; /* Reader only, no time limit; ends shortly after the first validated read. */
} PinCondition;
static const PinCondition pin_conditions[] = {
    {"carrier_off", "1. Carrier off, no chip", false, false},
    {"no_chip", "2. Carrier on, no chip", true, false},
    {"hand", "3. Hand on back, no chip", true, false},
    {"search", "4. Search animal until read", false, true},
    {"chip_0cm", "5. Chip touching", true, false},
    {"chip_1cm", "6. Chip 1 cm", true, false},
    {"chip_2cm", "7. Chip 2 cm", true, false},
    {"chip_3cm", "8. Chip 3 cm", true, false},
    {"chip_5cm", "9. Chip 5 cm", true, false},
};
/* After the first read, a search keeps recording this long at the found spot. */
#define PIN_SEARCH_TAIL_MS 3000u
/* Carrier only first: it shows the pin without the comparator or worker. */
static const PetPinSource pin_carrier_sources[] = {PetPinSourceCarrier, PetPinSourceReader};
static const char* const pin_source_labels[] = {"Carrier off", "Carrier only", "Scan Pet reader"};

static unsigned pin_source_count(const PinCapture* pin) {
    return pin_conditions[pin->condition].carrier ? COUNT_OF(pin_carrier_sources) : 1u;
}
static PetPinSource pin_source(const PinCapture* pin) {
    const PinCondition* condition = &pin_conditions[pin->condition];
    if(condition->search) return PetPinSourceReader;
    return condition->carrier ? pin_carrier_sources[pin->segment] : PetPinSourceOff;
}

static void show_pin_menu(PetApp* app) {
    menu_begin(app, PagePinMenu, "Pin capture (raw ADC)");
    for(unsigned i = 0; i < COUNT_OF(pin_conditions); ++i)
        menu_item(app, pin_conditions[i].label, EventPinConditionBase + i);
    menu_item(app, "How to capture", EventPinHelp);
    menu_item(app, "New file (keeps one .bak)", EventPinNewFile);
    menu_show(app);
}

static void pin_render_progress(PetApp* app, uint32_t now) {
    PinCapture* pin = &app->pin;
    PetPinSource source = pin_source(pin);
    uint32_t elapsed = pin->source_running ? (uint32_t)(now - pin->segment_ms) / 1000u : 0;
    if(pin_conditions[pin->condition].search) {
        furi_string_printf(app->content, "%s\n%lus searching, %lu bursts\nFrame bursts: %lu\nValidated reads: %lu\n%s",
            pin_conditions[pin->condition].label, (unsigned long)elapsed, (unsigned long)pin->bursts,
            (unsigned long)pin->frame_bursts, (unsigned long)pin->decodes,
            pin->decodes ? "Found. Hold still 3 s.\n" : "Move slowly. Orange = frames.\nA read ends the row. Back cancels.\n");
        text_box_set_text(app->text, furi_string_get_cstr(app->content));
        return;
    }
    furi_string_printf(app->content, "%s\nSource %u/%u: %s\n%lus of %lus, %lu bursts\n",
        pin_conditions[pin->condition].label, pin->segment + 1u, pin_source_count(pin),
        pin_source_labels[source], (unsigned long)elapsed, (unsigned long)(PIN_SEGMENT_MS / 1000u),
        (unsigned long)pin->bursts);
    if(source == PetPinSourceReader)
        furi_string_cat_printf(app->content, "Validated reads: %lu\n", (unsigned long)pin->decodes);
    furi_string_cat(app->content, "Hold still. Back cancels.\n");
    text_box_set_text(app->text, furi_string_get_cstr(app->content));
}

static void pin_capture_finish(PetApp* app, const char* error) {
    PinCapture* pin = &app->pin;
    pet_scanner_stop(app->worker);
    signal_meter_stop(app);
    backlight_hold(app, false);
    stop_scan_led(app);
    app->frame_feedback_active = false;
    if(!storage_file_close(pin->file) && !error) error = "SD close failed";
    storage_file_free(pin->file);
    free(pin->samples);
    free(pin->offsets);
    pin->file = NULL;
    pin->samples = NULL;
    pin->offsets = NULL;
    pin->active = false;
    if(error)
        furi_string_printf(app->content, "Pin capture stopped: %s\nRows already written stay in\napps_data/pet_chip_reader/pin_capture.csv\n\n", error);
    else
        furi_string_printf(app->content, "Saved: %s\nAppended to apps_data/\npet_chip_reader/pin_capture.csv\n\n", pin_conditions[pin->condition].label);
    furi_string_cat(app->content, pin->summary);
    furi_string_cat(app->content, "\nMedians of steady bursts, 1 s after each source starts. Counts are 12-bit over 2.048 V. "
        "Compare rows with scripts/analyze_pin_capture.py on a computer. Not RSSI or distance.");
    furi_string_free(pin->summary);
    pin->summary = NULL;
    show_text(app, PageMessage, PagePinMenu);
}

static void pin_start_failed(PetApp* app) {
    PetScannerStatus status;
    pet_scanner_get_status(app->worker, &status);
    char error[sizeof(status.error)];
    snprintf(error, sizeof(error), "%s", status.error[0] ? status.error : "source did not start");
    pin_capture_finish(app, error);
}

static bool pin_source_start(PetApp* app, PetPinSource source) {
    if(source == PetPinSourceCarrier) return pet_scanner_carrier_start(app->worker, PET_FIRMWARE_CARRIER_HZ);
    if(source == PetPinSourceReader) {
        PetScannerConfig config = {.mode = PetScannerFirmware, .timeout_ms = 0};
        return pet_scanner_start(app->worker, &config);
    }
    return true;
}

static void pin_segment_summary(PinCapture* pin) {
    PetPinSource source = pin_source(pin);
    if(pin_conditions[pin->condition].search) {
        uint32_t found = pin->decodes ? pin->found_ms - pin->segment_ms : 0;
        furi_string_cat_printf(pin->summary, "Search: %lu bursts, %lu with decoder frames\n time to first read %lu.%lus\n",
            (unsigned long)pin->bursts, (unsigned long)pin->frame_bursts,
            (unsigned long)(found / 1000u), (unsigned long)(found % 1000u / 100u));
        return;
    }
    furi_string_cat_printf(pin->summary, "%s: %u steady bursts\n", pin_source_labels[source], pin->steady);
    if(pin->steady) {
        uint32_t samples = (uint32_t)pin->steady * PET_PIN_SAMPLES;
        furi_string_cat_printf(pin->summary, " p2 %u  p98 %u\n min %u  max %u\n low-rail bursts %lu, samples %lu%%\n",
            pet_pin_median(pin->p2, pin->steady), pet_pin_median(pin->p98, pin->steady),
            pet_pin_median(pin->min, pin->steady), pet_pin_median(pin->max, pin->steady),
            (unsigned long)pin->low_bursts, (unsigned long)(pin->low_rail * 100u / samples));
    }
    if(source == PetPinSourceReader)
        furi_string_cat_printf(pin->summary, " validated reads %lu, restarts %lu\n",
            (unsigned long)pin->decodes, (unsigned long)pin->restarts);
}

static void pin_capture_tick(PetApp* app, uint32_t now) {
    PinCapture* pin = &app->pin;
    PetPinSource source = pin_source(pin);
    if(!pin->source_running) {
        if(!pin_source_start(app, source)) { pin_start_failed(app); return; }
        pin->source_running = true;
        pin->segment_ms = now;
        pin->source_ms = now;
        pin->bursts = pin->decodes = pin->restarts = 0;
        pin->low_rail = pin->low_bursts = 0;
        pin->found_ms = pin->frame_bursts = 0;
        pin->steady = 0;
    }
    bool search = pin_conditions[pin->condition].search;
    bool ready = true;
    bool frame = false;
    if(source == PetPinSourceReader) {
        ProtocolId protocol;
        if(pet_scanner_take_result(app->worker, &protocol) && !pin->decodes++ && search) {
            pin->found_ms = now;
            notify_result(app);
        }
        PetScannerStatus status;
        pet_scanner_get_status(app->worker, &status);
        if(status.state == PetScannerError) { pin_capture_finish(app, status.error); return; }
        if(search) {
            /* Same orange/chirp frame feedback as Scan Pet, so the search is a typical one. */
            app->scanner_status = status;
            update_scan_led(app);
        }
        if(status.cleanup_complete) {
            /* A validated read ends the reader session. Restart it so the carrier keeps running. */
            pet_scanner_stop(app->worker);
            if(!pin_source_start(app, source)) { pin_start_failed(app); return; }
            pin->restarts++;
            pin->source_ms = now;
            ready = false;
        } else {
            ready = status.state == PetScannerReading;
            frame = status.frame_sensed;
        }
    }
    if(ready) {
        read_pin_burst(app, pin->samples, pin->offsets);
        PetPinBurst burst = {
            .run_epoch = pin->run_epoch, .run_seq = pin->run_seq,
            .condition = pin_conditions[pin->condition].slug, .source = source,
            .carrier_hz = source == PetPinSourceOff ? 0 : PET_FIRMWARE_CARRIER_HZ,
            .burst = pin->bursts, .source_ms = now - pin->source_ms, .decodes = pin->decodes,
            .frame_sensed = frame, .cpu_hz = SystemCoreClock,
        };
        if(!pet_pin_write_burst(&burst, pin->samples, pin->offsets, PET_PIN_SAMPLES, export_write, pin->file)) {
            pin_capture_finish(app, "SD write failed");
            return;
        }
        pin->bursts++;
        pin->frame_bursts += frame;
        if((uint32_t)(now - pin->source_ms) >= PIN_SETTLE_MS && pin->steady < PIN_STEADY_MAX) {
            PetPinStats stats;
            pet_pin_stats(pin->samples, PET_PIN_SAMPLES, &stats);
            pin->p2[pin->steady] = stats.p2;
            pin->p98[pin->steady] = stats.p98;
            pin->min[pin->steady] = stats.min;
            pin->max[pin->steady] = stats.max;
            pin->low_rail += stats.low_rail;
            pin->low_bursts += stats.min <= PET_PIN_LOW_RAIL;
            pin->steady++;
        }
    }
    bool done = search ? pin->decodes && (uint32_t)(now - pin->found_ms) >= PIN_SEARCH_TAIL_MS :
                         (uint32_t)(now - pin->segment_ms) >= PIN_SEGMENT_MS;
    if(done) {
        pin_segment_summary(pin);
        pet_scanner_stop(app->worker);
        pin->source_running = false;
        if(++pin->segment >= pin_source_count(pin)) { pin_capture_finish(app, NULL); return; }
    }
    pin_render_progress(app, now);
}

static void pin_capture_begin(PetApp* app, unsigned condition) {
    stop_worker(app);
    pet_scan_cancel(&app->scan);
    if(!app->worker) {
        show_message(app, "Firmware FDX-B decoder unavailable or incompatible. Install the app built for this firmware/SDK.", PagePinMenu);
        return;
    }
    PinCapture* pin = &app->pin;
    storage_common_mkdir(app->storage, PET_DIR);
    pin->file = storage_file_alloc(app->storage);
    bool ok = storage_file_open(pin->file, PET_PIN_FILE, FSAM_WRITE, FSOM_OPEN_APPEND);
    if(ok && !storage_file_size(pin->file)) ok = pet_pin_write_header(export_write, pin->file);
    if(!ok) {
        if(storage_file_is_open(pin->file)) storage_file_close(pin->file);
        storage_file_free(pin->file);
        pin->file = NULL;
        show_message(app, "Cannot write apps_data/pet_chip_reader/pin_capture.csv. Check SD.", PagePinMenu);
        return;
    }
    /* Capture reuses the scanner object. Keep its sessions out of scan diagnostics. */
    app->scan_attempted = false;
    pin->samples = malloc(PET_PIN_SAMPLES * sizeof(uint16_t));
    pin->offsets = malloc(PET_PIN_SAMPLES * sizeof(uint32_t));
    pin->summary = furi_string_alloc();
    pin->condition = condition;
    pin->segment = 0;
    pin->source_running = false;
    pin->bursts = pin->decodes = 0;
    pin->run_epoch = timestamp();
    pin->run_seq = ++app->pin_runs;
    if(!app->adc) app->adc = furi_hal_adc_acquire();
    /* Must match the PET_PIN_ADC_* CSV columns. */
    furi_hal_adc_configure_ex(app->adc, FuriHalAdcScale2048, FuriHalAdcClockSync64,
        FuriHalAdcOversampleNone, FuriHalAdcSamplingtime24_5);
    pin->active = true;
    backlight_hold(app, true);
    pin_render_progress(app, now_ms());
    show_text(app, PagePinCapture, PagePinMenu);
}

static void pin_new_file(PetApp* app) {
    if(!exists(app, PET_PIN_FILE)) {
        show_message(app, "No capture file yet.", PagePinMenu);
        return;
    }
    storage_common_remove(app->storage, PET_PIN_BACKUP);
    bool ok = storage_common_rename(app->storage, PET_PIN_FILE, PET_PIN_BACKUP) == FSE_OK;
    show_message(app, ok ? "New capture file started.\nThe previous file is now\npin_capture.bak; any older\n.bak was replaced." :
        "Could not rename pin_capture.csv. Check SD.", PagePinMenu);
}

static void go_back(PetApp* app, PetPage page) {
    if(page == PageProfile) show_profile(app);
    else if(page == PageProfiles) show_profiles(app);
    else if(page == PageHistory) show_history(app);
    else if(page == PageSettings) show_settings(app);
    else if(page == PageAdvanced) show_advanced(app);
    else if(page == PagePinMenu) show_pin_menu(app);
    else if(page == PageActions) show_actions(app);
    else if(page == PageExport) {
        menu_begin(app, PageExport, "Export (replaces old export)");
        menu_item(app, "Export CSV", EventCsv); menu_item(app, "Export JSON", EventJson); menu_show(app);
    } else show_home(app);
}
static bool back_callback(void* context) {
    PetApp* app = context;
    if(app->pin.active) {
        pin_capture_finish(app, "cancelled with Back");
        return true;
    }
    stop_worker(app);
    pet_scan_cancel(&app->scan);
    switch(app->page) {
    case PageHome: view_dispatcher_stop(app->dispatcher); break;
    case PageActions: show_result(app); break;
    case PageProfile: show_profiles(app); break;
    case PageInput: case PageConfirmDelete: show_profile(app); break;
    case PageConfirmClear: case PageExport: show_settings(app); break;
    case PageAdvanced: case PageConfirmLearning: show_settings(app); break;
    case PagePinMenu: show_advanced(app); break;
    case PageDetails: case PageLookup: case PageMessage: case PageDiagnostics: go_back(app, app->return_page); break;
    default: show_home(app); break;
    }
    return true;
}
static bool custom_callback(void* context, uint32_t event) {
    PetApp* app = context;
    if(event == EventStartup) {
        app->scanner_settings.scan_on_launch = variable_item_get_current_value_index(app->startup_item);
        if(!save_scanner_settings(app)) show_message(app, app->status, PageSettings);
        else {
            show_settings(app);
            variable_item_list_set_selected_item(app->settings, PET_SETTINGS_COUNT);
        }
        return true;
    }
    if(event >= EventScannerSettingBase && event < EventScannerSettingBase + ScannerSettingCount) {
        unsigned i = event - EventScannerSettingBase;
        uint8_t value = variable_item_get_current_value_index(app->scanner_items[i]);
        if(i == ScannerMode) {
            static const PetScannerMode modes[] = {PetScannerAutoDetect, PetScannerFirmware,
                PetScannerNativeStandard, PetScannerNativeFDXB, PetScannerAutomatic};
            app->scanner_settings.mode = modes[value];
        } else if(i == ScannerDwell) app->scanner_settings.dwell_seconds = (value + 1) * 5;
        else app->scanner_settings.diagnostics = value != 0;
        if(!save_scanner_settings(app)) show_message(app, app->status, PageAdvanced);
        else {
            uint8_t selected = variable_item_list_get_selected_item_index(app->settings);
            show_advanced(app);
            variable_item_list_set_selected_item(app->settings, selected);
        }
        return true;
    }
    if(event >= EventSettingBase && event < EventSettingBase + PET_SETTINGS_COUNT) {
        unsigned i = event - EventSettingBase;
        app->db->settings[i] = variable_item_get_current_value_index(app->setting_items[i]);
        app->dirty = true;
        if(!save_database(app, app->db)) show_message(app, app->status, PageSettings);
        return true;
    }
    if(event >= EventProfileBase && event < EventProfileBase + PET_PROFILE_MAX) {
        app->profile = event - EventProfileBase; app->recognized_temperature = false; show_profile(app); return true;
    }
    if(event >= EventHistoryBase && event < EventHistoryBase + PET_HISTORY_MAX) {
        unsigned index = event - EventHistoryBase;
        if(index < app->db->history_count) {
            PetHistory* h = &app->db->history[index];
            pet_tag_parse(&app->tag, &h->chip);
            app->recognized_temperature = false;
            char date[32]; format_date(h->timestamp, date, sizeof(date));
            show_details(app, PageHistory);
            furi_string_cat_printf(app->content, "\nThis scan: %s\n", date);
            text_box_set_text(app->text, furi_string_get_cstr(app->content));
        }
        return true;
    }
    if(event >= EventPinConditionBase && event < EventPinConditionBase + COUNT_OF(pin_conditions)) {
        pin_capture_begin(app, event - EventPinConditionBase);
        return true;
    }
    switch(event) {
    case EventProfileActions: show_profile_actions(app); break;
    case EventScan: start_scan(app, true); break;
    case EventProfiles: show_profiles(app); break;
    case EventHistory: show_history(app); break;
    case EventSettings: show_settings(app); break;
    case EventAdvanced: show_advanced(app); break;
    case EventManualScan: start_scan_mode(app, true, app->scanner_settings.mode); break;
    case EventResetLearning:
        app->page = PageConfirmLearning;
        widget_reset(app->widget);
        widget_add_string_multiline_element(app->widget, 64, 7, AlignCenter, AlignTop, FontSecondary,
            "Reset learned scan order?\nProfiles and history stay.\nCorrupt preferences will\nbe replaced if saved.");
        widget_add_button_element(app->widget, GuiButtonTypeLeft, "Cancel", button_callback, app);
        widget_add_button_element(app->widget, GuiButtonTypeRight, "Reset", button_callback, app);
        view_dispatcher_switch_to_view(app->dispatcher, ViewWidget);
        break;
    case EventResultBack: back_callback(app); break;
    case EventActions: show_actions(app); break;
    case EventDetails: show_details(app, app->page); break;
    case EventLookup:
        furi_string_printf(app->content, "AAHA microchip search\n\n%s\n\nOpen this exact URL on a phone or computer. Enter the chip ID manually. No network or registry lookup is performed on Flipper.\n\nID: %s\nResults do not establish ownership.", AAHA_URL, app->tag.id);
        show_text(app, PageLookup, app->page); break;
    case EventDiagnostics: show_diagnostics(app); break;
    case EventDiagnosticExport: export_diagnostics(app); break;
    case EventPinCapture: show_pin_menu(app); break;
    case EventPinNewFile: pin_new_file(app); break;
    case EventPinHelp:
        furi_string_set(app->content,
            "Records raw ADC bursts from the RFID receive pin (PC5) to apps_data/pet_chip_reader/pin_capture.csv. "
            "Each carrier row records 4 s with the carrier only, then 4 s with the Scan Pet reader. "
            "Row 1 records 4 s with everything off. Row 4 runs the Scan Pet reader with no time limit and ends 3 s after the first validated read.\n\n"
            "Set up first, choose the row, then hold still until it finishes:\n"
            "1-2. Flipper on a desk, no chip or metal within 30 cm.\n"
            "3. Palm flat on the back, no chip.\n"
            "4. Search the animal as with Scan Pet. When it reads, hold still at that spot.\n"
            "5-9. Chip centred under the back at that distance. Use a ruler or spacers.\n\n"
            "Run 1-3, then 4, then 5-9. Repeat a row to add bursts. Copy the CSV to a computer and run:\n"
            "python3 scripts/analyze_pin_capture.py pin_capture.csv\n\n"
            "Diagnostic data only. Not RSSI or distance.");
        show_text(app, PageMessage, PagePinMenu);
        break;
    case EventSave: {
        app->profile = pet_profile_find(app->db, &app->tag.chip);
        if(!app->detection_recorded) {
            if(!pet_record(app->db, &app->tag.chip, timestamp())) { show_message(app, "Profile capacity reached (48). Delete a profile first.", PageActions); break; }
            app->detection_recorded = true;
            app->profile = pet_profile_find(app->db, &app->tag.chip);
            app->dirty = true;
        }
        app->detection_saved = save_database(app, app->db);
        if(!app->detection_saved) show_message(app, app->status, PageProfile);
        else show_profile(app);
        break;
    }
    case EventName: case EventNotes: {
        app->editing_notes = event == EventNotes;
        PetProfile* p = &app->db->profiles[app->profile];
        snprintf(app->edit, sizeof(app->edit), "%s", app->editing_notes ? p->notes : p->name);
        text_input_reset(app->input);
        text_input_set_header_text(app->input, app->editing_notes ? "Pet notes (96 chars)" : "Pet name (32 chars)");
        text_input_set_minimum_length(app->input, 0);
        text_input_set_result_callback(app->input, input_done, app, app->edit,
            app->editing_notes ? PET_NOTES_SIZE : PET_NAME_SIZE, false);
        app->page = PageInput; view_dispatcher_switch_to_view(app->dispatcher, ViewInput); break;
    }
    case EventEditDone: {
        PetProfile* p = &app->db->profiles[app->profile];
        if(app->editing_notes) snprintf(p->notes, sizeof(p->notes), "%s", app->edit);
        else snprintf(p->name, sizeof(p->name), "%.*s", PET_NAME_SIZE - 1, app->edit);
        app->dirty = true;
        if(!save_database(app, app->db)) show_message(app, app->status, PageProfile); else show_profile(app);
        break;
    }
    case EventDelete: show_confirm(app, true); break;
    case EventClear: show_confirm(app, false); break;
    case EventConfirm: {
        if(app->page == PageConfirmLearning) {
            pet_learning_init(&app->learning);
            app->learning_locked = false;
            bool ok = save_learning(app);
            show_message(app, ok ? "Learned order reset.\nProfiles and history unchanged." :
                "Order reset in RAM only.\nSD save failed; old preferences may return on restart.", PageAdvanced);
            break;
        }
        bool deleting_profile = app->page == PageConfirmDelete;
        PetDatabase* candidate = malloc(sizeof(PetDatabase));
        memcpy(candidate, app->db, sizeof(PetDatabase));
        if(deleting_profile) pet_profile_delete(candidate, app->profile); else pet_history_clear(candidate);
        bool ok = save_database(app, candidate);
        if(ok) memcpy(app->db, candidate, sizeof(PetDatabase));
        free(candidate);
        if(!ok) show_message(app, "Deletion not saved. Existing records retained. Check SD/storage status.", deleting_profile ? PageProfile : PageSettings);
        else if(deleting_profile) show_profiles(app); else show_settings(app);
        break;
    }
    case EventExport: go_back(app, PageExport); break;
    case EventCsv: export_database(app, false); break;
    case EventJson: export_database(app, true); break;
    case EventHelp:
        furi_string_printf(app->content,
            "%s\nScan Pet uses the selected scan strategy. Auto Detect switches carriers after the minimum dwell and may interrupt weak reads. Select Firmware for uninterrupted scanning. " PET_FIRMWARE_FDXA_HELP " Hold still at least 3 seconds at each location.\nA and B are timing scores; A is experimental. Lines show their average. Not RSSI or distance. Blue means 125 kHz, purple 134.2 kHz; orange signals an accepted frame.\nNative RF validation remains pending; a failed read does not prove no chip.\nContinuous off: 30-second attempt. Auto resume: result for 3s then scan. Manual restart permits the last chip again.\nProfiles: 48. History: 128. Learned scan settings: 16 validated FDX-B reads, separate from profiles. Reset order in Advanced.\nNo network, writing, owner information or registry modification. Lookup shows AAHA's URL for manual entry.\n\n%s\n%s",
            app->fdxa_available ? "FDX-B and FDX-A. No HDX." : "FDX-B only: this firmware has no compatible FDX-A decoder. No HDX.",
            app->status, app->dirty ? "Unsaved changes exist in RAM." : "No pending changes.");
        show_text(app, PageMessage, PageHome); break;
    default: return false;
    }
    return true;
}

static void sample_relative(PetApp* app, uint32_t now) {
    if(!app->adc) return;
    if(app->scanner_status.state != PetScannerReading) return;
    read_pin_burst(app, app->signal_samples, app->signal_offsets);
    uint32_t carrier = app->scanner_status.requested_hz;
    float score = pet_signal_bit_score(app->signal_samples, app->signal_offsets, PET_PIN_SAMPLES,
        SystemCoreClock, carrier);
    float score_a = pet_signal_fdxa_score(app->signal_samples, app->signal_offsets, PET_PIN_SAMPLES,
        SystemCoreClock, carrier);
    uint32_t dt = app->relative_at_ms ? now - app->relative_at_ms : 100;
    pet_signal_observe(&app->relative, score, dt);
    pet_signal_observe(&app->relative_a, score_a, dt);
    app->relative_at_ms = now;
    float percent = app->relative.smoothed;
    bool frame = app->scanner_status.frame_sensed;
    if(app->db->settings[PetSound] && percent >= 15.f && !frame) {
        uint32_t gap = 500u - (uint32_t)(percent * 4.f);
        if(gap < 80u) gap = 80u;
        if(!app->signal_click_ms || (uint32_t)(now - app->signal_click_ms) >= gap) {
            signal_click_on.data.sound.volume = percent / 200.f;
            notification_message(app->notifications, &signal_click);
            app->signal_click_ms = now;
        }
    }
}

static void tick_callback(void* context) {
    PetApp* app = context;
    uint32_t now = now_ms();
    if(app->pin.active) {
        pin_capture_tick(app, now);
        return;
    }
    ProtocolId protocol;
    if(app->scan.state == PetScanning && pet_scanner_take_result(app->worker, &protocol)) {
        stop_worker(app);
        app->scan_cancelled = false;
        /* Dictionary-local IDs equal PetProtocol values. Unused payload bytes stay zero. */
        PetChip chip = {.protocol = (uint8_t)protocol};
        protocol_dict_get_data(app->dict, protocol, chip.raw, sizeof(chip.raw));
        bool fresh = pet_scan_accept(&app->scan, &chip, app->db->settings[PetSuppressDuplicates], app->db->settings[PetAutoResume], now);
        if(fresh) {
            app->detection_saved = false;
            app->detection_recorded = false;
            pet_tag_parse(&app->tag, &chip);
            if(chip.protocol == PetProtocolFdxB) learn_detection(app, chip.raw);
            app->recognized_temperature = false;
            if(app->tag.extra) {
                FuriString* rendered = furi_string_alloc();
                protocol_dict_render_data(app->dict, rendered, protocol);
                const char* temp = strstr(furi_string_get_cstr(rendered), "Temperature: ");
                if(temp) {
                    temp += strlen("Temperature: ");
                    size_t len = strcspn(temp, "\n");
                    if(len > 0 && len < sizeof(app->temperature) && strncmp(temp, "---", 3) != 0) {
                        memcpy(app->temperature, temp, len); app->temperature[len] = 0;
                        app->recognized_temperature = true;
                    }
                }
                furi_string_free(rendered);
            }
            if(app->db->settings[PetAutoSave]) {
                if(pet_record(app->db, &chip, timestamp())) {
                    app->detection_recorded = true;
                    app->dirty = true;
                    app->detection_saved = save_database(app, app->db);
                } else snprintf(app->status, sizeof(app->status), "Profile capacity reached. Detection not saved.");
            }
            notify_result(app);
            show_result(app);
        }
    }
    if(app->scan.state == PetScanning) {
        pet_scanner_get_status(app->worker, &app->scanner_status);
        sample_relative(app, now);
        update_scan_led(app);
        if(app->scanner_status.state == PetScannerError) {
            stop_worker(app);
            pet_scan_cancel(&app->scan);
            char error[224];
            snprintf(error, sizeof(error), "Scanner error: %s\nNo hidden fallback. Use Advanced for a manual firmware compatibility test.",
                app->scanner_status.error);
            show_message(app, error, PageHome);
            return;
        }
    }
    if(app->scan.state == PetScanning && app->scanner_status.state == PetScannerTimedOut) {
        pet_scan_cancel(&app->scan);
        stop_worker(app);
        app->scan_cancelled = false;
        show_message(app, "30-second attempt ended. No validated FDX-B or FDX-A read. This does not mean no chip exists. Reposition and scan again.", PageHome);
        return;
    }
    if(pet_scan_resume_due(&app->scan, now)) { start_scan(app, false); return; }
    if(app->page == PageScan) {
        unsigned lines = pet_signal_lines((app->relative.smoothed + app->relative_a.smoothed) / 2.f);
        unsigned percent = (unsigned)(app->relative.smoothed + 0.5f);
        unsigned percent_a = (unsigned)(app->relative_a.smoothed + 0.5f);
        with_view_model(app->scan_view, ScanModel * model, {
            model->seconds = (uint32_t)(now - app->scan.started) / 1000;
            model->requested_hz = app->scanner_status.requested_hz;
            model->lines = lines > 10 ? 10 : lines;
            model->percent_b = percent > 100 ? 100 : percent;
            model->percent_a = percent_a > 100 ? 100 : percent_a;
        }, true);
    }
}

static const ProtocolBase* find_protocol(
    const ProtocolBase* const* table, size_t count, const char* name, size_t data_size) {
    /* Enum positions can change without an API-major bump. Search supported tables by name. */
    for(size_t i = 0; i < count; ++i) {
        const ProtocolBase* protocol = table[i];
        if(protocol && strcmp(protocol->name, name) == 0 &&
           protocol->data_size == data_size && protocol->validate_count &&
           (protocol->features & LFRFIDFeatureASK)) return protocol;
    }
    return NULL;
}

int32_t pet_chip_reader_app(void* argument) {
    UNUSED(argument);
    PetApp* app = calloc(1, sizeof(PetApp));
    app->profile = -1;
    app->db = malloc(sizeof(PetDatabase));
    app->gui = furi_record_open(RECORD_GUI);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->dispatcher = view_dispatcher_alloc();
    app->menu = submenu_alloc(); app->widget = widget_alloc();
    app->settings = variable_item_list_alloc(); app->input = text_input_alloc(); app->text = text_box_alloc();
    app->content = furi_string_alloc();
    app->signal_samples = malloc(PET_PIN_SAMPLES * sizeof(uint16_t));
    app->signal_offsets = malloc(PET_PIN_SAMPLES * sizeof(uint32_t));
    /* Borrow firmware descriptors. Dictionary-local IDs equal PetProtocol: FDX-B 0, then FDX-A 1
     * when this firmware has a compatible descriptor. */
    const ProtocolBase* protocols[PetProtocolCount] = {
        [PetProtocolFdxB] = find_protocol(lfrfid_protocols, LFRFIDProtocolMax, "FDX-B", PET_RAW_SIZE),
        [PetProtocolFdxA] = find_protocol(lfrfid_protocols, LFRFIDProtocolMax, "FDX-A", PET_FDXA_SIZE),
    };
    app->fdxa_available = protocols[PetProtocolFdxA] != NULL;
    app->dict = protocols[PetProtocolFdxB] ?
        protocol_dict_alloc(protocols, app->fdxa_available ? PetProtocolCount : 1) : NULL;
    app->worker = app->dict ? pet_scanner_alloc(app->dict) : NULL;
    app->scan_view = view_alloc();
    view_set_context(app->scan_view, app);
    view_allocate_model(app->scan_view, ViewModelTypeLocking, sizeof(ScanModel));
    view_set_draw_callback(app->scan_view, scan_draw); view_set_input_callback(app->scan_view, scan_input);
    view_dispatcher_set_event_callback_context(app->dispatcher, app);
    view_dispatcher_set_custom_event_callback(app->dispatcher, custom_callback);
    view_dispatcher_set_navigation_event_callback(app->dispatcher, back_callback);
    view_dispatcher_set_tick_event_callback(app->dispatcher, tick_callback, 100);
    view_dispatcher_add_view(app->dispatcher, ViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->dispatcher, ViewScan, app->scan_view);
    view_dispatcher_add_view(app->dispatcher, ViewWidget, widget_get_view(app->widget));
    view_dispatcher_add_view(app->dispatcher, ViewSettings, variable_item_list_get_view(app->settings));
    view_dispatcher_add_view(app->dispatcher, ViewInput, text_input_get_view(app->input));
    view_dispatcher_add_view(app->dispatcher, ViewText, text_box_get_view(app->text));
    view_dispatcher_attach_to_gui(app->dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    load_database(app); load_scanner_settings(app); load_learning(app);
#ifdef PET_DOCUMENTATION_BUILD
    pet_documentation_ready(app, argument);
#else
    show_initial(app);
#endif
    view_dispatcher_run(app->dispatcher);
    pet_scan_cancel(&app->scan); stop_worker(app);
    for(unsigned i = 0; i < ViewCount; ++i) view_dispatcher_remove_view(app->dispatcher, i);
    view_dispatcher_free(app->dispatcher);
    view_free(app->scan_view); submenu_free(app->menu); widget_free(app->widget);
    variable_item_list_free(app->settings); text_input_free(app->input); text_box_free(app->text);
    pet_scanner_free(app->worker);
    if(app->dict) protocol_dict_free(app->dict);
    signal_meter_stop(app);
    backlight_hold(app, false);
    furi_string_free(app->content);
    free(app->signal_samples);
    free(app->signal_offsets);
    /* Drain bounded result sequences and scan-blink cleanup before closing the record. */
    notification_message_block(app->notifications, &sequence_empty);
    furi_record_close(RECORD_NOTIFICATION); furi_record_close(RECORD_STORAGE); furi_record_close(RECORD_GUI);
    free(app->db); free(app);
    return 0;
}
