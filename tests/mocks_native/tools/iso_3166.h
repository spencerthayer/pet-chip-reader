#pragma once
#include <furi.h>
typedef void Storage;
#define RECORD_STORAGE "storage"
bool iso_3166_get_full_name(Storage*, uint16_t, FuriString*);
bool iso_3166_get_two_letter(Storage*, uint16_t, FuriString*);
