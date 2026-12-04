# Screens and controls

Pet Chip v1.5 supports Momentum and Unleashed and starts scanning when opened. **Scan on launch** defaults to **On**; press **Back** from that initial scan to reach home. Turn the setting Off to open at home next time.

## About these screenshots

All 20 images below are actual Flipper device captures on **Momentum** of a **documentation-only build**, using synthetic pet **Milo** and chip ID **`985000000000123`**. Firmware 125k labels reflect Momentum; Unleashed shows Firmware 134.2k. The documentation build uses a separate data directory and must not change production pet records. These are UI examples, not physical-tag tests or validation of the new Unleashed path. The deferred v1.3 cat retest remains deferred.

Tap any image to open its full-size PNG. The Flipper display is 128 by 64 pixels; long menus and text continue below the captured viewport.

## Home, scanning and results

| Screen | Device capture |
| --- | --- |
| Home | [<img src="../assets/readme/screens/home.png" width="384" alt="Home menu">](../assets/readme/screens/home.png) |
| Scan | [<img src="../assets/readme/screens/scan.png" width="384" alt="Scanning with Cancel and Restart">](../assets/readme/screens/scan.png) |
| Result | [<img src="../assets/readme/screens/result.png" width="384" alt="Synthetic Milo detection result">](../assets/readme/screens/result.png) |
| Result actions | [<img src="../assets/readme/screens/actions.png" width="384" alt="Detected chip actions menu">](../assets/readme/screens/actions.png) |

Use **Up/Down** to select menu rows and **OK** to open them. Home has five entries:

| Home option | Opens |
| --- | --- |
| Scan Pet | Uninterrupted firmware Animals ASK134 at 134200 Hz on Unleashed; ASKOnly at 125000 Hz on Momentum. |
| Saved Pets | Saved profile list, up to 48 pets. |
| History | Saved scan observations, newest first, up to 128. |
| Settings | Scan behavior, notifications, display preferences, exports and Advanced. |
| Help / storage status | Scanning limits, storage capacity and current storage/unsaved-change status. |

**Back** at home exits the app. During scanning, **Left (Cancel)** or **Back** stops the reader and returns home; **Right (Restart)** starts a fresh normal scan. Hold the back of the Flipper close and still for at least three seconds at each position, moving slowly between stops. The side lines and `rel` percentage rise when the receive pin shows chip-like FDX-B bit timing, which on a recorded search began about five seconds before the read. They are not RSSI or distance. The screen backlight stays on while a scan is running. Continuous scan Off limits the attempt to 30 seconds.

Normal scans, including launch and automatic resume, keep the target's firmware reader running without frequency switching: Unleashed Animals ASK134 at 134200 Hz, or unchanged Momentum ASKOnly at 125000 Hz. Saved strategies and learned preferences never redirect them. Native and adaptive tests are opt-in under Advanced and may interrupt weak reads by restarting decoder state. The new Unleashed path requires hardware retesting.

| Feedback | Meaning |
| --- | --- |
| Blue LED, steady | Searching. It stays on; it does not blink off. |
| Screen backlight | Forced on for the whole scan, then the system timeout applies again. |
| White LED | Coarse activity, possibly noise; no sound or proximity measurement. |
| Orange pulses and quiet rapid beeps | Recent decoder-accepted frame: **hold still** for repeat validation. Not yet a confirmed identifier. |
| Green LED, C5/E5/G5 melody, 250 ms vibration | An identifier passed repeated-frame validation. Independent app and system notification settings apply. |

Raw activity does not beep or vibrate. Orange uses red 255 / green 48 / blue 0 for 100 ms pulses and an 880 Hz, 50%-volume, 25 ms chirp every 300 ms. Sound and LED settings work independently; system volume still applies. Feedback expires two seconds after the last exported accepted-frame event; the firmware backend exports only the first such event. Fast reads may skip visible orange. `rel` is not distance, confidence, or percent complete. It is a score of how many receive-pin crossings are spaced like FDX-B half-bits or bits: 0% below a score of 1, 100% at 6, smoothed over 300 ms. Desk, hand and motion bursts stay at zero; a chip in or near read range raises it. Sound, when enabled, clicks (660 Hz, 10 ms) from 15% upward, faster and louder as that percentage rises; click volume is half the rel percentage, up to 50% at 100%. The click is off while an accepted frame is chirping. Cancellation, error, switching and exit stop scan feedback; an already queued pulse/chirp finishes within its short sequence. Actual LED hue and sound level still need hardware review.

The result shows the ID, allocation information and saved pet name when their display settings allow it. **OK (Details)** opens the four-item actions menu below, rather than jumping directly into raw fields. **Right (Scan)** scans again; **Back** returns home. Auto resume waits three seconds after a result; opening the actions menu cancels that pending restart.

| Result action | Effect |
| --- | --- |
| Details / raw data | Open the scrollable decoded record. |
| AAHA lookup URL | Show the offline lookup instructions and ID. |
| Save / open pet profile | Save this observation and open its profile, or open the existing saved profile. Useful when Auto save scans is Off. |
| Scan again | Start a fresh normal scan. Manual restart permits the last chip again. |

Back from the result actions returns to the result.

## Saved pets, history and decoded details

| Screen | Device capture |
| --- | --- |
| Saved Pets | [<img src="../assets/readme/screens/saved-pets.png" width="384" alt="Saved pet list with synthetic Milo">](../assets/readme/screens/saved-pets.png) |
| Profile | [<img src="../assets/readme/screens/profile.png" width="384" alt="Milo profile with large two-line chip ID">](../assets/readme/screens/profile.png) |
| Profile actions | [<img src="../assets/readme/screens/profile-actions.png" width="384" alt="Five profile actions">](../assets/readme/screens/profile-actions.png) |
| History | [<img src="../assets/readme/screens/history.png" width="384" alt="Recent saved scans">](../assets/readme/screens/history.png) |
| Details | [<img src="../assets/readme/screens/details.png" width="384" alt="Scrollable decoded details for the synthetic chip">](../assets/readme/screens/details.png) |
| Lookup | [<img src="../assets/readme/screens/lookup.png" width="384" alt="Offline AAHA lookup instructions">](../assets/readme/screens/lookup.png) |

Saved Pets lists names when enabled and available, otherwise IDs. Select a pet to see its ID in large digits: two lines for FDX-B, one line of hexadecimal characters for FDX-A. **Left (Back)** returns to the list; **Right (Actions)** opens all five profile options:

| Profile action | Effect |
| --- | --- |
| Details / dates / notes | Read decoded fields, first/last scan dates and notes. |
| Edit pet name | Open the name editor, up to 32 characters. |
| Edit notes | Open the notes editor, up to 96 characters. |
| AAHA lookup URL | Show manual lookup instructions and the complete ID. |
| Delete profile + its scans | Ask before removing this profile and every saved observation for it. |

History lists saved IDs newest first. Select an entry to open Details, including **This scan**, the timestamp of that observation. Back returns to History. An empty list displays **No saved profiles** or **No saved scans**.

Details scrolls with Up/Down. It starts with **Protocol: FDX-B** or **Protocol: FDX-A** and the complete ID when enabled. FDX-B continues with country/manufacturer allocation, the national number, **Animal** and **Extra-data flag**, extra bytes and raw decoded bytes. Allocation codes of 1000 or greater carry a nonstandard-ID warning. Recognized firmware temperature is shown only for an applicable live FDX-B result with extra data; it is not a clinical measurement and is not reconstructed from saved profiles/history. FDX-A shows its ten hexadecimal characters and five raw decoded bytes; it has no country code, flags or temperature, and its parity bits are checked at read time but not shown in the ID. Raw bytes are decoded data, not a captured RF frame. Saved records also show first/last dates and notes, with the pet name when enabled.

Lookup shows [AAHA's microchip search URL](https://www.aaha.org/for-veterinary-professionals/microchip-search/) and the complete ID (15-digit decimal for FDX-B, 10-character hexadecimal for FDX-A) for manual entry on a phone or computer. Keep leading zeros and omit display separators. The Flipper performs no network request. The ID contains no owner contact details, and registry results do not establish ownership.

## Settings

| Screen | Device capture |
| --- | --- |
| Settings | [<img src="../assets/readme/screens/settings.png" width="384" alt="Persistent settings menu">](../assets/readme/screens/settings.png) |
| Advanced | [<img src="../assets/readme/screens/advanced.png" width="384" alt="Advanced scanner settings and diagnostic actions">](../assets/readme/screens/advanced.png) |
| Diagnostics | [<img src="../assets/readme/screens/diagnostics.png" width="384" alt="Synthetic documentation scan diagnostics">](../assets/readme/screens/diagnostics.png) |

Use **Left/Right** to change a value. **OK** cycles a setting or activates an action row. Changes are saved; a storage error is reported rather than treated as a successful save.

| Setting | Default | Effect |
| --- | --- | --- |
| Scan on launch | On | Start a normal scan when the app opens. Off opens home. Back from the initial scan still reaches home. |
| Continuous scan | On | Scan until a validated result or cancellation. Off limits an attempt to 30 seconds. |
| Auto resume | Off | Start another normal scan three seconds after a result. |
| Suppress duplicates | On | Suppress the last ID during automatic rescans. Manual restart allows it again. |
| Vibration | On | Enable detection vibration. |
| Sound | On | Enable quiet orange hold-still chirps and green success tones. |
| LED | On | Enable app LED feedback. |
| Auto save scans | On | Save the detected pet profile and scan observation automatically. |
| Show full ID | On | Show the complete ID on result, profile and Details screens. |
| Show decoded fields | On | Show allocation, flags, extra bytes and applicable temperature fields. |
| Show pet names | On | Show saved names where supported. |

The original ten boolean preferences remain in the pet database with existing choices retained. **Scan on launch** is stored separately in `scanner.cfg`. Version **PSC2** adds that preference; an older **PSC1** configuration migrates with Scan on launch **On**, retaining its scanner strategy, dwell and Diagnostics preferences. This does not reset profiles or history.

The remaining Settings rows are **Advanced / diagnostics**, **Export history**, and **Clear scan history**.

### Advanced / diagnostics

Advanced contains three settings and five actions:

| Setting | Default | Choices and effect |
| --- | --- | --- |
| Scan strategy | Firmware 134.2k on Unleashed; Firmware 125k on Momentum | Select one of the five strategies below for Run selected strategy only. |
| Minimum dwell | 5 seconds | 5, 10 or 15 seconds for adaptive/alternating trials. Accepted frames may receive bounded extra time. |
| Diagnostics | Off | Capture terminal scan snapshots automatically after hardware cleanup when enabled before a scan. |

| Strategy label | Reader behavior |
| --- | --- |
| Auto Detect | Start with learned settings, or the target's firmware reader when cold, then try alternatives if unproductive. Experimental and opt-in. |
| Firmware 134.2k / Firmware 125k | Unleashed Animals ASK134 at 134200 Hz / Momentum ASKOnly at 125000 Hz. |
| Native 125k | App-owned reader at a requested 125000 Hz. |
| Native 134.2k | App-owned reader at a requested 134200 Hz. |
| Native alternating | App-owned reader alternating 125000 and 134200 Hz, starting at 125000 Hz. |

| Advanced action | Effect |
| --- | --- |
| Run selected strategy | Start the selected experimental/manual test. The scan screen shows reader and requested carrier. This selection does not change normal Scan Pet. |
| View scan diagnostics | View current diagnostics, or load the saved validated read after reopening; use the latest attempt if no saved read exists. |
| Export scan diagnostics | Save the current session's scan report. With no scan in this session, leave existing reports untouched. |
| Reset learned preferences | Open a confirmation before resetting learned scan order. Profiles and history stay. |
| Pin capture (raw ADC) | Open the raw pin capture list. Each row records labelled ADC bursts from the RFID receive pin to `pin_capture.csv`. |

Pin capture is a diagnostic for the question of whether the receive pin carries any chip-dependent signal. Its list has nine condition rows: **Carrier off**, **Carrier on, no chip**, **Hand on back**, **Search animal until read**, and a chip touching, at 1, 2, 3 and 5 cm. The search row runs only the Scan Pet reader, with its usual orange frame feedback, has no time limit, and ends 3 seconds after the first validated read (with the normal result tone). Set up the condition, choose the row, and hold still. Carrier rows record 4 seconds with the carrier alone (no comparator capture or decoder), then 4 seconds with the Scan Pet firmware reader. The reader restarts after each validated read so the carrier keeps running. Carrier off records 4 seconds with nothing running. Each burst is 512 samples at the 2.048 V scale, with each sample's cycle offset. Rows append to `apps_data/pet_chip_reader/pin_capture.csv`; **New file** renames it to `pin_capture.bak`, replacing an older backup. The finish screen shows medians of the steady bursts (from 1 second after a source starts) and how many bursts touched the low rail. LEDs and sound stay off during capture. Run `scripts/analyze_pin_capture.py` on the copied CSV to compare rows. The capture does not change Scan Pet or the scan diagnostics files.

`diagnostics.txt` keeps the latest attempt; `diagnostics-last-read.txt` separately keeps the latest validated read so a later cancellation cannot replace it. Exports use recoverable replacement and backups. Diagnostics distinguish firmware first-frame callbacks from native per-frame counts. Unavailable CRC-failure, synchronization or RSSI data stays unavailable, not a fabricated zero or quality score. Requested/calculated frequencies are not measurements. Unsupported hardware reports an error.

Learning stores up to 16 accepted FDX-B reads with IDs and successful scanner settings in a separate checksummed `learning.bin`, even with profile autosave Off. FDX-A reads are not learned. Corrupt preferences remain preserved/RAM-only until explicitly reset. Reset confirmation offers **Left (Cancel)** and **Right (Reset)**; a failed save reports that the reset is only in RAM and old preferences may return after restart.

Strategy indices and PSC2/PLR1 storage formats are unchanged. `pets.bin` moves from PET1 to PET2, which adds each chip's protocol; PET1 still loads. Learned firmware-mode records accept both 125000 and 134200 Hz across firmware changes; normal scanning always uses the installed build's firmware reader. Reviewer-reported native failures remain unresolved.

## Editing, exports and confirmations

| Screen | Device capture |
| --- | --- |
| Export | [<img src="../assets/readme/screens/export.png" width="384" alt="CSV and JSON export menu">](../assets/readme/screens/export.png) |
| Edit name | [<img src="../assets/readme/screens/edit-name.png" width="384" alt="Name editor containing synthetic Milo">](../assets/readme/screens/edit-name.png) |
| Edit notes | [<img src="../assets/readme/screens/edit-notes.png" width="384" alt="Pet notes editor with synthetic sample text">](../assets/readme/screens/edit-notes.png) |
| Delete confirmation | [<img src="../assets/readme/screens/confirm-delete.png" width="384" alt="Confirm deletion of a profile and its scans">](../assets/readme/screens/confirm-delete.png) |
| Clear-history confirmation | [<img src="../assets/readme/screens/confirm-clear.png" width="384" alt="Confirm clearing observations while retaining profiles">](../assets/readme/screens/confirm-clear.png) |
| Reset-learning confirmation | [<img src="../assets/readme/screens/confirm-reset.png" width="384" alt="Confirm reset of learned scan order">](../assets/readme/screens/confirm-reset.png) |
| Help / storage status | [<img src="../assets/readme/screens/help.png" width="384" alt="Help and storage status text">](../assets/readme/screens/help.png) |

The name and notes editors use the Flipper's on-screen keyboard. Empty values are allowed. Complete the keyboard's save action to apply the edit and return to the profile; Back leaves without applying the edit. Storage failures are reported, and unsaved changes may remain in RAM.

**Export history** opens **Export CSV** and **Export JSON**. These export local records to `/ext/apps_data/pet_chip_reader/export.csv` or `export.json`, replacing the previous export of that type. The result displays the path or error. Each row names its protocol (`FDX-B` or `FDX-A`). IDs and raw bytes are strings; timestamps are device-clock epoch seconds with 0 meaning unknown. Exported names, notes and IDs are private plaintext data.

**Clear scan history** removes all saved observations but keeps profiles. **Delete profile + its scans** removes that pet and all its observations. Both dialogs offer **Left (Cancel)** and **Right (Delete)**; Back also cancels. These deletions cannot be undone. If the replacement cannot be saved, existing records are retained.

**Help / storage status** explains FDX-B and FDX-A support (no HDX), where this build reads FDX-A, close/still scanning, the opt-in native/adaptive tests, 30-second noncontinuous attempts, three-second auto resume, capacities and offline lookup. It also reports storage status and pending RAM changes. Set the Flipper clock before saving observations; an invalid clock produces unknown dates, and correcting the clock does not repair old records.

Production data lives under `/ext/apps_data/pet_chip_reader/`. Back it up before changing firmware, replacing the card or deleting app data. Display switches are not privacy controls. Lookup, raw bytes, notes, exports and other views can still reveal data; protect physical access to the Flipper and SD card.
