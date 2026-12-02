# Screens and controls

![Illustrated scanning, result and actions screens](ui.svg)

These are illustrations of the 128×64 layout, not captured device screenshots. The example identifier is synthetic. Actual font rendering, clipping and button placement still require hardware validation.

## Scan and result

Home offers **Scan FDX-B**, **Pet profiles**, **Scan history**, **Settings**, and **Help / storage status**. Use Up/Down and OK to select. Back returns to the prior screen; Back at home exits.

During scanning, the chip/wave animation advances and elapsed seconds are shown. The instruction is to hold still for three seconds at very close range. Left cancels; Right restarts. Back also cancels. There is no signal meter. Continuous mode has no timeout. Disabling it selects a 30-second attempt.

A validated result shows the chip ID (or the configured hidden-ID label), allocation information and actions. A saved pet name can replace the result heading. Left restarts; Right opens Actions. Actions includes details/raw data, the AAHA URL, save/open profile and scan again. When auto resume is on, open Actions within the three-second result interval to stop automatic scanning.

Details scroll through decoded fields, raw bytes and saved profile dates/notes. Temperature is shown only if recognized by the firmware and applicable to the tag. Lookup displays an offline URL and the chip ID for manual use on a phone or computer. It does not send the ID anywhere.

## Profiles, history and settings

Pet profiles opens saved names or IDs. A profile offers details, name editing, notes editing, lookup and confirmed deletion. Deleting a profile also deletes its saved scan observations. Scan history lists recent saved IDs newest first; select an observation for its details and date.

Settings uses Left/Right to switch values and OK for action rows. All switches are saved with the local database:

| Option | Default | Effect |
| --- | --- | --- |
| Continuous scan | On | Scan until a validated result or cancellation. Off uses a 30-second attempt. |
| Auto resume | Off | Restart scanning three seconds after a result. |
| Suppress duplicates | On | Suppress repeat detection of the last ID during automatic rescans. |
| Vibration / Sound / LED | On / Off / On | Independent detection notification switches. |
| Auto save scans | On | Save profiles and history on detection. |
| Show full ID | On | Show full identifier on the result/details screens. |
| Show decoded fields | On | Show allocation, flags and applicable temperature details. |
| Show pet names | On | Show saved names where configured. |

These display switches are not privacy protection or access controls. Lookup, raw data, names/notes, exports and other screens can still reveal data. Use physical control of the Flipper and SD card to protect records.

**Export history** selects CSV or JSON and displays the output path or error. **Clear scan history** requires confirmation and keeps profiles. **Help / storage status** explains scanning limits, capacity, device-clock dates and unsaved/locked storage status.
