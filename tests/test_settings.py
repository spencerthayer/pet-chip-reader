#!/usr/bin/env python3
"""Execute the app's actual settings callbacks against a relocating SDK-list model."""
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

    callbacks = "\n".join(function(name) for name in ("setting_changed", "settings_enter", "show_settings", "find_fdxb_protocol"))
    labels = re.search(r"static const char\* setting_names\[PET_SETTINGS_COUNT\] = \{.*?\};", source, re.S).group()
    harness = r'''
#include "pet_core.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
enum { LFRFIDFeatureASK = 1 };
typedef struct { const char* name; size_t data_size; unsigned validate_count, features; } ProtocolBase;
enum {ScannerBackend, ScannerCarrier, ScannerAutomatic, ScannerDwell, ScannerDiagnostics, ScannerSettingCount};
enum {PetScannerFirmware, PetScannerNativeFDXB, PetScannerNativeStandard, PetScannerAutomatic};
enum {PageSettings, ViewSettings, EventSettingBase=400, EventScannerSettingBase=500,
      EventDiagnostics=600, EventDiagnosticExport, EventExport, EventClear};
typedef struct VariableItem VariableItem;
struct VariableItem { uint8_t value, count; void* context; void (*changed)(VariableItem*); const char* text; };
typedef struct { VariableItem* items; unsigned count; void (*enter)(void*,uint32_t); void* context; } VariableItemList;
typedef struct { VariableItemList* settings; VariableItem* setting_items[PET_SETTINGS_COUNT];
    VariableItem* scanner_items[ScannerSettingCount]; PetDatabase* db;
    PetScannerSettings scanner_settings; void* dispatcher; int page; uint32_t event; } PetApp;
static void send_event(void* context, uint32_t event) { ((PetApp*)context)->event=event; }
static void* variable_item_get_context(VariableItem* item) { return item->context; }
static uint8_t variable_item_get_current_value_index(VariableItem* item) { return item->value; }
static void variable_item_set_current_value_index(VariableItem* item,uint8_t value) { assert(value<item->count); item->value=value; }
static void variable_item_set_current_value_text(VariableItem* item,const char* text) { item->text=text; }
static void variable_item_list_reset(VariableItemList* list) { free(list->items); list->items=NULL; list->count=0; }
static VariableItem* variable_item_list_get(VariableItemList* list,uint8_t i) { assert(i<list->count); return &list->items[i]; }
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
'''
    tests = r'''
int main(void) {
    const ProtocolBase fdx_a={"FDX-A",5,0,LFRFIDFeatureASK}, fdxb={"FDX-B",PET_RAW_SIZE,3,LFRFIDFeatureASK};
    const ProtocolBase invalid={"FDX-B",5,3,LFRFIDFeatureASK}, other={"Other",PET_RAW_SIZE,3,LFRFIDFeatureASK};
    const ProtocolBase* release[]={&other,&fdx_a,&fdxb};
    const ProtocolBase* development[]={&other,&invalid,&fdx_a,&fdxb};
    assert(find_fdxb_protocol(release,3)==&fdxb);
    assert(find_fdxb_protocol(development,4)==&fdxb);
    assert(find_fdxb_protocol(development,3)==NULL);
    assert(find_fdxb_protocol(release,0)==NULL);
    PetDatabase* db=malloc(sizeof(*db)); assert(db); pet_database_init(db);
    VariableItemList list={0}; PetApp app={.settings=&list,.db=db};
    pet_scanner_settings_init(&app.scanner_settings);
    for(unsigned rebuild=0;rebuild<4;++rebuild) {
        show_settings(&app);
        for(unsigned i=0;i<PET_SETTINGS_COUNT+ScannerSettingCount;++i) {
            VariableItem* item=variable_item_list_get(&list,i);
            uint32_t expected=i<PET_SETTINGS_COUNT ? EventSettingBase+i : EventScannerSettingBase+i-PET_SETTINGS_COUNT;
            for(unsigned value=0;value<item->count;++value) {
                variable_item_set_current_value_index(item,value); app.event=0; item->changed(item);
                assert(app.event==expected);
                if(i<PET_SETTINGS_COUNT) assert(!strcmp(item->text,value ? "On" : "Off"));
            }
            uint8_t previous=item->value; app.event=0; list.enter(list.context,i);
            assert(item->value==(previous+1)%item->count && app.event==expected);
        }
        const uint32_t actions[]={EventDiagnostics,EventDiagnosticExport,EventExport,EventClear};
        for(unsigned i=0;i<4;++i) { app.event=0; list.enter(list.context,PET_SETTINGS_COUNT+ScannerSettingCount+i); assert(app.event==actions[i]); }
    }
    variable_item_list_reset(&list); free(db);
    puts("settings: all toggle values, OK cycling, action rows and relocated/rebuilt lists passed");
}
'''
    with tempfile.TemporaryDirectory(prefix="pet-settings-") as directory:
        path = Path(directory)
        (path / "settings.c").write_text(harness + labels + callbacks + tests)
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g",
                        "-I", str(root / "src"), str(root / "src/pet_core.c"),
                        str(path / "settings.c"), "-o", str(path / "settings")], check=True)
        subprocess.run([str(path / "settings")], check=True)


if __name__ == "__main__":
    run()
