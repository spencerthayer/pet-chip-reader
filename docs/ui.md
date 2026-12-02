# Screens and controls

![Illustrated scanning, result and actions screens](ui.svg)

These are illustrations of the 128×64 layout, not captured device screenshots. The example identifier is synthetic. Actual font rendering, clipping and button placement still require hardware validation.

## Scan and result

Home offers **Scan FDX-B**, **Pet profiles**, **Scan history**, **Settings**, and **Help / storage status**. Use Up/Down and OK to select. Back returns to the prior screen; Back at home exits.

During scanning, animation and elapsed seconds show activity. The active backend and requested carrier are displayed, not a proximity meter. Hold close and still. Left cancels; Right restarts; Back also cancels. Continuous mode has no total timeout; disabling it selects a 30-second attempt. Automatic frequency switching has a separate dwell timer and tears down acquisition/carrier between sessions.

Automatic mode stays on a promising frequency beyond its normal dwell while signal/frame progress is recent. Coarse signal-only holds are bounded to avoid locking onto desk noise; valid decoded frames renew the read attempt. Alternation resumes after progress is lost. No transmit-power boost is applied.

With LED enabled, scanning blinks blue. Yellow marks qualifying signal activity or a partial decoded frame, neither of which establishes a valid chip identification. Noise can trigger yellow; it is not a proximity measurement. Green is reserved for the bounded success flash after repeated matching-frame validation and an accepted identifier. Scanning never blinks green for partial frames. Cancellation, errors, switching and exit stop the app-owned blink. Vibration and sound remain independent.

With Sound enabled, entering yellow plays a quiet 131 Hz, 100 ms low-pitched beep. With Vibration enabled, it also gives a 25 ms tap. This occurs once per signal onset, at most once every two seconds; noise-triggered yellow can also trigger this feedback. A validated read plays a rising C5/E5/G5 melody and a 250 ms vibration. Sound, vibration and LED switches remain independent, and system notification settings still apply. The built-in speaker cannot reproduce deep bass.

A validated result shows the chip ID (or the configured hidden-ID label), allocation information and actions. A saved pet name can replace the result heading. Left restarts; Right opens Actions. Actions includes details/raw data, the AAHA URL, save/open profile and scan again. When auto resume is on, open Actions within the three-second result interval to stop automatic scanning.

Details scroll through decoded fields, raw bytes and saved profile dates/notes. Temperature is shown only if recognized by the firmware and applicable to the tag. Lookup displays an offline URL and the chip ID for manual use on a phone or computer. It does not send the ID anywhere.

## Profiles, history and settings

Pet profiles opens saved names or IDs. A profile offers details, name editing, notes editing, lookup and confirmed deletion. Deleting a profile also deletes its saved scan observations. Scan history lists recent saved IDs newest first; select an observation for its details and date.

Settings uses Left/Right to change values; OK cycles a setting or activates an action row. Original switches are saved with the local database; scanner configuration is saved separately. Sound defaults on for new settings; existing saved preferences are retained:

| Option | Default | Effect |
| --- | --- | --- |
| Continuous scan | On | Scan until a validated result or cancellation. Off uses a 30-second attempt. |
| Auto resume | Off | Restart scanning three seconds after a result. |
| Suppress duplicates | On | Suppress repeat detection of the last ID during automatic rescans. |
| Vibration / Sound / LED | On / On / On | Independent detection notification switches. |
| Auto save scans | On | Save profiles and history on detection. |
| Show full ID | On | Show full identifier on the result/details screens. |
| Show decoded fields | On | Show allocation, flags and applicable temperature details. |
| Show pet names | On | Show saved names where configured. |
| Scanner backend | Firmware | Retained 125 kHz compatibility worker or application-owned Native worker. |
| Native carrier | 134200 Hz | Native FDX-B (134200 requested) or Standard (125000 requested). Changing it explicitly selects Native. |
| Auto switching | Off | When enabled, selects Native Automatic, starting at 134200 then alternating 125000 Hz. |
| Auto dwell | 5 seconds | Select 5, 10 or 15 seconds per frequency before switching. |
| Diagnostics | Off | Opt-in counters and diagnostic view/export; no ISR file logging. |

When Diagnostics is enabled before scanning, terminal scan snapshots are saved automatically after hardware cleanup. `diagnostics.txt` keeps the latest attempt; `diagnostics-last-read.txt` separately keeps the latest validated read so a later cancellation cannot replace it. Existing exports use recoverable replacement and backups. After reopening the app, View scan diagnostics loads the saved validated read, or the latest attempt if none exists. Export with no scan in the current session leaves those files untouched instead of writing an empty session report.

The scanner settings use a separate versioned file; the original database/settings format is unchanged. **View scan diagnostics** shows the current/last scan. **Export scan diagnostics** writes `diagnostics.txt` in the app data directory or displays a storage error. Build SDK identity and runtime firmware identity are separate. Requested/carrier calculations are not physical measurements. Unavailable measurements are explicitly marked unavailable. Busy or unsupported native hardware produces an error; choose Firmware Compatibility manually instead of a silent fallback.

These display switches are not privacy protection or access controls. Lookup, raw data, names/notes, exports and other screens can still reveal data. Use physical control of the Flipper and SD card to protect records.

**Export history** selects CSV or JSON and displays the output path or error. **Clear scan history** requires confirmation and keeps profiles. **Help / storage status** explains scanning limits, capacity, device-clock dates and unsaved/locked storage status.
