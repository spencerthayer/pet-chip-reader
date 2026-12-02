#include "pet_core.h"
#include "rfid/scanner_backend.h"
#include <furi.h>
#include <furi_hal.h>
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

#define PET_DIR EXT_PATH("apps_data/pet_chip_reader")
#define PET_FILE PET_DIR "/pets.bin"
#define PET_BACKUP PET_DIR "/pets.bak"
#define PET_TEMP PET_DIR "/pets.tmp"
#define PET_SCANNER_FILE PET_DIR "/scanner.cfg"
#define PET_SCANNER_BACKUP PET_DIR "/scanner.bak"
#define PET_SCANNER_TEMP PET_DIR "/scanner.tmp"
#define AAHA_URL "https://www.aaha.org/for-veterinary-professionals/microchip-search/"

enum { ViewMenu, ViewScan, ViewWidget, ViewSettings, ViewInput, ViewText, ViewCount };
typedef enum {
    PageHome, PageScan, PageResult, PageActions, PageProfiles, PageHistory,
    PageProfile, PageDetails, PageLookup, PageSettings, PageExport, PageInput,
    PageConfirmDelete, PageConfirmClear, PageMessage, PageDiagnostics,
} PetPage;
enum {
    EventScan = 1, EventProfiles, EventHistory, EventSettings, EventHelp,
    EventActions, EventDetails, EventLookup, EventSave, EventName, EventNotes,
    EventDelete, EventConfirm, EventExport, EventCsv, EventJson, EventClear,
    EventEditDone, EventResultBack, EventDiagnostics, EventDiagnosticExport,
    EventProfileActions,
    EventScannerSettingBase = 500,
    EventProfileBase = 100, EventHistoryBase = 200, EventSettingBase = 400,
};
enum { ScannerBackend, ScannerCarrier, ScannerAutomatic, ScannerDwell, ScannerDiagnostics, ScannerSettingCount };
typedef struct {
    uint32_t seconds;
    uint32_t requested_hz;
    uint8_t frame;
    bool continuous;
    bool native;
    bool automatic;
} ScanModel;
typedef struct {
    ViewDispatcher* dispatcher;
    Gui* gui;
    Storage* storage;
    NotificationApp* notifications;
    Submenu* menu;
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
    const NotificationSequence* scan_led;
    bool signal_feedback_active;
    bool signal_feedback_sent;
    uint32_t signal_feedback_ms;
    uint32_t scan_led_hz;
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
    char temperature[32];
    char edit[PET_NOTES_SIZE];
    char status[80];
} PetApp;

static void show_home(PetApp* app);
static void show_result(PetApp* app);
static void show_profiles(PetApp* app);
static void show_history(PetApp* app);
static void show_profile(PetApp* app);
static void show_settings(PetApp* app);
static void start_scan(PetApp* app, bool manual);
static void show_diagnostics(PetApp* app);
static void persist_diagnostics(PetApp* app);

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

static void stop_scan_led(PetApp* app) {
    if(app->scan_led) notification_message(app->notifications, &sequence_blink_stop);
    app->scan_led = NULL;
    app->scan_led_hz = 0;
}

static const NotificationMessage signal_hum = {
    .type = NotificationMessageTypeSoundOn,
    .data.sound = {.frequency = 130.81f, .volume = 0.12f},
};
static const NotificationSequence signal_tone = {
    &signal_hum, &message_delay_100, &message_sound_off, NULL,
};
static const NotificationSequence signal_haptic = {
    &message_vibro_on, &message_delay_25, &message_vibro_off, NULL,
};
static const NotificationSequence result_haptic = {
    &message_vibro_on, &message_delay_250, &message_vibro_off, NULL,
};
static void update_signal_feedback(PetApp* app) {
    const PetScannerStatus* status = &app->scanner_status;
    bool active = status->state == PetScannerReading &&
                  (status->signal_sensed || status->frame_sensed);
    if(!active) { app->signal_feedback_active = false; return; }
    if(app->signal_feedback_active) return;
    app->signal_feedback_active = true;
    uint32_t now = now_ms();
    if(app->signal_feedback_sent && (uint32_t)(now - app->signal_feedback_ms) < 2000u) return;
    if(!app->db->settings[PetSound] && !app->db->settings[PetVibration]) return;
    app->signal_feedback_sent = true;
    app->signal_feedback_ms = now;
    if(app->db->settings[PetSound]) notification_message(app->notifications, &signal_tone);
    if(app->db->settings[PetVibration]) notification_message(app->notifications, &signal_haptic);
}

static void update_scan_led(PetApp* app) {
    update_signal_feedback(app);
    const PetScannerStatus* status = &app->scanner_status;
    if(!app->db->settings[PetLed] ||
       (status->state != PetScannerStarting && status->state != PetScannerReading)) {
        stop_scan_led(app);
        return;
    }
    if(app->scan_led && app->scan_led_hz != status->requested_hz) stop_scan_led(app);
    /* Partial frames are not a chip identification. Only notify_result may flash green. */
    const NotificationSequence* sequence = (status->frame_sensed || status->signal_sensed) ?
        &sequence_blink_start_yellow : &sequence_blink_start_blue;
    if(app->scan_led != sequence) {
        notification_message(app->notifications, sequence);
        app->scan_led = sequence;
    }
    app->scan_led_hz = status->requested_hz;
}

static void stop_worker(PetApp* app) {
    pet_scanner_get_status(app->worker, &app->scanner_status);
    if(app->scanner_status.state == PetScannerStarting ||
       app->scanner_status.state == PetScannerReading ||
       app->scanner_status.state == PetScannerSwitching) app->scan_cancelled = true;
    pet_scanner_stop(app->worker);
    stop_scan_led(app);
    app->signal_feedback_active = false;
    pet_scanner_get_status(app->worker, &app->scanner_status);
    persist_diagnostics(app);
}
static const NotificationSequence result_tone = {
    &message_note_c5, &message_delay_100, &message_note_e5, &message_delay_100,
    &message_note_g5, &message_delay_100, &message_sound_off, NULL,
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
    if(app->page == PageConfirmDelete || app->page == PageConfirmClear)
        send_event(app, button == GuiButtonTypeRight ? EventConfirm : EventResultBack);
    else if(app->page == PageResult)
        send_event(app, button == GuiButtonTypeLeft ? EventScan : EventActions);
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
    menu_begin(app, PageHome, "Pet Chip Reader");
    menu_item(app, "Scan FDX-B", EventScan);
    menu_item(app, "Pet profiles", EventProfiles);
    menu_item(app, "Scan history", EventHistory);
    menu_item(app, "Settings", EventSettings);
    menu_item(app, "Help / storage status", EventHelp);
    menu_show(app);
}

static void scan_draw(Canvas* canvas, void* context) {
    ScanModel* model = context;
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 9, AlignCenter, AlignBottom,
        model->native ? "Native FDX-B" : "Firmware FDX-B");
    canvas_set_font(canvas, FontSecondary);
    char elapsed[40];
    snprintf(elapsed, sizeof(elapsed), "%lus %s", (unsigned long)model->seconds,
        model->continuous ? "continuous" : "30s attempt");
    canvas_draw_str_aligned(canvas, 64, 20, AlignCenter, AlignBottom, elapsed);
    /* Vector animation, not a signal-strength measurement. */
    canvas_draw_rframe(canvas, 47, 24, 34, 16, 7);
    canvas_draw_line(canvas, 55, 25, 55, 39);
    canvas_draw_line(canvas, 73, 25, 73, 39);
    for(unsigned i = 0; i <= model->frame % 3; ++i) {
        canvas_draw_line(canvas, 40 - i * 4, 27 - i, 40 - i * 4, 37 + i);
        canvas_draw_line(canvas, 88 + i * 4, 27 - i, 88 + i * 4, 37 + i);
    }
    if(model->requested_hz)
        snprintf(elapsed, sizeof(elapsed), "Req %lu Hz%s", (unsigned long)model->requested_hz,
            model->automatic ? " Auto" : "");
    else snprintf(elapsed, sizeof(elapsed), "%s",
        model->native ? "Carrier: initializing" : "Carrier: firmware controlled");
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
    stop_worker(app);
    if(!app->worker) {
        show_message(app, "Firmware FDX-B decoder unavailable or incompatible. Use the documented Momentum firmware/SDK.", PageHome);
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
        .mode = (PetScannerMode)app->scanner_settings.mode,
        .dwell_ms = (uint32_t)app->scanner_settings.dwell_seconds * 1000u,
        .timeout_ms = app->db->settings[PetContinuous] ? 0 : 30000,
        .diagnostics = app->scanner_settings.diagnostics,
    };
    if(!pet_scanner_start(app->worker, &config)) {
        stop_worker(app);
        pet_scan_cancel(&app->scan);
        char error[224];
        snprintf(error, sizeof(error), "Scanner start failed: %s\nSelect Firmware in Settings to use compatibility mode.",
            app->scanner_status.error);
        show_message(app, error, PageHome);
        return;
    }
    pet_scanner_get_status(app->worker, &app->scanner_status);
    update_scan_led(app);
    app->page = PageScan;
    with_view_model(app->scan_view, ScanModel * model, {
        model->seconds = 0; model->frame = 0; model->continuous = app->db->settings[PetContinuous];
        model->native = config.mode != PetScannerFirmware;
        model->automatic = config.mode == PetScannerAutomatic;
        model->requested_hz = config.mode == PetScannerFirmware ? 0 :
            config.mode == PetScannerNativeStandard ? 125000 : 134200;
    }, true);
    view_dispatcher_switch_to_view(app->dispatcher, ViewScan);
}
static void show_result(PetApp* app) {
    app->page = PageResult;
    widget_reset(app->widget);
    const char* title = "FDX-B detected";
    int p = pet_profile_find(app->db, app->tag.raw);
    if(app->db->settings[PetSavedNames] && p >= 0 && app->db->profiles[p].name[0]) title = app->db->profiles[p].name;
    widget_add_text_box_element(app->widget, 0, 0, 128, 14, AlignCenter, AlignTop, title, true);
    const char* id = app->db->settings[PetFullId] ? app->tag.id : "Identifier hidden";
    widget_add_string_element(app->widget, 64, 27, AlignCenter, AlignBottom, FontPrimary, id);
    char extra[48];
    if(app->db->settings[PetDecodedFields]) snprintf(extra, sizeof(extra), "%s %u", pet_code_kind(app->tag.code), app->tag.code);
    else snprintf(extra, sizeof(extra), "FDX-B decoder validated");
    widget_add_string_element(app->widget, 64, 39, AlignCenter, AlignBottom, FontSecondary, extra);
    widget_add_string_element(app->widget, 64, 49, AlignCenter, AlignBottom, FontSecondary,
        app->scan.state == PetResumePending ? "Resuming in 3s. Right: actions." : (app->detection_saved ? "Saved to SD. Right: actions" : "Not saved. Right: actions"));
    widget_add_button_element(app->widget, GuiButtonTypeLeft, "Restart", button_callback, app);
    widget_add_button_element(app->widget, GuiButtonTypeRight, "Actions", button_callback, app);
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
        PetTag tag; pet_tag_parse(&tag, p->raw, PET_RAW_SIZE);
        menu_item(app, app->db->settings[PetSavedNames] && p->name[0] ? p->name : tag.id, EventProfileBase + i);
    }
    if(!app->db->profile_count) menu_item(app, "No saved profiles", EventResultBack);
    menu_show(app);
}
static void show_history(PetApp* app) {
    menu_begin(app, PageHistory, "Recent scans (max 128)");
    for(int i = app->db->history_count - 1; i >= 0; --i) {
        PetTag tag; pet_tag_parse(&tag, app->db->history[i].raw, PET_RAW_SIZE);
        menu_item(app, tag.id, EventHistoryBase + i);
    }
    if(!app->db->history_count) menu_item(app, "No saved scans", EventResultBack);
    menu_show(app);
}
static void show_profile_actions(PetApp* app) {
    if(app->profile < 0 || app->profile >= app->db->profile_count) { show_profiles(app); return; }
    PetProfile* p = &app->db->profiles[app->profile];
    pet_tag_parse(&app->tag, p->raw, PET_RAW_SIZE);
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
    pet_tag_parse(&app->tag, p->raw, PET_RAW_SIZE);
    app->page = PageProfile;
    widget_reset(app->widget);
    widget_add_text_box_element(app->widget, 0, 0, 128, 12, AlignCenter, AlignTop,
        app->db->settings[PetSavedNames] && p->name[0] ? p->name : "FDX-B chip ID", true);
    if(app->db->settings[PetFullId]) {
        char first[9];
        snprintf(first, sizeof(first), "%.8s", app->tag.id);
        widget_add_string_element(app->widget, 64, 31, AlignCenter, AlignBottom, FontBigNumbers, first);
        widget_add_string_element(app->widget, 64, 51, AlignCenter, AlignBottom, FontBigNumbers, app->tag.id + 8);
    } else {
        widget_add_string_element(app->widget, 64, 32, AlignCenter, AlignBottom, FontSecondary, "Identifier hidden");
    }
    widget_add_button_element(app->widget, GuiButtonTypeLeft, "Back", button_callback, app);
    widget_add_button_element(app->widget, GuiButtonTypeRight, "Actions", button_callback, app);
    view_dispatcher_switch_to_view(app->dispatcher, ViewWidget);
}
static void show_details(PetApp* app, PetPage back) {
    furi_string_printf(app->content, "Protocol: FDX-B\n");
    if(app->db->settings[PetFullId]) furi_string_cat_printf(app->content, "ID: %s\n", app->tag.id);
    if(app->db->settings[PetDecodedFields]) {
        furi_string_cat_printf(app->content, "%s: %u\nNational: %012" PRIu64 "\nAnimal: %s\nExtra-data flag: %s\n",
            pet_code_kind(app->tag.code), app->tag.code, app->tag.national,
            app->tag.animal ? "Yes" : "No", app->tag.extra ? "Yes" : "No");
        if(app->tag.code >= 1000) furi_string_cat(app->content, "Not a standard 15-digit ID\n");
        furi_string_cat_printf(app->content, "Extra bytes: %02X%02X%02X\n", app->tag.raw[8], app->tag.raw[9], app->tag.raw[10]);
        if(app->recognized_temperature && app->tag.extra)
            furi_string_cat_printf(app->content, "Firmware temperature: %s\nNot a clinical measurement.\n", app->temperature);
    }
    furi_string_cat(app->content, "Raw decoded (not RF frame):\n");
    for(unsigned i = 0; i < PET_RAW_SIZE; ++i) furi_string_cat_printf(app->content, "%02X%s", app->tag.raw[i], (i + 1) % 6 ? " " : "\n");
    int index = pet_profile_find(app->db, app->tag.raw);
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
    const uint32_t first = PET_SETTINGS_COUNT + ScannerSettingCount;
    if(index < first) {
        VariableItem* item = variable_item_list_get(((PetApp*)context)->settings, index);
        uint8_t count = index == PET_SETTINGS_COUNT + ScannerDwell ? 3 : 2;
        variable_item_set_current_value_index(item, (variable_item_get_current_value_index(item) + 1) % count);
        setting_changed(item);
    } else if(index == first) send_event(context, EventDiagnostics);
    else if(index == first + 1) send_event(context, EventDiagnosticExport);
    else if(index == first + 2) send_event(context, EventExport);
    else if(index == first + 3) send_event(context, EventClear);
}
static void show_settings(PetApp* app) {
    app->page = PageSettings;
    variable_item_list_reset(app->settings);
    for(unsigned i = 0; i < PET_SETTINGS_COUNT; ++i) {
        VariableItem* item = variable_item_list_add(app->settings, setting_names[i], 2, setting_changed, app);
        variable_item_set_current_value_index(item, app->db->settings[i]);
        variable_item_set_current_value_text(item, app->db->settings[i] ? "On" : "Off");
    }
    static const char* names[ScannerSettingCount] = {
        "Scanner backend", "Native carrier", "Auto switching", "Auto dwell", "Diagnostics",
    };
    static const uint8_t counts[ScannerSettingCount] = {2, 2, 2, 3, 2};
    bool native = app->scanner_settings.mode != PetScannerFirmware;
    uint8_t indices[ScannerSettingCount] = {
        native, app->scanner_settings.mode == PetScannerNativeStandard,
        app->scanner_settings.mode == PetScannerAutomatic,
        app->scanner_settings.dwell_seconds / 5 - 1, app->scanner_settings.diagnostics,
    };
    static const char* dwells[] = {"5 seconds", "10 seconds", "15 seconds"};
    const char* values[ScannerSettingCount] = {
        native ? "Native" : "Firmware",
        !native ? "Firmware" : indices[ScannerCarrier] ? "125000 Hz" : "134200 Hz",
        indices[ScannerAutomatic] ? "On (134 first)" : "Off",
        dwells[indices[ScannerDwell]], app->scanner_settings.diagnostics ? "On" : "Off",
    };
    for(unsigned i = 0; i < ScannerSettingCount; ++i) {
        VariableItem* item = variable_item_list_add(app->settings, names[i], counts[i], setting_changed, app);
        variable_item_set_current_value_index(item, indices[i]);
        variable_item_set_current_value_text(item, values[i]);
    }
    variable_item_list_add(app->settings, "View scan diagnostics", 1, NULL, app);
    variable_item_list_add(app->settings, "Export scan diagnostics", 1, NULL, app);
    variable_item_list_add(app->settings, "Export history", 1, NULL, app);
    variable_item_list_add(app->settings, "Clear scan history", 1, NULL, app);
    /* SDK items live in a growable array. Cache pointers only after every append. */
    for(unsigned i = 0; i < PET_SETTINGS_COUNT; ++i)
        app->setting_items[i] = variable_item_list_get(app->settings, i);
    for(unsigned i = 0; i < ScannerSettingCount; ++i)
        app->scanner_items[i] = variable_item_list_get(app->settings, PET_SETTINGS_COUNT + i);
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
    furi_string_printf(app->content,
        "Scanner diagnostics: %s\nRunning firmware: %s %s\nBranch: %s\nCommit: %s\n"
        "Build SDK: Momentum mntm-012 API 87.1\nRuntime API: not queried\n"
        "Native hardware verification: pending\n",
        app->scan_diagnostics ? "enabled for last scan" : "disabled for last scan",
        version_get_firmware_origin(version), version_get_version(version),
        version_get_gitbranch(version), version_get_githash(version));
    if(!app->scan_attempted) {
        furi_string_cat(app->content, "\nNo scan attempted this session.\n");
        return;
    }
    static const char* modes[] = {"Firmware", "Native 134200 Hz", "Native 125000 Hz", "Automatic 134200/125000 Hz"};
    static const char* states[] = {"Idle", "Starting", "Reading", "Switching", "Detected", "Timed out", "Stopped", "Error"};
    furi_string_cat_printf(app->content,
        "\nBackend: %s\nMode: %s\nState: %s\n",
        s->mode == PetScannerFirmware ? "Firmware compatibility" : "Native read-only",
        modes[s->mode], states[s->state]);
    if(!app->scan_diagnostics) {
        furi_string_cat_printf(app->content,
            "Scan duration: %" PRIu32 " ms\nInit/acquisition error: %s\n"
            "Cancellation requested: %s\nCleanup complete: %s\n"
            "Detailed diagnostics disabled. Enable Diagnostics in Settings before scanning.\n",
            s->scan_duration_ms, s->error[0] ? s->error : "none reported",
            app->scan_cancelled ? "yes" : "no", s->cleanup_complete ? "yes" : "no");
        return;
    }
    if(s->mode == PetScannerFirmware) {
        furi_string_cat(app->content,
            "Requested carrier: firmware controlled\nCalculated carrier: unavailable (firmware controlled)\n");
    } else {
        furi_string_cat_printf(app->content,
            "Requested carrier: %" PRIu32 " Hz\nCalculated carrier: %.3f Hz\nTimer clock: %" PRIu32 " Hz\n"
            "PSC register: %" PRIu32 "\nARR register: %" PRIu32 "\nCCR register: %" PRIu32 "\n",
            s->requested_hz, s->calculated_hz, s->timer_clock_hz, s->prescaler, s->autoreload, s->compare);
    }
    furi_string_cat_printf(app->content,
        "Measured carrier: unavailable (no scope measurement)\n"
        "Scan duration: %" PRIu32 " ms\nValidated detections: %" PRIu32 "\n",
        s->scan_duration_ms, s->validated_detections);
    if(s->mode == PetScannerFirmware) {
        furi_string_cat(app->content,
            "Acquisition events: unavailable (firmware API)\n"
            "Decoder events: unavailable (firmware API)\n"
            "Acquisition overruns: unavailable (firmware API)\n");
    } else {
        furi_string_cat_printf(app->content,
            "Acquisition events: %" PRIu32 "\nDecoder events: %" PRIu32 "\n"
            "Acquisition overruns: %" PRIu32 "\n",
            s->acquisition_events, s->decoder_events, s->overruns);
    }
    if(s->validated_detections)
        furi_string_cat_printf(app->content, "Time to first detection: %" PRIu32 " ms\n", s->time_to_first_ms);
    else furi_string_cat(app->content, "Time to first detection: unavailable\n");
    furi_string_cat_printf(app->content,
        "Frequency switches: %" PRIu32 "\n"
        "Init/acquisition error: %s\nCancellation requested: %s\nCleanup complete: %s\n"
        "Auto dwell configured: %u seconds\n"
        "Snapshot copied under worker lock; no ISR logging.\n",
        s->frequency_switches, s->error[0] ? s->error : "none reported",
        app->scan_cancelled ? "yes" : "no", s->cleanup_complete ? "yes" : "no",
        app->scanner_settings.dwell_seconds);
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
    show_text(app, PageDiagnostics, PageSettings);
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
        show_message(app, "No scan in this session.\nSaved diagnostics retained.\nUse View scan diagnostics.", PageSettings);
        return;
    }
    render_diagnostics(app);
    bool ok = save_scan_diagnostics(app);
    show_message(app, ok ? "Diagnostics saved to\napps_data/pet_chip_reader/diagnostics.txt" :
        "Diagnostics export failed. Check SD.", PageSettings);
}

static void go_back(PetApp* app, PetPage page) {
    if(page == PageProfile) show_profile(app);
    else if(page == PageProfiles) show_profiles(app);
    else if(page == PageHistory) show_history(app);
    else if(page == PageSettings) show_settings(app);
    else if(page == PageActions) show_actions(app);
    else if(page == PageExport) {
        menu_begin(app, PageExport, "Export (replaces old export)");
        menu_item(app, "Export CSV", EventCsv); menu_item(app, "Export JSON", EventJson); menu_show(app);
    } else show_home(app);
}
static bool back_callback(void* context) {
    PetApp* app = context;
    stop_worker(app);
    pet_scan_cancel(&app->scan);
    switch(app->page) {
    case PageHome: view_dispatcher_stop(app->dispatcher); break;
    case PageActions: show_result(app); break;
    case PageProfile: show_profiles(app); break;
    case PageInput: case PageConfirmDelete: show_profile(app); break;
    case PageConfirmClear: case PageExport: show_settings(app); break;
    case PageDetails: case PageLookup: case PageMessage: case PageDiagnostics: go_back(app, app->return_page); break;
    default: show_home(app); break;
    }
    return true;
}
static bool custom_callback(void* context, uint32_t event) {
    PetApp* app = context;
    if(event >= EventScannerSettingBase && event < EventScannerSettingBase + ScannerSettingCount) {
        unsigned i = event - EventScannerSettingBase;
        uint8_t value = variable_item_get_current_value_index(app->scanner_items[i]);
        if(i == ScannerBackend) app->scanner_settings.mode = value ? PetScannerNativeFDXB : PetScannerFirmware;
        else if(i == ScannerCarrier) app->scanner_settings.mode = value ? PetScannerNativeStandard : PetScannerNativeFDXB;
        else if(i == ScannerAutomatic) app->scanner_settings.mode = value ? PetScannerAutomatic : PetScannerNativeFDXB;
        else if(i == ScannerDwell) app->scanner_settings.dwell_seconds = (value + 1) * 5;
        else app->scanner_settings.diagnostics = value != 0;
        if(!save_scanner_settings(app)) show_message(app, app->status, PageSettings);
        else {
            uint8_t selected = variable_item_list_get_selected_item_index(app->settings);
            show_settings(app);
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
            pet_tag_parse(&app->tag, h->raw, PET_RAW_SIZE);
            app->recognized_temperature = false;
            char date[32]; format_date(h->timestamp, date, sizeof(date));
            show_details(app, PageHistory);
            furi_string_cat_printf(app->content, "\nThis scan: %s\n", date);
            text_box_set_text(app->text, furi_string_get_cstr(app->content));
        }
        return true;
    }
    switch(event) {
    case EventProfileActions: show_profile_actions(app); break;
    case EventScan: start_scan(app, true); break;
    case EventProfiles: show_profiles(app); break;
    case EventHistory: show_history(app); break;
    case EventSettings: show_settings(app); break;
    case EventResultBack: back_callback(app); break;
    case EventActions: show_actions(app); break;
    case EventDetails: show_details(app, app->page); break;
    case EventLookup:
        furi_string_printf(app->content, "AAHA microchip search\n\n%s\n\nOpen this exact URL on a phone or computer. Enter the chip ID manually. No network or registry lookup is performed on Flipper.\n\nID: %s\nResults do not establish ownership.", AAHA_URL, app->tag.id);
        show_text(app, PageLookup, app->page); break;
    case EventDiagnostics: show_diagnostics(app); break;
    case EventDiagnosticExport: export_diagnostics(app); break;
    case EventSave: {
        app->profile = pet_profile_find(app->db, app->tag.raw);
        if(!app->detection_recorded) {
            if(!pet_record(app->db, app->tag.raw, timestamp())) { show_message(app, "Profile capacity reached (48). Delete a profile first.", PageActions); break; }
            app->detection_recorded = true;
            app->profile = pet_profile_find(app->db, app->tag.raw);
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
            "FDX-B only. No FDX-A/HDX.\nHold still at least 3 seconds at each location. Start around shoulders/neck. Reposition slowly.\nFirmware compatibility is the default. Native read-only modes request 134200 or 125000 Hz; automatic starts at 134200 and fully stops/restarts at each dwell. Select native explicitly in Settings. No automatic fallback. Native hardware validation remains pending.\n125kHz antenna vs 134.2kHz chips: range may be very short. A failed read does not prove no chip.\n\nContinuous off: 30-second attempt. Auto resume: 3-second result then scan. Duplicate suppression compares the last chip ID, ignoring changing temperature/extra fields. Manual restart allows a fresh detection.\n\nProfiles: 48 maximum. History: latest 128 saved scans, oldest rolls off. Disabling auto-save keeps detections unsaved until Save.\n\nRTC dates use device clock. Set it correctly; unknown dates stay unknown.\n\n%s\n%s\n\nCorrupt file: back up pets.bin/pets.bak, then remove the unreadable file using a computer before restarting. Scanner settings are separate scanner.cfg/scanner.bak; corrupt scanner settings use firmware defaults and remain preserved. No corrupt file is overwritten automatically.",
            app->status, app->dirty ? "Unsaved changes exist in RAM." : "No pending changes.");
        show_text(app, PageMessage, PageHome); break;
    default: return false;
    }
    return true;
}

static void tick_callback(void* context) {
    PetApp* app = context;
    uint32_t now = now_ms();
    ProtocolId protocol;
    if(app->scan.state == PetScanning && pet_scanner_take_result(app->worker, &protocol)) {
        stop_worker(app);
        app->scan_cancelled = false;
        if(protocol != 0 || protocol_dict_get_data_size(app->dict, 0) != PET_RAW_SIZE) {
            pet_scan_cancel(&app->scan);
            show_message(app, "Unsupported firmware protocol data. Update matching firmware/app.", PageHome);
            return;
        }
        uint8_t raw[PET_RAW_SIZE];
        protocol_dict_get_data(app->dict, 0, raw, sizeof(raw));
        bool fresh = pet_scan_accept(&app->scan, raw, app->db->settings[PetSuppressDuplicates], app->db->settings[PetAutoResume], now);
        if(fresh) {
            app->detection_saved = false;
            app->detection_recorded = false;
            pet_tag_parse(&app->tag, raw, sizeof(raw));
            FuriString* rendered = furi_string_alloc();
            protocol_dict_render_data(app->dict, rendered, 0);
            const char* temp = strstr(furi_string_get_cstr(rendered), "Temperature: ");
            app->recognized_temperature = false;
            if(app->tag.extra && temp) {
                temp += strlen("Temperature: ");
                size_t len = strcspn(temp, "\n");
                if(len > 0 && len < sizeof(app->temperature) && strncmp(temp, "---", 3) != 0) {
                    memcpy(app->temperature, temp, len); app->temperature[len] = 0;
                    app->recognized_temperature = true;
                }
            }
            furi_string_free(rendered);
            if(app->db->settings[PetAutoSave]) {
                if(pet_record(app->db, raw, timestamp())) {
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
        update_scan_led(app);
        if(app->scanner_status.state == PetScannerError) {
            stop_worker(app);
            pet_scan_cancel(&app->scan);
            char error[224];
            snprintf(error, sizeof(error), "Scanner error: %s\nNo fallback was used. Select Firmware in Settings for compatibility mode.",
                app->scanner_status.error);
            show_message(app, error, PageHome);
            return;
        }
    }
    if(app->scan.state == PetScanning && app->scanner_status.state == PetScannerTimedOut) {
        pet_scan_cancel(&app->scan);
        stop_worker(app);
        app->scan_cancelled = false;
        show_message(app, "30-second attempt ended. No validated FDX-B read. This does not mean no chip exists. Reposition and scan again.", PageHome);
        return;
    }
    if(pet_scan_resume_due(&app->scan, now)) { start_scan(app, false); return; }
    if(app->page == PageScan) {
        with_view_model(app->scan_view, ScanModel * model, {
            model->seconds = (uint32_t)(now - app->scan.started) / 1000;
            model->requested_hz = app->scanner_status.requested_hz;
            ++model->frame;
        }, true);
    }
}

static const ProtocolBase* find_fdxb_protocol(const ProtocolBase* const* table, size_t count) {
    /* Enum positions can change without an API-major bump. Search supported tables by name. */
    for(size_t i = 0; i < count; ++i) {
        const ProtocolBase* protocol = table[i];
        if(protocol && strcmp(protocol->name, "FDX-B") == 0 &&
           protocol->data_size == PET_RAW_SIZE && protocol->validate_count &&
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
    /* Borrow the firmware descriptor. Dictionary-local protocol 0 is FDX-B only. */
    const ProtocolBase* protocols[] = { find_fdxb_protocol(lfrfid_protocols, LFRFIDProtocolMax) };
    app->dict = protocols[0] ? protocol_dict_alloc(protocols, 1) : NULL;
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
    load_database(app); load_scanner_settings(app); show_home(app);
    view_dispatcher_run(app->dispatcher);
    pet_scan_cancel(&app->scan); stop_worker(app);
    for(unsigned i = 0; i < ViewCount; ++i) view_dispatcher_remove_view(app->dispatcher, i);
    view_dispatcher_free(app->dispatcher);
    view_free(app->scan_view); submenu_free(app->menu); widget_free(app->widget);
    variable_item_list_free(app->settings); text_input_free(app->input); text_box_free(app->text);
    pet_scanner_free(app->worker);
    if(app->dict) protocol_dict_free(app->dict);
    furi_string_free(app->content);
    /* Drain bounded result sequences and scan-blink cleanup before closing the record. */
    notification_message_block(app->notifications, &sequence_empty);
    furi_record_close(RECORD_NOTIFICATION); furi_record_close(RECORD_STORAGE); furi_record_close(RECORD_GUI);
    free(app->db); free(app);
    return 0;
}
