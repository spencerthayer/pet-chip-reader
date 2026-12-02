# Hardware validation

**Not tested on physical hardware.** No Flipper Zero, reference chip or animal was available during development. Compilation and host tests cannot validate RF range, power, responsiveness on the device, notification output or SD-card fault behavior.

## Equipment

Use a Flipper Zero f7 running the exact target firmware, a known-good microSD card, and lawful reference FDX-B chips with identifiers independently read by a veterinary scanner. Use a temperature-capable reference chip only if temperature is to be assessed. Do not implant or modify a chip for testing.

## Acceptance record

Record firmware version/commit, app SHA256, chip model, reference ID, orientation, distance, SD card and test date. Do not publish an animal's name, notes or chip identifier without permission.

| Check | Expected result | Hardware result |
| --- | --- | --- |
| Start with no chip for 60 seconds | Animation and elapsed time continue; no ID appears; Back cancels | Not tested |
| Stationary reference chip, several orientations | Validated ID matches the reference, including zeroes | Not tested |
| Restart and repeated reads | Worker restarts; automatic rescans suppress the last ID; manual restart allows it again | Not tested |
| Result and details | Allocation code, animal/extra flags and raw bytes match reference | Not tested |
| FDX-A or unrelated card | No false FDX-B identification | Not tested |
| Notification settings | Each enabled LED, vibration and sound output behaves as selected | Not tested |
| Settings and profile edits, app restart | Saved values, first/last dates and history persist | Not tested |
| Invalid/unset RTC | Unknown date is explicit, not a fabricated date | Not tested |
| Remove, fill or write-protect storage | Scanning remains available; save/export errors are visible | Not tested |
| Corrupt/truncate a copy of saved data | Original corrupt file is preserved; app reports error | Not tested |
| Interrupt profile replacement, restart | Recoverable copy is preserved; no silent data replacement | Not tested |
| CSV/JSON with quotes, commas and line breaks | Export parses and retains values | Not tested |
| Delete cancel, then confirm | Cancel retains profile; confirmation deletes the selected profile | Not tested |
| Exit while scanning, repeat launch | RF stops and app releases resources without crash | Not tested |

For range characterization, test reference chips outside an animal first. Keep the antenna still for at least three seconds at each position. Document failures as well as reads. Do not infer absence of a chip from a failed scan or infer signal strength from animation.

Follow the [installation guide](install.md) before testing. Use a veterinary scanner if an animal requires reliable identification. Temperature, if displayed, is not a diagnosis or a substitute for a clinical thermometer.
