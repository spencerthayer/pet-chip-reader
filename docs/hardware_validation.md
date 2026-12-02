# Hardware validation

**RF carrier generation and physical transponder detection remain unverified.** On a connected Flipper running Momentum API 87.1, USB framebuffer inspection confirmed Sound changing Off/On with Left and OK, and scanner dwell changing 5/10 seconds while retaining selection. The updated FAP was installed with checksum readback. These UI checks do not validate carrier frequency, range, notification audio, SD fault handling or chip detection. The RF comparison and broader acceptance checks below remain pending.

## Connected-device no-tag smoke test

On Momentum development `d3f89dfe`, API 87.1, the initial scan was blocked because the release SDK's FDX-B enum index selected FDX-A. Runtime descriptor-name selection corrected startup. The updated FAP passed checksum readback and the following no-tag tests through the actual device UI and exported diagnostics:

| Mode | Scan duration | Capture events | Overruns | Frequency switches |
| --- | --- | --- | --- | --- |
| Firmware compatibility 125 kHz | 22342 ms | Not exposed | Not exposed | 0 |
| Native 125000 Hz | 23578 ms | 86906 | 0 | 0 |
| Native 134200 Hz request, after manual restart | 6721 ms | 36222 | 0 | 0 |
| Automatic, five-second dwell | 12637 ms | 21309 | 0 | 2 |

All four runs reported no initialization/acquisition error and complete cleanup after cancellation. A further native start/cancel/exit returned the device loader to no application running. **No transponder was present**: decoder events and validated detections remained zero. Capture events may be noise and do not prove tag reception, antenna field amplitude or actual carrier frequency. Requested 134200 Hz calculated to 134453.782 Hz; no oscilloscope measurement was performed. This smoke test does not qualify native mode as a validated pet-chip reader or justify changing the firmware compatibility default.

## Equipment and safe setup

Use a Flipper Zero f7 running the exact pinned unmodified Momentum firmware, a known-good microSD card, known-good **loose** FDX-B transponders independently identified by a veterinary scanner, an oscilloscope and a non-contact inductive pickup loop. Do not begin with implanted chips. Use a temperature-capable reference chip only if temperature is to be assessed. Do not implant or modify a chip for testing.

Fix the pickup loop, probe attenuation, scope input impedance, timebase, transponder jig and Flipper position. Measure inductively without probing antenna terminals or loading the resonant circuit. Keep metals and interfering readers away. Record environmental conditions, battery level and scope calibration. Do not increase drive, duty cycle, supply voltage or antenna current.

## Controlled three-configuration comparison

1. Firmware Compatibility: firmware worker, requested 125000 Hz.
2. Standard Native: application-owned acquisition, requested 125000 Hz.
3. FDX-B Native: application-owned acquisition, requested 134200 Hz.

First measure carrier with no transponder in each mode. Expected calculated values at a 64 MHz timer clock are 125000 and approximately 134453.78 Hz, not exactly the requested 134200 Hz. Record measured frequency, min/max over a scan, waveform and relative pickup amplitude with the loop unchanged. A calculation is not a measurement. Compare amplitude only within that fixed setup; it is not antenna current or absolute radiated field strength.

Then compare configurations 1 and 2 before evaluating configuration 3. This controls for acquisition regressions independently of carrier changes. Use the same transponder IDs, positions, orientations, distances and scan durations. At each fixed configuration/position run at least 20 ten-second attempts; retain failures, successful/total count and time to first validated detection. Report median and range of successful times separately from failures. Reposition by a fixed jig increment to find the maximum distance with at least 19/20 reads, and repeat for three orthogonal orientations. Record the criterion, not only the longest isolated read.

Repeat start/cancel/restart and app exit/relaunch at least 50 times in each mode, including cancellation during stabilization, frequency switching and active capture. Verify the ordinary firmware RFID app reads its reference tag after each group. Test Automatic with no chip for several full 134.2/125 kHz cycles; correlate diagnostic switches with the scope and ensure the requested frequency label matches the active session. Test total timeout and manual cancellation independently of dwell expiry.

For initialization failure checks, use controlled test builds/mocks rather than deliberately conflicting live peripheral owners. A busy peripheral must cause an explicit error and must not reset another application's hardware. No native mode becomes the default until measured carrier and repeatable detection/lifecycle tests pass. Flipper's antenna is tuned near 125 kHz; 134.2 kHz can reduce efficiency. Report the net measured result, including regressions; do not infer improved range from frequency alone.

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
