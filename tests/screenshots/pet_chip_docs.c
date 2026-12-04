/* Documentation-only fixture. Never install as the production application. */
#define PET_DIR EXT_PATH("apps_data/pet_chip_reader_screenshots")
#define PET_DOCUMENTATION_BUILD
#include "../../src/pet_chip_reader.c"

static void documentation_scan(PetApp* app) {
    pet_scan_cancel(&app->scan);
    app->page = PageScan;
    with_view_model(app->scan_view, ScanModel * model, {
        memset(model, 0, sizeof(*model));
    }, true);
    view_dispatcher_switch_to_view(app->dispatcher, ViewScan);
}

static bool documentation_event(void* context, uint32_t event) {
    if(event == EventScan || event == EventManualScan) {
        documentation_scan(context);
        return true;
    }
    return custom_callback(context, event);
}

static bool documentation_back(void* context) {
    PetApp* app = context;
    view_dispatcher_stop(app->dispatcher);
    return true;
}

static void documentation_tick(void* context) {
    UNUSED(context);
}

void pet_documentation_ready(void* context, void* argument) {
    PetApp* app = context;
    (void)show_initial;
    const char* screen = argument ? argument : "home";
    /* Same payload encoding as tests/test_pet_core.c make_tag(985, 123).
       This is not a decoder callback, validated RF read, or learned success. */
    PetChip chip = {.protocol = PetProtocolFdxB};
    const uint64_t fields[] = {123, 985, 1};
    const unsigned starts[] = {0, 38, 63};
    const unsigned counts[] = {38, 10, 1};
    for(unsigned field = 0; field < 3; ++field) {
        for(unsigned i = 0; i < counts[field]; ++i) {
            unsigned bit = starts[field] + i;
            chip.raw[bit / 8] |= ((fields[field] >> i) & 1u) << (7 - bit % 8);
        }
    }
    pet_database_init(app->db);
    pet_scanner_settings_init(&app->scanner_settings);
    pet_learning_init(&app->learning);
    app->storage_locked = false;
    app->scanner_settings_locked = false;
    app->learning_locked = false;
    /* Fixed synthetic RTC timestamp: 2026-01-02 12:00:00 UTC. No RTC writes. */
    pet_record(app->db, &chip, 1767355200u);
    app->profile = 0;
    snprintf(app->db->profiles[0].name, PET_NAME_SIZE, "Milo");
    snprintf(app->db->profiles[0].notes, PET_NOTES_SIZE, "Demo profile");
    pet_tag_parse(&app->tag, &chip);
    app->detection_saved = true;
    app->detection_recorded = true;
    app->scan_attempted = false;
    pet_scan_cancel(&app->scan);
    snprintf(app->status, sizeof(app->status), "Documentation fixture. No RF read.");
    /* Keep navigation and real widgets, but never start RF or scan notifications. */
    view_dispatcher_set_custom_event_callback(app->dispatcher, documentation_event);
    view_dispatcher_set_tick_event_callback(app->dispatcher, documentation_tick, 100);
    view_dispatcher_set_navigation_event_callback(app->dispatcher, documentation_back);
    if(!strcmp(screen, "scan")) documentation_scan(app);
    else if(!strcmp(screen, "result")) show_result(app);
    else if(!strcmp(screen, "actions")) show_actions(app);
    else if(!strcmp(screen, "saved-pets")) show_profiles(app);
    else if(!strcmp(screen, "profile")) show_profile(app);
    else if(!strcmp(screen, "profile-actions")) show_profile_actions(app);
    else if(!strcmp(screen, "history")) show_history(app);
    else if(!strcmp(screen, "details")) show_details(app, PageProfile);
    else if(!strcmp(screen, "lookup")) {
        app->page = PageProfile;
        documentation_event(app, EventLookup);
    } else if(!strcmp(screen, "settings")) {
        show_settings(app);
        variable_item_list_set_selected_item(app->settings, PET_SETTINGS_COUNT);
    } else if(!strcmp(screen, "advanced")) show_advanced(app);
    else if(!strcmp(screen, "diagnostics")) {
        render_diagnostics(app);
        show_text(app, PageDiagnostics, PageAdvanced);
    } else if(!strcmp(screen, "export")) go_back(app, PageExport);
    else if(!strcmp(screen, "edit-name")) documentation_event(app, EventName);
    else if(!strcmp(screen, "edit-notes")) documentation_event(app, EventNotes);
    else if(!strcmp(screen, "confirm-delete")) show_confirm(app, true);
    else if(!strcmp(screen, "confirm-clear")) show_confirm(app, false);
    else if(!strcmp(screen, "confirm-reset")) documentation_event(app, EventResetLearning);
    else if(!strcmp(screen, "help")) documentation_event(app, EventHelp);
    else show_home(app);
}
