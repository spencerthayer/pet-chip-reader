# Architecture and local data

## Firmware boundary

`src/pet_chip_reader.c` is a native C external application using public GUI, storage and notification services. `src/rfid/` contains the scanner backend boundary, application-owned carrier/acquisition worker and retained firmware worker. The app locates the exported firmware descriptors named `FDX-B` and `FDX-A`, verifies their data size/ASK/repeat metadata, and borrows them into one `ProtocolDict`: dictionary-local index zero is FDX-B and index one is FDX-A for both backends. FDX-B is required; without a compatible FDX-A descriptor the dictionary holds FDX-B only and Help says so. Numeric firmware protocol enum positions are not assumed stable across Momentum builds.

```text
                       PetScanner (one active backend)
                         /                       \
       firmware ASKOnly worker              native worker
         carrier 125 kHz               explicit carrier + capture
                         \                       /
                         firmware ProtocolDict
         FDX-B CRC/control-bit and FDX-A FSK/parity decoders
                    backend repeated-data validation
                                  |
                     result -> stop and join worker
                                  |
                 dictionary bytes + firmware rendering
                                  |
               result / profile / history / SD / notifications
```

No decoder is copied. Scan Pet uses the firmware ASKOnly125 worker continuously, without frequency switching or learned-order selection. Native/adaptive modes remain explicit Advanced tests. Both backends preserve decoder/repeated-frame validation and never run concurrently.

UI/SD operations stay on the dispatcher thread; acquisition and decoding run off the UI thread. Cancel, restart and exit stop and join before freeing callback context or reading final dictionary data. See [carrier control](carrier_control.md), [SDK capability report](sdk_exports.md) and [native worker evidence](native-worker-evidence.md) for ownership, buffering, timer calculations and limitations.

`src/pet_core.c` contains firmware-independent identifier parsing, profile/history rules, the versioned data codec, exports and scan lifecycle policy. It does not decode RF. The app uses that same code on the device; host tests do not substitute another implementation.

## Scan behavior

Continuous scanning is the default. Turning it off enables a 30-second attempt, with an explicit no-result message. Auto resume is separately configurable and defaults off. When enabled, the result remains for three seconds, then scanning resumes unless Actions or Back interrupts it.

Version1.4 starts a normal scan immediately after GUI/storage initialization when **Scan on launch** is On (the default). Back cancels to home rather than exiting. Turning the setting Off persists through the separate scanner configuration and opens home on subsequent launches. Hardware retesting of the cat with1.3/1.4 is deferred; startup/UI checks do not establish a restored physical read.

Duplicate suppression compares the last chip identity (protocol plus ID), not its temperature or extra bytes. Automatic rescans suppress repeated alerts/records for that same identity. Manual Restart clears that suppression so a deliberate rescan can record again. The scan icon's side lines and the `rel` percentage come from `relative_signal.c`: each 100 ms tick samples 512 points of the receive pin with cycle-counter times, counts crossings of the comparator level whose spacing fits FDX-B half-bit or bit timing, and smooths the score over 300 ms. FDX-A chips do not raise it. It is not RSSI or distance. The pin capture diagnostic shares the same sampler.

## Storage format and limits

The app stores settings, profiles and history together in `/ext/apps_data/pet_chip_reader/pets.bin`. The binary codec has a format/version header, bounded counts, explicit field encoding and CRC32. It is not an encrypted database. Version `PET2` stores a protocol byte (0 FDX-B, 1 FDX-A) before each eleven-byte payload; FDX-A uses the first five bytes and the rest must be zero. Legacy `PET1` files load as FDX-B and are rewritten as `PET2` on the next save, so earlier app versions then report the database as unreadable and preserve it. A profile is identified by protocol and chip identity; the most recent decoded bytes are retained.

| Item | Limit / semantics |
| --- | --- |
| Profiles | 48. Capacity refusal is visible; existing profiles are not silently evicted. |
| Pet name | 32 characters plus terminator. |
| Notes | 96 characters plus terminator. |
| Scan history | Latest 128 saved scans. Oldest scan rolls off at capacity. |
| First/last seen | Device RTC timestamps; unknown values remain zero/explicitly unknown. |
| Settings | Ten boolean options, saved with the database. |

Scanner configuration stays separate in versioned `PSC2` `scanner.cfg`, with recoverable `.tmp`/`.bak` replacement. Modes0..4 remain readable; a missing file defaults to firmware mode0 and Scan on launch On. Legacy `PSC1` settings migrate with launch scanning On and retain strategy, dwell and Diagnostics. `PSC2` stores launch scanning in its final payload byte, covered by the checksum. Corrupt settings stay preserved/RAM-only. The saved strategy selects only the Advanced test; launch/Scan Pet always use uninterrupted firmware125. PLR1 learning is unchanged.

## Scanner settings and diagnostics

Settings keeps normal notification/storage/display switches; Advanced contains strategy, dwell, diagnostic view/export and a confirmed learning reset. Unsupported native initialization reports an error rather than silently claiming134.2kHz with a different backend.

Diagnostics are opt-in and default off. Enabling them exposes detailed timer/counter data; cheap thread-safe counters remain available internally without ISR logging. View/export separates build SDK identity from runtime firmware identity and reports requested/calculated frequency, scan duration, available acquisition/decoder/validation counters, switches and lifecycle/error state. Physical frequency, amplitude, range and RSSI are unavailable. Firmware-worker private acquisition counters are unavailable rather than inferred from native counters. Export writes local `diagnostics.txt` through `diagnostics.tmp`/`diagnostics.bak`; it makes no network request.

Opt-in diagnostics persist once per attempt after the worker is joined and reports terminal cleanup. Successful detections also get a separate `diagnostics-last-read.txt` / `diagnostics-last-read.bak`; cancelled attempts update only `diagnostics.txt`. Snapshot rendering uses a separate string so an existing text view never loses its backing memory. A failed write remains retryable by manual export; it does not mark the snapshot saved. Empty sessions cannot overwrite saved diagnostics. Saved diagnostic viewing accepts only nonempty files up to 8192 bytes and prefers the latest validated-read snapshot after restart.

Learning uses a separate checksummed `PLR1` file, `learning.bin`, maximum912 bytes. Sixteen oldest-first success records retain decoded FDX-B raw11, backend0/1/2, requested carrier, whole-attempt time to detection, RTC timestamp (0 unknown), firmware version/commit. FDX-A reads are not learned. Majority count chooses starting order, with firmware125 winning ties; alternating sessions still explore the other carrier. Per-chip success records cannot identify a chip before reading it. One synced recoverable write per accepted result; no pulse/frame writes. Corrupt learning is preserved and locks writes until explicit confirmed reset; missing SD uses RAM, missing primary can recover `.bak`. This never changes/deletes profiles. See [adaptive policy](adaptive_scanning.md).

Auto-save defaults on. With auto-save off, a detection is not recorded until Save / open pet profile. First/last seen describe saved observations, not the chip's creation date. Incorrect device time produces incorrect dates; set the Flipper clock before scanning.

Writes go to `pets.tmp`, are synced and closed, then replace `pets.bin` through `pets.bak`. The previous complete database remains recoverable when the primary is missing. A present but corrupt/unreadable primary is preserved and locks database writes rather than silently falling back or overwriting it. No SD card leaves scanning available; changes can exist in RAM and are not durable until a save succeeds. Exit does not turn an unsuccessful write into a saved record.

For corruption recovery, close the app, copy `pets.bin`, `pets.bak` and `pets.tmp` to a computer first, and keep that backup untouched. Remove or rename the unreadable primary on the card only after backup. The app can load a valid backup when no primary exists. If neither copy is valid, preserve them off-card and start a new database by removing the unreadable copies. This is manual recovery, not guaranteed recovery from every power-loss scenario.

Profile deletion removes that profile and its scan history only after UI confirmation and a successful database save. Clear scan history retains profiles. Failure to save deletion retains the in-memory original records. Backups and earlier exports can still contain deleted data; deletion is not secure erasure.

## Exports and privacy

Settings > Export history offers CSV and JSON. Files are written to `export.csv` or `export.json` in the app data directory through `export.tmp` and a shared `export.bak`; each format replaces its earlier export using the same recoverable replacement policy as the database. They include local profile information and saved scan observations. Each row carries a `protocol` (`FDX-B` or `FDX-A`). IDs and raw bytes are strings; raw is 22 hex characters for FDX-B and 10 for FDX-A. Dates are RTC epoch seconds; zero means unknown. CSV quoting and JSON escaping retain commas, quotes and newlines in names/notes.

Exports, backups and the SD database can reveal names, notes and persistent animal identifiers. There is no cloud sync, network client or owner lookup. Lookup displays only the static AAHA landing page for manual use on another device. Sharing an export is a separate action outside this app.

## Host verification

```sh
python3 tests/run_tests.py
python3 scripts/build.py
```

The tests compile and exercise the actual portable core with sanitizers, and parse the generated CSV/JSON independently. Their scope includes identifier boundaries, profile identity/dates/capacity, truncation/corruption rejection, exports, duplicate suppression, timeout, cancellation and automatic resume. Firmware compilation checks the app's imports against the selected SDK. Neither establishes device UI behavior, SD fault behavior or RF performance. See the [hardware checklist](hardware_validation.md).

Native tests compile the production scanner backend with mocked Furi/HAL interfaces and sanitizers. They exercise timer calculations, mode selection, switching, initialization/cancellation/cleanup, buffering and repeat validation without emitting RF. To additionally feed synthetic timings through the unmodified pinned Momentum FDX-B and FDX-A decoders, FSK demodulator and bit library, provide the firmware research checkout and installed pinned SDK:

```sh
PET_FIRMWARE_REPO=/path/to/Momentum-Firmware python3 tests/run_tests.py
```

The extended harness extracts source from the pinned commit, not the checkout's working-tree decoder. These are synthetic software tests, not evidence of a measured carrier or a successful physical transponder read.
