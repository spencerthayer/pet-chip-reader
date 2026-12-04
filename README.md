# Pet Chip Reader

<p>
  <img src="assets/readme/hero.svg" width="100%" alt="Pet Chip Reader for Flipper Zero. Read a pet's microchip and keep the ID offline.">
</p>

Pet Chip Reader reads FDX-B and FDX-A animal microchips with a Flipper Zero. Hold the Flipper close to the chip, then save the ID with a pet's name and notes or export it later.

The app uses the built-in LF RFID antenna and firmware decoders. It stores data on the device. It does not write to implanted chips, change registry ownership or connect to the internet.

[Install](#install) · [Scan a pet](#scan-a-pet) · [Look up an ID](#look-up-an-id) · [Build](#build-from-source) · [Testing](docs/hardware_validation.md)

## Read on a real pet chip

The app has read a real FDX-B pet chip several times using the 125 kHz firmware reader. A reviewer also reports reading a dog chip in that mode and fast reads with Unleashed's built-in Animals reader, but not with this app's native modes. The Unleashed build uses the firmware Animals reader at 134.2 kHz. That path still needs hardware retesting, and native reliability remains unverified.

<p align="center">
  <a href="assets/readme/screens/home.png"><img src="assets/readme/screens/home.png" width="384" alt="Pet Chip home menu with Scan Pet, Saved Pets, History, Settings and Help."></a>
</p>

*This Momentum screen capture comes from a documentation-only build. The [screen reference](docs/ui.md) uses a synthetic pet named Milo and chip ID `985000000000123`.*

The Flipper antenna is tuned near 125 kHz rather than for veterinary scanning. Hold it close and still for at least three seconds at each position. Range can be extremely short. A failed read does not mean the pet has no chip; use a veterinary scanner when reliable identification matters.

## Install

You'll need a Flipper Zero f7, a microSD card and compatible Momentum or Unleashed firmware.

1. Choose the build for the firmware on the Flipper. Momentum uses [`dist/pet_chip_reader.fap`](dist/pet_chip_reader.fap). Unleashed uses `dist/unleashed/pet_chip_reader.fap`, which can be generated with `python3 scripts/build.py --firmware unleashed`. Each output directory includes a manifest, checksums and a source/app bundle. Download published builds from [GitHub Releases](https://github.com/spencerthayer/pet-chip-reader/releases).
2. Run `shasum -a 256 pet_chip_reader.fap` and compare the result with the FAP entry in `SHA256SUMS`. On Linux, use `sha256sum pet_chip_reader.fap`.
3. In qFlipper's file manager, copy the app to `/ext/apps/Tools/pet_chip_reader.fap`. With a card reader, copy it to `apps/Tools/pet_chip_reader.fap` on the card. Create `Tools` if needed.
4. Open **Apps > Tools > Pet Chip**.

Installing the app does not flash firmware. The builds target Momentum mntm-012, API 87.1, and Unleashed unlshd-095, API 88.26, on f7 hardware. Device checks used Momentum development d3f89dfe, API 87.1. The Unleashed reader still needs hardware retesting. API 87 and 88 binaries are not interchangeable, so do not bypass loader compatibility warnings. See [firmware compatibility](docs/firmware_compatibility.md).

<details>
<summary>Add Pet Chip to Momentum's main menu</summary>

Open **Momentum > Interface > Mainmenu > Add Item > External App**, select **Tools > Pet Chip**, then back out to save. Keep the FAP at the same SD-card path when updating so the shortcut continues to work.

</details>

## Scan a pet

1. Set the Flipper's local date and time before saving scans.
2. Open **Pet Chip**. Scan on launch is on by default. Press **Back** to reach the home menu.
3. Hold the back of the Flipper close to the chip. Keep it still for at least three seconds, then move slowly to another position.
4. Once an ID appears, press **OK** for Details/Actions or **Right** to scan again.

Scan Pet, launch, Restart and Auto resume use the strategy selected under **Settings > Advanced / diagnostics**. The default Firmware strategy stays at 125 kHz on Momentum or 134.2 kHz on Unleashed. Auto Detect switches carriers and may interrupt weak reads.

During a scan, **Left** or **Back** returns home and **Right** restarts. Turn off Scan on launch to open at home. Continuous scan keeps reading until a result or cancellation; when off, it limits an attempt to 30 seconds. Auto resume, when enabled, waits three seconds after a result. Opening Details/Actions cancels that restart.

| Feedback | What it means |
| --- | --- |
| Blue LED | Searching at 125 kHz. |
| Purple LED | Searching at 134.2 kHz. |
| Orange pulses and quiet rapid beeps | A frame passed the decoder checks. **Hold still** while repeat validation finishes; the ID is not yet confirmed. |
| Green LED, tones and vibration | A complete identifier passed repeated-frame validation. |

Sound, vibration and LEDs can be switched off independently in Settings. Orange pulses and quiet 25 ms beeps repeat every 300 ms while an accepted frame is recent, for up to two seconds after the last exported frame event. A quick read may go straight to green. Orange is not a confirmed ID or a measure of distance.

The app reads FDX-B and FDX-A. It does not support HDX, AVID encrypted or Trovan chips. FDX-B details include the full ID with leading zeros, allocation code, national number, flags and raw decoded bytes. Temperature appears only when the chip and firmware support it; it is not a clinical measurement.

FDX-A is a 125 kHz FECAVA format. The app shows its ten-character hexadecimal ID without parity bits. It has no country code, flags or temperature. FDX-A reads have been tested with synthetic timings, not with a physical chip. On Unleashed, try a 125 kHz strategy if the 134.2 kHz reader misses an FDX-A chip. See [supported protocols](docs/supported_protocols.md).

The scan screen shows separate A and B timing scores from 0 to 100 percent. The A score is experimental and has not been calibrated with a real FDX-A chip. The lines beside the tag show the average of the two scores. Neither score is signal strength, distance or proof of a chip.

## Keep a local pet record

Auto save scans is on by default. When it is off, use **Actions > Save / open pet profile** to save a result.

**Saved Pets** lists names and IDs. Profiles hold notes and first and last scan dates. **History** lists saved observations, newest first. Use **Settings > Export history** to write CSV or JSON to the SD card. Deleting a profile or clearing history requires confirmation; clearing history keeps the profiles.

The data under `/ext/apps_data/pet_chip_reader/` is plaintext and may contain private names, notes and chip IDs. Back up that directory before changing firmware, replacing the card or deleting app data.

<details>
<summary>Storage limits, clock accuracy and recovery</summary>

- The app keeps up to 48 profiles and the latest 128 saved observations.
- Names allow 32 characters; notes allow 96.
- Dates come from the Flipper clock. An invalid clock produces an unknown date. Correcting the clock later does not repair old timestamps.
- Checksummed, versioned files and recoverable replacements protect saved records. Corrupt files are preserved rather than silently overwritten. SD failures are reported, and unsaved changes may exist only in RAM.
- A separate `learning.bin` stores the last 16 accepted FDX-B reads with IDs and successful scanner settings, even when profile autosave is off. FDX-A reads are not learned. Reset learning in Advanced without deleting profiles or history.
- With FDX-A support, `pets.bin` is saved in a `PET2` format that records each chip's protocol. Older `PET1` files load unchanged. After the first save, earlier app versions report the database as unreadable and leave it untouched, so back up the directory before downgrading.

See [storage and recovery](docs/architecture.md) before removing corrupt files. Display settings do not protect the underlying data from someone with access to the device or card.

</details>

## Look up an ID

Open [AAHA Universal Pet Microchip Lookup](https://www.aaha.org/for-veterinary-professionals/microchip-search/) on a phone or computer.

Enter the complete ID from **Details**, **Lookup** or a saved record. For FDX-B, enter all 15 decimal digits, including leading zeros, without spaces or separators. For FDX-A, enter the ten-character ID shown on the Flipper. Follow the registry information AAHA returns. A veterinarian or local recovery service can help if the lookup finds no match.

The app shows the URL for manual entry and makes no network request. A chip ID contains no owner contact details, and a lookup result does not establish ownership.

## Continuous reading and advanced tests

The scan screen scores receive-pin crossings against FDX-A and FDX-B timing. FDX-B scores were checked against recorded cat, desk and hand bursts. The FDX-A score uses expected FSK timing but has not been checked against a real FDX-A chip, so it may respond to noise. Sound clicks follow the B score. **Advanced > Pin capture (raw ADC)** records receive-pin bursts for `scripts/analyze_pin_capture.py`.

Select a strategy under **Settings > Advanced / diagnostics**. Auto Detect starts with the learned configuration, or the firmware reader when there is no preference, then alternates after an unproductive dwell. Native and adaptive strategies are experimental and can interrupt weak reads. A previous switching workflow was reported unable to repeat an earlier cat-chip read.


| Advanced strategy | Reader / requested carrier |
| --- | --- |
| Auto Detect | Learned starting configuration, then adaptive firmware/native trials |
| Firmware 134.2k (Unleashed) / Firmware 125k (Momentum) | Firmware Animals ASK134, 134200 Hz / ASKOnly, 125000 Hz |
| Native 125k | App-owned worker, 125000 Hz |
| Native 134.2k | App-owned worker, 134200 Hz |
| Native alternating | App-owned worker, 125000 Hz first, then 134200 Hz |

Native RF operation remains experimental. The pinned HAL calculates about **134453.78 Hz** for a 134200 Hz request at a 64 MHz clock. That is a calculation, not a scope measurement. The app does not change antenna power or require a firmware patch.

[Read the investigation](docs/adaptive_scanning.md) for the acquisition/decoder comparison with Unleashed, available feedback and selection policy. [Carrier documentation](docs/carrier_control.md) covers timer calculations and hardware ownership.

## What has been checked

| Check | Evidence |
| --- | --- |
| Real FDX-B pet chip | Read successfully several times at 125 kHz |
| Real FDX-A pet chip | Not tested |
| Device UI and lifecycle | Momentum d3f89dfe: settings, cancellation and frequency switching checked; the A and B labels were seen on the connected device |
| Decoder logic | Synthetic timings through the pinned FDX-B and FDX-A decoders, including CRC/control-bit and FDX-A parity rejection |
| Local data | Host tests for parsing, profiles, history, PET1/PET2 storage, exports, learning and storage failures |
| Build | Momentum mntm-012 and Unleashed unlshd-095 SDK builds with strict import checking |

Physical carrier frequency, field amplitude, comparative detection rate and repeatable range have not been measured. Native/firmware parity has not been established, and a reviewer reports native failure. The Unleashed app path has no claimed range or speed improvement. See the [hardware test record](docs/hardware_validation.md).

The captures below and the [screen guide](docs/ui.md) come from a separate Momentum documentation build using synthetic data. They do not establish RF performance or prove the cat-reading regression is fixed. Launch scanning, its setting across relaunches, Back-to-home cancellation and preserved profiles were checked on Momentum with production v1.4. The cat retest remains deferred.

## Screens and menu reference

<details>
<summary>See all 20 device screens</summary>

These are actual Momentum device captures from a separate **documentation-only build**, using synthetic pet **Milo** and ID **`985000000000123`**. Firmware 125k labels are Momentum-specific. They are not new physical-tag tests or evidence that the deferred cat retest passed. Tap a caption or image for the full PNG. Each image is 384 pixels wide; groups wrap instead of requiring a wide table.

### Start, scan and inspect a result

<p>
<a href="assets/readme/screens/home.png"><img src="assets/readme/screens/home.png" width="384" alt="Pet Chip home menu with five navigation options"><br>Home</a>
<a href="assets/readme/screens/scan.png"><img src="assets/readme/screens/scan.png" width="384" alt="Searching screen with Cancel and Restart buttons"><br>Scan</a>
<a href="assets/readme/screens/result.png"><img src="assets/readme/screens/result.png" width="384" alt="Synthetic Milo chip result with Details and Scan buttons"><br>Result</a>
<a href="assets/readme/screens/actions.png"><img src="assets/readme/screens/actions.png" width="384" alt="Four detected-chip actions"><br>Result actions</a>
</p>

### Saved pets and history

<p>
<a href="assets/readme/screens/saved-pets.png"><img src="assets/readme/screens/saved-pets.png" width="384" alt="Saved Pets list containing synthetic pet Milo"><br>Saved Pets</a>
<a href="assets/readme/screens/profile.png"><img src="assets/readme/screens/profile.png" width="384" alt="Milo profile showing the synthetic ID in large digits"><br>Profile</a>
<a href="assets/readme/screens/profile-actions.png"><img src="assets/readme/screens/profile-actions.png" width="384" alt="Five profile actions including editing and deletion"><br>Profile actions</a>
<a href="assets/readme/screens/history.png"><img src="assets/readme/screens/history.png" width="384" alt="Recent saved scan IDs"><br>History</a>
<a href="assets/readme/screens/details.png"><img src="assets/readme/screens/details.png" width="384" alt="Decoded fields for the synthetic chip"><br>Details</a>
<a href="assets/readme/screens/lookup.png"><img src="assets/readme/screens/lookup.png" width="384" alt="Offline AAHA lookup instructions"><br>Lookup</a>
</p>

### Settings and diagnostics

<p>
<a href="assets/readme/screens/settings.png"><img src="assets/readme/screens/settings.png" width="384" alt="Persistent scan, notification and display settings"><br>Settings</a>
<a href="assets/readme/screens/advanced.png"><img src="assets/readme/screens/advanced.png" width="384" alt="Advanced strategy, dwell and diagnostics controls"><br>Advanced</a>
<a href="assets/readme/screens/diagnostics.png"><img src="assets/readme/screens/diagnostics.png" width="384" alt="Documentation-build synthetic scan diagnostics"><br>Diagnostics</a>
<a href="assets/readme/screens/help.png"><img src="assets/readme/screens/help.png" width="384" alt="Help and storage status text"><br>Help / storage status</a>
</p>

### Edit, export and confirm

<p>
<a href="assets/readme/screens/export.png"><img src="assets/readme/screens/export.png" width="384" alt="CSV and JSON export choices"><br>Export</a>
<a href="assets/readme/screens/edit-name.png"><img src="assets/readme/screens/edit-name.png" width="384" alt="Name keyboard with synthetic Milo"><br>Edit name</a>
<a href="assets/readme/screens/edit-notes.png"><img src="assets/readme/screens/edit-notes.png" width="384" alt="Notes keyboard with synthetic pet notes"><br>Edit notes</a>
<a href="assets/readme/screens/confirm-delete.png"><img src="assets/readme/screens/confirm-delete.png" width="384" alt="Confirmation to delete one pet and its scans"><br>Delete profile confirmation</a>
<a href="assets/readme/screens/confirm-clear.png"><img src="assets/readme/screens/confirm-clear.png" width="384" alt="Confirmation to clear scan history while keeping profiles"><br>Clear history confirmation</a>
<a href="assets/readme/screens/confirm-reset.png"><img src="assets/readme/screens/confirm-reset.png" width="384" alt="Confirmation to reset learned scanning preferences"><br>Reset learning confirmation</a>
</p>

</details>

<details>
<summary>Every menu option and control</summary>

### Home and detected chips

| Menu | Options and behavior |
| --- | --- |
| Home | **Scan Pet** starts the selected strategy. **Saved Pets** opens profiles, **History** opens observations, and **Settings** opens preferences. **Help / storage status** describes limits and unsaved changes. Back exits. |
| Scanning | **Left / Cancel** or **Back** returns home. **Right / Restart** starts a fresh scan with the selected strategy. |
| Result | **OK / Details** opens the actions menu. **Right / Scan** scans again. **Back** returns home. Opening actions stops the three-second Auto resume countdown. |
| Result actions | **Details / raw data** opens decoded fields; **AAHA lookup URL** shows offline instructions; **Save / open pet profile** saves or opens the record; **Scan again** restarts normal scanning. Back returns to the result. |
| Saved Pets | Select a name or ID to view a profile. Its large ID respects Show full ID. **Left / Back** returns to the list; **Right / Actions** opens profile actions. |
| Profile actions | **Details / dates / notes**, **Edit pet name** (32 characters), **Edit notes** (96 characters), **AAHA lookup URL**, **Delete profile + its scans**. Keyboard save applies edits; Back cancels. Empty names/notes are allowed. |
| History | Select a saved ID, newest first, to open Details with **This scan**, the observation timestamp. Back returns to History. |
| Details | Scroll through protocol, ID and raw decoded bytes (not an RF frame). FDX-B adds country/manufacturer allocation, national number, Animal and Extra-data flags and extra bytes; applicable recognized live temperature is not clinical data and is not reconstructed from saved history. FDX-A has no further fields. Saved profiles add first/last dates and notes. |
| Lookup | Displays the full ID and AAHA URL for manual entry on another device. No network lookup or ownership verification happens on Flipper. |

See the [scan controls](docs/ui.md#home-scanning-and-results) and [profile/detail reference](docs/ui.md#saved-pets-history-and-decoded-details).

### Settings

Use Left or Right to change a value. Press OK to cycle a setting or open an action.

| Setting | Default | Effect |
| --- | --- | --- |
| Continuous scan | On | Scan until a validated ID or cancellation; Off limits the attempt to 30 seconds. |
| Auto resume | Off | Scan again three seconds after a result. |
| Suppress duplicates | On | Suppress the last ID during automatic rescans; manual restart allows it again. |
| Vibration | On | Detection vibration. |
| Sound | On | Detection tones. |
| LED | On | Frequency, accepted-frame and detection feedback. |
| Auto save scans | On | Save detected profiles and observations. |
| Show full ID | On | Display the complete ID on result, profile and Details screens. |
| Show decoded fields | On | Display allocation, flags, extra bytes and applicable temperature. |
| Show pet names | On | Display saved names where supported. |
| Scan on launch | On | Start a normal scan when opened; Off opens home. Saved across launches. |
| Advanced / diagnostics | Action | Open optional scanner experiments and diagnostics. |
| Export history | Action | Choose Export CSV or Export JSON. |
| Clear scan history | Action | Ask before removing all observations; retain profiles. |

The original ten boolean preferences retain existing choices in the pet database. Scan on launch is stored in `scanner.cfg` with the scanner preferences. The PSC2 format migrates old PSC1 settings with **Scan on launch On**, retaining strategy, dwell and Diagnostics choices. Profiles and history are unchanged. See [settings](docs/ui.md#settings).

### Advanced / diagnostics

| Option | Default / choices | Effect |
| --- | --- | --- |
| Scan strategy | Firmware 134.2k on Unleashed; Firmware 125k on Momentum | Choose Auto Detect, the firmware reader, Native 125k, Native 134.2k or Native alternating. The choice applies to Scan Pet, launch, restart and auto resume. |
| Minimum dwell | 5 seconds; choices 5 / 10 / 15 seconds | Minimum adaptive or alternating trial time, with bounded extra time for accepted frames. |
| Diagnostics | Off | Save terminal snapshots after cleanup when enabled before scanning. |
| Run selected strategy | Action | Start the selected strategy immediately. |
| View scan diagnostics | Action | View the session report or saved validated read, falling back to the latest saved attempt. |
| Export scan diagnostics | Action | Save the current scan report. No scan in this session leaves previous reports untouched. |
| Reset learned preferences | Action | Ask before resetting learned scan order; keep profiles/history. |
| Pin capture (raw ADC) | Action | Record labelled raw ADC bursts from the RFID receive pin (carrier off, no chip, hand, chip at set distances) to `pin_capture.csv` for `scripts/analyze_pin_capture.py`. |

Auto Detect starts with learned settings, or the target's firmware reader when cold, then tries alternatives. Firmware 134.2k uses Unleashed Animals ASK134 at 134200 Hz; Firmware 125k uses Momentum ASKOnly at 125000 Hz. Native 125k and Native 134.2k request 125000 and 134200 Hz with an app-owned worker. Native alternating starts at 125000 Hz, then alternates with 134200 Hz. Native/adaptive modes remain experimental.

`diagnostics.txt` retains the latest attempt; `diagnostics-last-read.txt` retains the latest validated read independently. Missing RF measurements remain unavailable, not invented quality scores. Requested/calculated carrier values are not measurements. See [Advanced and diagnostic details](docs/ui.md#advanced--diagnostics).

### Exports, deletion and learning reset

| Menu or dialog | Options and effect |
| --- | --- |
| Export history | **Export CSV** writes `export.csv`; **Export JSON** writes `export.json` under `/ext/apps_data/pet_chip_reader/`, replacing the previous export of that type. The result shows the path or error. Each row names its protocol; IDs/raw bytes are strings; date 0 means unknown. Exports contain private names/notes. |
| Delete profile + its scans | **Left / Cancel** or Back keeps records; **Right / Delete** removes the selected profile and all its observations. Cannot be undone. |
| Clear scan history | **Left / Cancel** or Back keeps records; **Right / Delete** removes all observations, retaining profiles. Cannot be undone. |
| Reset learned preferences | **Left / Cancel** or Back cancels; **Right / Reset** resets the separate learned scan order without deleting profiles/history. A failed save reports a RAM-only reset; old preferences may return on restart. |
| Help / storage status | Explains FDX-B and FDX-A support (no HDX), close/still scanning, native/adaptive limitations, timing, 48-profile/128-observation/16-learning capacities, offline lookup and current storage status. |

The app reports save errors. If saving a deletion fails, it keeps the existing records. Display switches do not protect private data on other screens or SD files. See [editing, exports and confirmations](docs/ui.md#editing-exports-and-confirmations).

</details>

## Build from source

Use macOS or Linux with Python 3.9+, `venv`, internet access and the usual archive tools. Host tests need a C compiler with AddressSanitizer and UndefinedBehaviorSanitizer. Windows users can build under WSL.

```sh
python3 tests/run_tests.py
python3 scripts/build.py
python3 scripts/build.py --firmware unleashed
```

The [firmware lockfile](scripts/firmware.lock.json) pins Momentum mntm-012 at `e1784e7418d8b074e971983ceb6fef0f37e52ae4`. The [Unleashed lockfile](scripts/unleashed.lock.json) pins unlshd-095 at `9c6327764c18fc8376b5941aa8bde79fe681fe8f`. Each has its own SDK checksum. The default command builds Momentum into `dist/`; the Unleashed command builds into `dist/unleashed/`. Both check imports and write a FAP, manifest, checksums and source bundle without flashing firmware.

The host tests use synthetic inputs, not RF hardware. See [host verification](docs/architecture.md#host-verification) for tests against the pinned decoders and the [hardware benchmark procedure](docs/hardware_validation.md#reproducible-benchmark-collection) for physical trials.

## Troubleshooting and technical notes

For a failed scan, keep the antenna still, try another orientation and use a known reference chip. A failed read cannot rule out an implanted chip. Don't run another RFID/iButton/NFC operation alongside a native scan.

For missing apps, firmware mismatches, SD errors or diagnostic exports, start with [installation and troubleshooting](docs/install.md#troubleshooting).

- [Controls and settings](docs/ui.md)
- [Supported protocols](docs/supported_protocols.md)
- [Architecture, data formats and recovery](docs/architecture.md)
- [Firmware research](docs/research.md) and [SDK exports](docs/sdk_exports.md)

## License

[GNU GPL v3](LICENSE). Firmware and external documentation retain their own licenses. No application source is copied from FDX-B Maker.
