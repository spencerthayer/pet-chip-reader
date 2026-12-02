# Architecture and local data

## Firmware boundary

`src/pet_chip_reader.c` is a native C external application. It uses the public GUI, storage and notification services. The firmware supplies the RF worker and FDX-B decoder. The app borrows `lfrfid_protocols[LFRFIDProtocolFDXB]` into a one-protocol `ProtocolDict`; its dictionary-local protocol index is zero.

```text
LF antenna -> firmware ASKOnly worker -> firmware FDX-B validation
                                                |
                                    result callback / queue
                                                |
                  GUI dispatcher tick -> stop and join worker
                                                |
                         dictionary bytes + firmware rendering
                                                |
                 result / profile / history / SD / notifications
```

The worker callback only queues a validated completion. GUI state and SD writes stay in the dispatcher thread. Cancel, restart and exit stop the mode, join the worker thread and discard pending messages before worker disposal. A restart allocates a fresh worker. This avoids using the asynchronous stop request as proof that the old worker has stopped.

`src/pet_core.c` contains firmware-independent identifier parsing, profile/history rules, the versioned data codec, exports and scan lifecycle policy. It does not decode RF. The app uses that same code on the device; host tests do not substitute another implementation.

## Scan behavior

Continuous scanning is the default. Turning it off enables a 30-second attempt, with an explicit no-result message. Auto resume is separately configurable and defaults off. When enabled, the result remains for three seconds, then scanning resumes unless Actions or Back interrupts it.

Duplicate suppression compares the last chip identity, not its temperature or extra bytes. Automatic rescans suppress repeated alerts/records for that same identity. Manual Restart clears that suppression so a deliberate rescan can record again. Animation communicates activity only, never signal strength or distance.

## Storage format and limits

The app stores settings, profiles and history together in `/ext/apps_data/pet_chip_reader/pets.bin`. The binary codec has a format/version header, bounded counts, explicit field encoding and CRC32. It is not an encrypted database. A profile is identified by its chip identity; the most recent eleven decoded bytes are retained.

| Item | Limit / semantics |
| --- | --- |
| Profiles | 48. Capacity refusal is visible; existing profiles are not silently evicted. |
| Pet name | 32 characters plus terminator. |
| Notes | 96 characters plus terminator. |
| Scan history | Latest 128 saved scans. Oldest scan rolls off at capacity. |
| First/last seen | Device RTC timestamps; unknown values remain zero/explicitly unknown. |
| Settings | Ten boolean options, saved with the database. |

Auto-save defaults on. With auto-save off, a detection is not recorded until Save / open pet profile. First/last seen describe saved observations, not the chip's creation date. Incorrect device time produces incorrect dates; set the Flipper clock before scanning.

Writes go to `pets.tmp`, are synced and closed, then replace `pets.bin` through `pets.bak`. The previous complete database remains recoverable when the primary is missing. A present but corrupt/unreadable primary is preserved and locks database writes rather than silently falling back or overwriting it. No SD card leaves scanning available; changes can exist in RAM and are not durable until a save succeeds. Exit does not turn an unsuccessful write into a saved record.

For corruption recovery, close the app, copy `pets.bin`, `pets.bak` and `pets.tmp` to a computer first, and keep that backup untouched. Remove or rename the unreadable primary on the card only after backup. The app can load a valid backup when no primary exists. If neither copy is valid, preserve them off-card and start a new database by removing the unreadable copies. This is manual recovery, not guaranteed recovery from every power-loss scenario.

Profile deletion removes that profile and its scan history only after UI confirmation and a successful database save. Clear scan history retains profiles. Failure to save deletion retains the in-memory original records. Backups and earlier exports can still contain deleted data; deletion is not secure erasure.

## Exports and privacy

Settings > Export history offers CSV and JSON. Files are written to `export.csv` or `export.json` in the app data directory through `export.tmp` and a shared `export.bak`; each format replaces its earlier export using the same recoverable replacement policy as the database. They include local profile information and saved scan observations. IDs and raw bytes are strings. Dates are RTC epoch seconds; zero means unknown. CSV quoting and JSON escaping retain commas, quotes and newlines in names/notes.

Exports, backups and the SD database can reveal names, notes and persistent animal identifiers. There is no cloud sync, network client or owner lookup. Lookup displays only the static AAHA landing page for manual use on another device. Sharing an export is a separate action outside this app.

## Host verification

```sh
python3 tests/run_tests.py
python3 scripts/build.py
```

The tests compile and exercise the actual portable core with sanitizers, and parse the generated CSV/JSON independently. Their scope includes identifier boundaries, profile identity/dates/capacity, truncation/corruption rejection, exports, duplicate suppression, timeout, cancellation and automatic resume. Firmware compilation checks the app's imports against the selected SDK. Neither establishes device UI behavior, SD fault behavior or RF performance. See the [hardware checklist](hardware_validation.md).
