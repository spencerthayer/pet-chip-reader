# Screens and controls

![Illustrated scanning, result and actions screens](ui.svg)

Illustrations of the128x64 layout, not device screenshots. The example ID is synthetic. Actual fonts and layout require device inspection.

## Scan and result

Home offers **Scan Pet**, **Saved Pets**, **History**, **Settings**, and **Help / storage status**. Use Up/Down and OK. Back returns; Back at home exits.

Scan Pet always starts Auto Detect. The normal scanning view shows activity animation, elapsed seconds and “Hold close and still”, not changing frequencies or a proximity meter. Hold still for at least three seconds per position and move slowly between stops. Left/Back cancels; Right restarts. Continuous off limits the whole attempt to30seconds.

Cold Auto Detect begins firmware125, tries native134.2 if unproductive and alternates. Recent accepted frames get bounded extra dwell; raw noise cannot hold a carrier. Learned validated successes may change the first configuration. See [automatic policy](adaptive_scanning.md).

Blue LED means scanning. Yellow means coarse activity or a decoder-accepted frame, neither a fully validated identity nor a proximity measurement. Noise may trigger yellow. Green, the C5/E5/G5 melody and250ms vibration occur only after an accepted repeated-frame result. Cancellation/error/switch/exit stops the app-owned blink. Sound/vibration/LED switches and system notification settings apply independently. Raw activity no longer beeps or vibrates.

A validated result shows the complete ID (unless hidden), allocation information and saved name if available. OK opens Details/Actions; Right scans again. Auto resume waits3seconds; open Details/Actions to stop it.

Details scroll through decoded fields, raw bytes and saved profile dates/notes. Temperature is shown only if recognized by the firmware and applicable to the tag. Lookup displays an offline URL and the chip ID for manual use on a phone or computer. It does not send the ID anywhere.

## Profiles, history and settings

Saved Pets opens names or IDs. Each profile shows the ID in large two-line digits; Actions offers details, editing, lookup and confirmed deletion. Deleting a profile also deletes its saved scan observations. History lists recent saved IDs newest first.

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
| Advanced / diagnostics | Auto Detect test strategy | Technical controls described below. |

When Diagnostics is enabled before scanning, terminal scan snapshots are saved automatically after hardware cleanup. `diagnostics.txt` keeps the latest attempt; `diagnostics-last-read.txt` separately keeps the latest validated read so a later cancellation cannot replace it. Existing exports use recoverable replacement and backups. After reopening the app, View scan diagnostics loads the saved validated read, or the latest attempt if none exists. Export with no scan in the current session leaves those files untouched instead of writing an empty session report.

Advanced includes **Scan strategy** (Auto Detect, Firmware125, Native125, Native134.2, Native alternating), **Minimum dwell** (5/10/15seconds), **Diagnostics**, **Run selected strategy**, diagnostic view/export and confirmed **Reset learned preferences**. Setting a manual strategy affects Run selected strategy, not Scan Pet. Manual tests show the requested active carrier/backend; normal Auto does not.

Scanner configuration is a separate versioned file; the original profile/history format is unchanged. Learning is another checksummed file with at most16 accepted results, saved even when profile autosave is off. Reset deletes no pets or history. Corrupt preferences remain preserved/RAM-only until explicitly reset.

Diagnostics distinguish firmware first-frame callbacks from native per-frame counts; missing CRC-failure/synchronization/RSSI data is unavailable, never zero-confidence or a synthetic quality score. Requested/calculated frequencies are not measurements. Unsupported hardware reports an explicit error. View/export remains under Advanced.

These display switches are not privacy protection or access controls. Lookup, raw data, names/notes, exports and other screens can still reveal data. Use physical control of the Flipper and SD card to protect records.

**Export history** selects CSV or JSON and displays the output path or error. **Clear scan history** requires confirmation and keeps profiles. **Help / storage status** explains scanning limits, capacity, device-clock dates and unsaved/locked storage status.
