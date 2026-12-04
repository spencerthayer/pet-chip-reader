#!/usr/bin/env python3
"""Execute production settings and scan-LED helpers against SDK service models."""
import os
from pathlib import Path
import re
import subprocess
import tempfile


def run():
    root = Path(__file__).resolve().parents[1]
    source = (root / "src/pet_chip_reader.c").read_text()

    def function(name):
        match = re.search(r"static (?:void|bool|const ProtocolBase\*) " + name + r"\([^;]*?\) \{", source)
        assert match, name
        start = source.index("{", match.start())
        depth = 1
        end = start + 1
        while depth:
            depth += (source[end] == "{") - (source[end] == "}")
            end += 1
        return source[match.start():end]

    callbacks = "\n".join(function(name) for name in (
        "setting_changed", "settings_enter", "show_settings", "show_advanced", "find_protocol",
        "stop_scan_led", "update_scan_led", "stop_worker", "notify_result", "start_scan", "show_initial",
        "save_scan_diagnostics", "persist_diagnostics", "export_diagnostics"))
    labels = re.search(r"static const char\* setting_names\[PET_SETTINGS_COUNT\] = \{.*?\};", source, re.S).group()
    tone = "\n".join(re.findall(r"static (?:const )?Notification(?:Message|Sequence) \w+ = \{.*?\};", source, re.S))
    harness = r'''
#include "pet_core.h"
#include "rfid/firmware_target.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
enum { LFRFIDFeatureASK = 1 };
typedef struct { const char* name; size_t data_size; unsigned validate_count, features; } ProtocolBase;
enum {ScannerMode, ScannerDwell, ScannerDiagnostics, ScannerSettingCount};
enum {PetScannerFirmware, PetScannerNativeFDXB, PetScannerNativeStandard, PetScannerAutomatic, PetScannerAutoDetect};
enum {PageSettings, PageAdvanced, ViewSettings, EventSettingBase=400, EventScannerSettingBase=500,
      EventDiagnostics=600, EventDiagnosticExport, EventExport, EventClear, EventAdvanced, EventManualScan, EventResetLearning, EventStartup,
      EventPinCapture};
#define COUNT_OF(x) (sizeof(x)/sizeof((x)[0]))
enum {NotificationMessageTypeSoundOn=1, NotificationMessageTypeSoundOff, NotificationMessageTypeVibro, NotificationMessageTypeDelay,
      NotificationMessageTypeLedRed, NotificationMessageTypeLedGreen, NotificationMessageTypeLedBlue};
typedef struct { int type; union { struct { float frequency,volume; } sound; struct { unsigned length; } delay; struct { unsigned value; } led; } data; } NotificationMessage;
typedef const NotificationMessage* NotificationSequence[16];
static const NotificationMessage message_note_c5={.type=1}, message_note_e5={.type=1}, message_note_g5={.type=1},
    message_delay_100={.type=4,.data.delay.length=100}, message_delay_25={.type=4,.data.delay.length=25},
    message_delay_10={.type=4,.data.delay.length=10},
    message_delay_250={.type=4,.data.delay.length=250}, message_sound_off={.type=2},
    message_vibro_on={.type=3}, message_vibro_off={.type=3};
static const NotificationMessage message_blue_0={0}, message_red_0={0}, message_green_0={0};
static const NotificationMessage message_do_not_reset={0};
static const NotificationSequence sequence_blink_stop={0}, sequence_blink_green_100={0};
static uint32_t test_now;
static uint32_t now_ms(void) { return test_now; }
enum {PetScannerIdle,PetScannerStarting,PetScannerReading,PetScannerSwitching,PetScannerDetected,
      PetScannerTimedOut,PetScannerStopped,PetScannerError};
typedef struct {
    unsigned state;
    uint32_t requested_hz, acquisition_events;
    bool signal_sensed, frame_sensed;
    bool cleanup_complete;
    uint32_t validated_detections;
} PetScannerStatus;
typedef struct { PetScannerStatus status; unsigned stops; } PetScanner;
static const NotificationSequence* notifications[128];
static unsigned notification_count;
static PetScanner* notification_worker;
static void notification_message(void* service,const NotificationSequence* sequence) {
    (void)service;
    assert(notification_count<128);
    if(sequence==&sequence_blink_green_100) assert(notification_worker->status.state==PetScannerStopped);
    notifications[notification_count++]=sequence;
}
static void pet_scanner_get_status(PetScanner* worker,PetScannerStatus* status) { *status=worker->status; }
static void pet_scanner_stop(PetScanner* worker) {
    ++worker->stops; worker->status.state=PetScannerStopped;
    worker->status.signal_sensed=false; worker->status.frame_sensed=false;
}
typedef struct VariableItem VariableItem;
struct VariableItem { uint8_t value, count; void* context; void (*changed)(VariableItem*); const char* text; };
typedef struct { VariableItem* items; unsigned count, selected; void (*enter)(void*,uint32_t); void* context; } VariableItemList;
typedef struct { char text[128]; } FuriString;
static FuriString* furi_string_alloc(void) { return calloc(1,sizeof(FuriString)); }
static void furi_string_free(FuriString* string) { free(string); }
typedef struct { VariableItemList* settings; VariableItem* startup_item; VariableItem* setting_items[PET_SETTINGS_COUNT];
    VariableItem* scanner_items[ScannerSettingCount]; PetDatabase* db;
    PetScannerSettings scanner_settings; void* dispatcher; int page; uint32_t event;
    void* notifications; const NotificationSequence* scan_led; uint32_t scan_led_hz;
    bool frame_feedback_active; uint32_t frame_feedback_ms;
    PetScanner* worker; PetScannerStatus scanner_status; bool scan_cancelled;
    bool scan_attempted,scan_diagnostics,diagnostics_saved,read_diagnostics_saved;
    FuriString* content; } PetApp;
static unsigned diagnostic_writes[2], fail_diagnostic_writes;
static char saved_reports[2][128];
static const char* shown_message;
static bool save_diagnostic_file(PetApp* app,bool last_read) {
    ++diagnostic_writes[last_read];
    if(fail_diagnostic_writes) { --fail_diagnostic_writes; return false; }
    strcpy(saved_reports[last_read],app->content->text); return true;
}
static void render_diagnostics(PetApp* app) {
    snprintf(app->content->text,sizeof(app->content->text),"state=%u detections=%u",
        app->scanner_status.state,app->scanner_status.validated_detections);
}
static void show_message(PetApp* app,const char* message,int page) { (void)app; (void)page; shown_message=message; }
static void persist_diagnostics(PetApp* app);
#define FURI_LOG_W(...) ((void)0)
static void send_event(void* context, uint32_t event) { ((PetApp*)context)->event=event; }
static void* variable_item_get_context(VariableItem* item) { return item->context; }
static uint8_t variable_item_get_current_value_index(VariableItem* item) { return item->value; }
static void variable_item_set_current_value_index(VariableItem* item,uint8_t value) { assert(value<item->count); item->value=value; }
static void variable_item_set_current_value_text(VariableItem* item,const char* text) { item->text=text; }
static void variable_item_list_reset(VariableItemList* list) { free(list->items); list->items=NULL; list->count=0; }
static VariableItem* variable_item_list_get(VariableItemList* list,uint8_t i) { assert(i<list->count); return &list->items[i]; }
static void variable_item_list_set_selected_item(VariableItemList* list,uint8_t i) { assert(i<list->count); list->selected=i; }
static VariableItem* variable_item_list_add(VariableItemList* list,const char* label,uint8_t count,void (*changed)(VariableItem*),void* context) {
    (void)label;
    /* Always relocate while the previous allocation is live, as array growth can. */
    VariableItem* next=calloc(list->count+1,sizeof(*next)); assert(next);
    if(list->count) memcpy(next,list->items,list->count*sizeof(*next));
    free(list->items); list->items=next;
    VariableItem* item=&next[list->count++]; item->count=count; item->changed=changed; item->context=context; return item;
}
static void variable_item_list_set_enter_callback(VariableItemList* list,void (*enter)(void*,uint32_t),void* context) { list->enter=enter; list->context=context; }
static void view_dispatcher_switch_to_view(void* dispatcher,int view) { (void)dispatcher; (void)view; }
static unsigned requested_mode, starts; static bool requested_manual;
static void start_scan_mode(PetApp* app,bool manual,int mode) {
    (void)app; requested_mode=mode; requested_manual=manual; ++starts;
}
static unsigned home_shown;
static void show_home(PetApp* app) { (void)app; ++home_shown; }
static void signal_meter_stop(PetApp* app) { (void)app; }
static void backlight_hold(PetApp* app, bool hold) { (void)app; (void)hold; }
'''
    tests = r'''
int main(void) {
    const ProtocolBase fdx_a={"FDX-A",PET_FDXA_SIZE,3,LFRFIDFeatureASK}, fdxb={"FDX-B",PET_RAW_SIZE,3,LFRFIDFeatureASK};
    const ProtocolBase invalid={"FDX-B",5,3,LFRFIDFeatureASK}, other={"Other",PET_RAW_SIZE,3,LFRFIDFeatureASK};
    const ProtocolBase unvalidated_a={"FDX-A",PET_FDXA_SIZE,0,LFRFIDFeatureASK}, psk_a={"FDX-A",PET_FDXA_SIZE,3,2};
    const ProtocolBase* release[]={&other,&fdx_a,&fdxb};
    const ProtocolBase* development[]={&other,&invalid,&fdx_a,&fdxb};
    const ProtocolBase* unusable_a[]={&unvalidated_a,&psk_a,&fdxb};
    assert(find_protocol(release,3,"FDX-B",PET_RAW_SIZE)==&fdxb);
    assert(find_protocol(development,4,"FDX-B",PET_RAW_SIZE)==&fdxb);
    assert(find_protocol(development,3,"FDX-B",PET_RAW_SIZE)==NULL);
    assert(find_protocol(release,0,"FDX-B",PET_RAW_SIZE)==NULL);
    assert(find_protocol(release,3,"FDX-A",PET_FDXA_SIZE)==&fdx_a);
    assert(find_protocol(release,3,"FDX-A",PET_RAW_SIZE)==NULL);
    assert(find_protocol(unusable_a,3,"FDX-A",PET_FDXA_SIZE)==NULL);
    PetDatabase* db=malloc(sizeof(*db)); assert(db); pet_database_init(db);
    VariableItemList list={0}; PetApp app={.settings=&list,.db=db};
    pet_scanner_settings_init(&app.scanner_settings);
    for(unsigned mode=0;mode<=4;++mode) {
        app.scanner_settings.mode=mode;
        start_scan(&app,true); assert(requested_mode==PetScannerFirmware && requested_manual);
        start_scan(&app,false); assert(requested_mode==PetScannerFirmware && !requested_manual);
    }
    assert(starts==10); /* Saved 1.2 strategies cannot override the normal/restored reader. */
    app.scanner_settings.scan_on_launch=true; show_initial(&app);
    assert(starts==11 && requested_mode==PetScannerFirmware && requested_manual && !home_shown);
    app.scanner_settings.scan_on_launch=false; show_initial(&app);
    assert(starts==11 && home_shown==1);
    for(unsigned rebuild=0;rebuild<4;++rebuild) {
        list.selected=12; show_settings(&app); assert(list.selected==0);
        for(unsigned i=0;i<=PET_SETTINGS_COUNT;++i) {
            VariableItem* item=variable_item_list_get(&list,i);
            uint32_t expected=i==PET_SETTINGS_COUNT ? EventStartup : EventSettingBase+i;
            for(unsigned value=0;value<item->count;++value) {
                variable_item_set_current_value_index(item,value); app.event=0; item->changed(item);
                assert(app.event==expected);
                if(i<PET_SETTINGS_COUNT) assert(!strcmp(item->text,value ? "On" : "Off"));
            }
            uint8_t previous=item->value; app.event=0; list.enter(list.context,i);
            assert(item->value==(previous+1)%item->count && app.event==expected);
        }
        const uint32_t actions[]={EventAdvanced,EventExport,EventClear};
        for(unsigned i=0;i<3;++i) { app.event=0; list.enter(list.context,PET_SETTINGS_COUNT+1+i); assert(app.event==actions[i]); }
        for(unsigned mode=0;mode<=4;++mode) {
            list.selected=10; app.scanner_settings.mode=mode; show_advanced(&app);
            assert(list.selected==0 && list.selected<list.count); /* Reset doesn't reset SDK viewport. */
            if(mode==PetScannerFirmware)
                assert(!strcmp(variable_item_list_get(&list,ScannerMode)->text,PET_FIRMWARE_STRATEGY_NAME));
            for(unsigned i=0;i<ScannerSettingCount;++i) {
                VariableItem* item=variable_item_list_get(&list,i);
                uint32_t expected=EventScannerSettingBase+i;
                for(unsigned value=0;value<item->count;++value) {
                    variable_item_set_current_value_index(item,value); app.event=0; item->changed(item);
                    assert(app.event==expected);
                }
                uint8_t previous=item->value; app.event=0; list.enter(list.context,i);
                assert(item->value==(previous+1)%item->count && app.event==expected);
            }
            const uint32_t advanced[]={EventManualScan,EventDiagnostics,EventDiagnosticExport,EventResetLearning,EventPinCapture};
            for(unsigned i=0;i<5;++i) { app.event=0; list.enter(list.context,ScannerSettingCount+i); assert(app.event==advanced[i]); }
        }
    }
    PetScanner worker={.status={.state=PetScannerReading,.requested_hz=134200}};
    app.worker=&worker; notification_worker=&worker; app.scanner_status=worker.status;
    db->settings[PetLed]=0; db->settings[PetVibration]=0; db->settings[PetSound]=0;
    update_scan_led(&app);
    app.scanner_status.signal_sensed=true; update_scan_led(&app);
    app.scanner_status.frame_sensed=true; update_scan_led(&app);
    stop_worker(&app); notify_result(&app);
    assert(notification_count==0 && !app.scan_led);

    db->settings[PetLed]=1;
    worker.status=(PetScannerStatus){.state=PetScannerStarting,.requested_hz=134200};
    app.scanner_status=worker.status; update_scan_led(&app);
    assert(notification_count==1 && notifications[0]==&scan_blue_solid);
    app.scanner_status.state=PetScannerReading;
    app.scanner_status.acquisition_events=10000;
    for(unsigned i=0;i<10;++i) update_scan_led(&app);
    assert(notification_count==1); /* Captured edges alone do not qualify a signal. */
    app.scanner_status.signal_sensed=true; update_scan_led(&app);
    assert(notification_count==2 && notifications[1]==&scan_white_solid);
    app.scanner_status.frame_sensed=true; update_scan_led(&app);
    assert(notification_count==5 && notifications[2]==&sequence_blink_stop &&
           notifications[3]==&scan_lights_off && notifications[4]==&scan_orange);
    app.scanner_status.signal_sensed=false;
    for(unsigned i=0;i<10;++i) update_scan_led(&app);
    assert(notification_count==5); /* No queue flooding inside the 300ms pulse interval. */
    app.scanner_status.frame_sensed=false; update_scan_led(&app);
    assert(notification_count==8 && notifications[5]==&sequence_blink_stop &&
           notifications[6]==&scan_lights_off && notifications[7]==&scan_blue_solid);

    app.scanner_status.requested_hz=125000; update_scan_led(&app);
    assert(notification_count==11 && notifications[8]==&sequence_blink_stop &&
           notifications[9]==&scan_lights_off && notifications[10]==&scan_blue_solid);
    app.scanner_status.state=PetScannerSwitching; update_scan_led(&app);
    assert(notification_count==13 && notifications[11]==&sequence_blink_stop &&
           notifications[12]==&scan_lights_off);
    update_scan_led(&app); assert(notification_count==13);

    const unsigned terminal_states[]={PetScannerIdle,PetScannerDetected,PetScannerTimedOut,
        PetScannerStopped,PetScannerError};
    for(unsigned i=0;i<sizeof(terminal_states)/sizeof(terminal_states[0]);++i) {
        app.scanner_status=(PetScannerStatus){.state=PetScannerReading};
        update_scan_led(&app);
        unsigned before=notification_count;
        app.scanner_status.state=terminal_states[i]; update_scan_led(&app);
        assert(notification_count==before+2 && notifications[before]==&sequence_blink_stop &&
               notifications[before+1]==&scan_lights_off);
        update_scan_led(&app); assert(notification_count==before+2);
    }
    app.scanner_status.state=PetScannerReading; update_scan_led(&app);
    unsigned before=notification_count;
    db->settings[PetLed]=0; update_scan_led(&app);
    assert(notification_count==before+2 && notifications[before]==&sequence_blink_stop &&
           notifications[before+1]==&scan_lights_off);
    update_scan_led(&app); notify_result(&app); assert(notification_count==before+2);

    db->settings[PetLed]=1;
    worker.status.state=PetScannerReading; app.scanner_status=worker.status;
    update_scan_led(&app); before=notification_count;
    stop_worker(&app);
    assert(notification_count==before+2 && notifications[before]==&sequence_blink_stop &&
           notifications[before+1]==&scan_lights_off);
    assert(!app.scan_led && app.scan_cancelled && worker.status.state==PetScannerStopped);
    stop_worker(&app); assert(notification_count==before+2);
    before=notification_count; notify_result(&app);
    assert(notification_count==before+1 && notifications[before]==&sequence_blink_green_100);
    notification_count=0;
    db->settings[PetLed]=false; db->settings[PetSound]=true; db->settings[PetVibration]=true;
    app.scanner_status=(PetScannerStatus){.state=PetScannerReading,.signal_sensed=true};
    test_now=UINT32_MAX-99u; update_scan_led(&app);
    assert(notification_count==0); /* Raw noise never beeps or vibrates. */
    app.scanner_status.frame_sensed=true; update_scan_led(&app);
    assert(notification_count==1 && notifications[0]==&frame_tone);
    test_now+=299; update_scan_led(&app); assert(notification_count==1);
    test_now+=1; update_scan_led(&app); assert(notification_count==2); /* Wrap-safe rapid cadence. */
    app.scanner_status.frame_sensed=false; update_scan_led(&app);
    test_now+=3000; update_scan_led(&app); assert(notification_count==2);
    db->settings[PetSound]=false; app.scanner_status.frame_sensed=true; update_scan_led(&app);
    assert(notification_count==2); /* Sound Off works independently of LEDs. */
    assert(frame_chirp.data.sound.volume==0.5f && frame_tone[2]==&message_sound_off);
    assert(signal_click_on.data.sound.volume==0.0f && signal_click[1]==&message_delay_10 &&
           signal_click[2]==&message_sound_off);
    assert(orange_red.data.led.value==255 && orange_green.data.led.value<100);
    db->settings[PetSound]=true;
    for(unsigned i=0;i<sizeof(terminal_states)/sizeof(terminal_states[0]);++i) {
        app.scanner_status=(PetScannerStatus){.state=terminal_states[i],.frame_sensed=true};
        test_now+=300; update_scan_led(&app);
        assert(notification_count==2 && !app.frame_feedback_active);
    }
    notification_count=0; db->settings[PetVibration]=true; db->settings[PetLed]=true;
    notify_result(&app);
    assert(notification_count==3 && notifications[0]==&result_haptic &&
           notifications[1]==&sequence_blink_green_100 && notifications[2]==&result_tone);
    assert(result_haptic[1]->data.delay.length==250 && result_haptic[2]==&message_vibro_off);
    assert(result_tone[0]==&message_note_c5 && result_tone[2]==&message_note_e5 &&
           result_tone[4]==&message_note_g5 && result_tone[6]==&message_sound_off && !result_tone[7]);
    FuriString displayed={.text="visible text stays alive"};
    app.content=&displayed;
    app.scan_attempted=true; app.scan_diagnostics=true;
    app.scanner_status=(PetScannerStatus){.state=PetScannerReading};
    persist_diagnostics(&app);
    assert(diagnostic_writes[0]==0 && diagnostic_writes[1]==0);
    app.scanner_status=(PetScannerStatus){.state=PetScannerDetected,.cleanup_complete=true,.validated_detections=1};
    app.scan_diagnostics=false; persist_diagnostics(&app);
    assert(diagnostic_writes[0]==0 && diagnostic_writes[1]==0);
    app.scan_diagnostics=true; persist_diagnostics(&app);
    assert(app.content==&displayed && !strcmp(displayed.text,"visible text stays alive"));
    assert(diagnostic_writes[0]==1 && diagnostic_writes[1]==1);
    assert(strstr(saved_reports[1],"detections=1"));
    persist_diagnostics(&app);
    assert(diagnostic_writes[0]==1 && diagnostic_writes[1]==1);
    app.diagnostics_saved=false; app.read_diagnostics_saved=false;
    app.scanner_status=(PetScannerStatus){.state=PetScannerStopped,.cleanup_complete=true};
    persist_diagnostics(&app);
    assert(diagnostic_writes[0]==2 && diagnostic_writes[1]==1);
    assert(strstr(saved_reports[0],"detections=0") && strstr(saved_reports[1],"detections=1"));
    app.scan_attempted=false; export_diagnostics(&app);
    assert(strstr(shown_message,"No scan") && diagnostic_writes[0]==2 && diagnostic_writes[1]==1);
    app.scan_attempted=true; app.diagnostics_saved=false;
    app.scanner_status=(PetScannerStatus){.state=PetScannerDetected,.cleanup_complete=true,.validated_detections=1};
    fail_diagnostic_writes=1; persist_diagnostics(&app);
    assert(!app.read_diagnostics_saved && app.diagnostics_saved);
    unsigned latest_writes=diagnostic_writes[0];
    persist_diagnostics(&app);
    assert(app.read_diagnostics_saved && diagnostic_writes[0]==latest_writes);
    puts("diagnostics: terminal persistence, opt-out, successful-read retention, empty-export protection and write retry passed");
    variable_item_list_reset(&list); free(db);
    puts("settings: normal/advanced toggles and relocated lists; feedback: noise stays silent, validated notifications and LED cleanup passed");
}
'''
    with tempfile.TemporaryDirectory(prefix="pet-settings-") as directory:
        path = Path(directory)
        (path / "settings.c").write_text(harness + labels + tone + callbacks + tests)
        for defines in ([], ["-DPET_FIRMWARE_UNLEASHED"]):
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g",
                            *defines, "-I", str(root / "src"), str(root / "src/pet_core.c"),
                            str(path / "settings.c"), "-o", str(path / "settings")], check=True)
            subprocess.run([str(path / "settings")], check=True)


if __name__ == "__main__":
    run()
