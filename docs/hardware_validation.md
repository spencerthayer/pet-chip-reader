# Hardware validation

**Firmware125 reads are reported; native134.2 reads failed. The new Unleashed Animals path still requires hardware retesting.** The scan screen's rel % is a chip bit-timing score from ADC channel 14, not a distance. Amplitude did not work: on one Flipper the pin swung across its full range while moving over a cat and looked the same as an empty desk with the chip directly under it. Timing did. In that search, crossings of the comparator level (1212 counts) in the two bursts with decoder frames were 107–262 µs apart, matching FDX-B half-bit and bit spacing at 125 kHz (128 and 256 µs). Motion crossings were irregular, about 45 µs apart. Each burst scores good² / gaps, where good gaps are within 0.2 half-bits of 1 or 2 half-bits. No desk or hand burst (162, carrier only and reader) scored above 0.8; 0% is 1.0 and 100% is 6.0, smoothed over 300 ms. Replaying that search, the meter stayed at 0–6% away from the chip and climbed to 55% over the five seconds before the read. It also rose to 29–40% for a few seconds early in the search, which may have been a pass near the chip or a false positive. This is one Flipper, one cat and one search. Diagnostics record the percentage and the last burst score.

 A reviewer reports dog-chip success in the app's current125 firmware mode and consistently fast built-in Unleashed Animals reads, but native failures. The dedicated unlshd-095/API88.26 build now uses firmware Animals ASK134 at134200 for launch, Scan Pet, restart and resume, addressing the mode mismatch without claiming measured improvement. Momentum's firmware125 path is unchanged. Prior USB UI/checksum checks do not establish carrier frequency, field amplitude or comparative reliability.

## Connected-device no-tag smoke test

On Momentum development `d3f89dfe`, API 87.1, the initial scan was blocked because the release SDK's FDX-B enum index selected FDX-A. Runtime descriptor-name selection corrected startup. The updated FAP passed checksum readback and the following no-tag tests through the actual device UI and exported diagnostics:

| Mode | Scan duration | Capture events | Overruns | Frequency switches |
| --- | --- | --- | --- | --- |
| Firmware compatibility 125 kHz | 22342 ms | Not exposed | Not exposed | 0 |
| Native 125000 Hz | 23578 ms | 86906 | 0 | 0 |
| Native 134200 Hz request, after manual restart | 6721 ms | 36222 | 0 | 0 |
| Automatic, five-second dwell | 12637 ms | 21309 | 0 | 2 |

These prior no-tag runs reported no initialization/acquisition error and complete cleanup. A native start/cancel/exit returned the loader to idle. Decoder events and validated detections were zero; capture events may be noise. Requested134200 calculated to134453.782Hz, not a measured frequency. These were earlier native-only automatic tests, not adaptive Auto Detect validation.

### Adaptive revision connected-device checks

The adaptive FAP was installed with SHA256 readback on Momentum development `d3f89dfe`, API87.1 (not the exact pinned release). USB framebuffers confirmed Scan Pet, the nontechnical searching screen, Advanced mode/dwell controls, cancellation and immediate restart. Entering the shorter Advanced list initially exposed a stale SDK viewport; explicit selection reset corrected it, with a regression assertion.

| Attempt without controlled transponder placement | Duration | Captures | Accepted frames | Switches | Cleanup |
| --- | --- | --- | --- | --- | --- |
| Auto Detect,5second minimum |18178ms |40076 native events |0 |3 |Complete |
| Manual native125 control |21855ms |85938 |0 |0 |Complete |

Auto diagnostics recorded two firmware125 and two native134200 sessions, interleaved without overlap, no overruns and no initialization/acquisition errors. Native125 also reported zero overruns/errors. After restart/cancel/exit the loader reported no app running. The original saved manual mode,15second dwell and diagnostics setting were restored. Capture activity is not chip evidence. These checks do not establish successful native125 parity, physical frequency, sound amplitude, improved range or resolution of the cat's discrepancy.

### Version 1.4 launch and settings checks

On connected Momentum development `d3f89dfe`, API87.1, production1.4 started scanning immediately from an existing PSC1 configuration. Back cancelled to home. Scan on launch Off persisted in PSC2 and the next launch opened home; setting it On again persisted and the next launch started scanning. Prior strategy/dwell/Diagnostics bytes were retained and the production pet database hash did not change. The terminal scan report showed firmware125, zero switches, zero detections, no initialization/acquisition error and complete cleanup.

Twenty screenshots were captured on Momentum using a separate documentation-only FAP, synthetic Milo/985000000000123 and an isolated data directory. Their Firmware125 labels are Momentum-specific. No RFID worker or detection notifications ran for those captures. Production settings and pet data were unchanged by capture; the documentation FAP was removed afterward. Production1.4 was left installed with Scan on launch On and the loader idle. The cat was unavailable; physical retesting of1.3/1.4 remains deferred.

## Equipment and safe setup

Use a Flipper Zero f7 running exact pinned unmodified Momentum mntm-012 or Unleashed unlshd-095 firmware with its matching FAP, a known-good microSD card, known-good **loose** FDX-B transponders independently identified by a veterinary scanner, an oscilloscope and a non-contact inductive pickup loop. Keep results from the two firmware targets separate. Do not begin with implanted chips. Use a temperature-capable reference chip only if temperature is to be assessed. Do not implant, write, emulate or modify a chip for testing.

Fix the pickup loop, probe attenuation, scope input impedance, timebase, transponder jig and Flipper position. Measure inductively without probing antenna terminals or loading the resonant circuit. Keep metals and interfering readers away. Record environmental conditions, battery level and scope calibration. Do not increase drive, duty cycle, supply voltage or antenna current.

## Controlled configurations

1. A: Firmware reader: Momentum ASKOnly at 125000 Hz, or Unleashed Animals ASK134 at 134200 Hz. Also retain the built-in Unleashed Animals result as a separate comparison.
2. B: Standard Native,125000Hz. On Momentum, establish parity with A before interpreting frequency effects.
3. C: FDX-B Native,134200Hz requested.
4. D: Auto Detect, cold preferences followed by learned preferences. Retain successes and failures.

Use Advanced > Scan strategy > Run selected strategy for A/B/C/D. Scan Pet uses continuous firmware A for its target, not adaptive D. On Momentum, A/B compare firmware/native acquisition at125000Hz; on Unleashed, compare A/C at134200Hz before attributing differences to carrier frequency. Reset only learned preferences through confirmation before cold D trials; do not delete profiles. Enable Diagnostics before each trial. No broad sweep is implemented without characterized safety and measured benefit.

First measure carrier with no transponder in each mode. Expected calculated values at a 64 MHz timer clock are 125000 and approximately 134453.78 Hz, not exactly the requested 134200 Hz. Record measured frequency, min/max over a scan, waveform and relative pickup amplitude with the loop unchanged. A calculation is not a measurement. Compare amplitude only within that fixed setup; it is not antenna current or absolute radiated field strength.

First compare firmware/native acquisition at the same requested carrier (A/B on Momentum, A/C on Unleashed), then compare the native carriers. Use the same transponder IDs, positions, orientations, distances and scan durations. At each fixed configuration/position run at least 20 ten-second attempts; retain failures, successful/total count and time to first validated detection. Report median and range of successful times separately from failures. Reposition by a fixed jig increment to find the maximum distance with at least 19/20 reads, and repeat for three orthogonal orientations. Record the criterion, not only the longest isolated read.

Repeat start/cancel/restart and app exit/relaunch at least50times per mode, including stabilization, switching and capture. Check ordinary firmware RFID operation after each group. With no chip, Auto Detect should alternate the target's firmware reader/native134.2 without a false result. Partial accepted-frame progress can extend the configured dwell by at most5seconds; raw activity cannot. Use diagnostic session counts and the pickup scope to check transitions. Test timeout and manual cancellation separately.

Busy-peripheral checks belong in mocks rather than intentional live ownership conflicts. Errors must not reset another owner's hardware. Antenna efficiency at134.2 may be lower; measure, do not infer. Record actual carrier and repeatable read/lifecycle results before advertising native RF validation.

## Pin capture: is there a chip signal on the receive pin?

Use **Advanced > Pin capture (raw ADC)** to collect data for checking or retuning the rel % score on the Flipper being tested. Run the rows in order: 1 (carrier off), 2 (no chip, desk, nothing metal within 30 cm), 3 (palm flat on the back), then 4 (search an animal as with Scan Pet until it reads; the row records the whole search and 3 seconds at the found spot), then 5 to 9 with one loose reference chip centred under the back at 0, 1, 2, 3 and 5 cm on spacers. The analyzer splits search bursts by whether the decoder was accepting frames and reports each group's bit-timing score and the share of bursts above the 0% floor. Keep the same chip orientation for every distance. Repeat rows 2 and 5 at the end to check drift. Note the battery level and whether a cat was used instead of a loose chip. Any control burst scoring above 1.0 is a false positive at the current floor.

Copy `apps_data/pet_chip_reader/pin_capture.csv` to a computer and run `python3 scripts/analyze_pin_capture.py pin_capture.csv`. For each source (carrier only, Scan Pet reader) and condition it prints medians of steady bursts: percentiles, low-rail burst share, raw spread, envelope spread after averaging one carrier period, carrier ripple, effective sample rate, the rel % bit-timing score, the share of bursts above its floor, and validated reads. It also states, per source, whether the chip-distance rows' envelope spread stands out from the no-chip and hand controls (`visible`, `absent`, `inconclusive`). A low-rail share in the reader rows but not the carrier-only rows points to the comparator capture or firmware worker, not the carrier.

## Acceptance record

Record firmware version/commit, app SHA256, chip model, reference ID, orientation, distance, SD card and test date. Do not publish an animal's name, notes or chip identifier without permission.

| Check | Expected result | Hardware result |
| --- | --- | --- |
| Start with no chip for 60 seconds | Animation and elapsed time continue; no ID appears; Back cancels | Not tested |
| Stationary reference chip, several orientations | Validated ID matches the reference, including zeroes | Not tested |
| Restart and repeated reads | Worker restarts; automatic rescans suppress the last ID; manual restart allows it again | Not tested |
| Result and details | Allocation code, animal/extra flags and raw bytes match reference | Not tested |
| FDX-A reference chip (Momentum: Scan Pet; Unleashed: Native 125k and Scan Pet) | Ten-character ID matches a reference reader; no FDX-B identification | Not tested |
| Unrelated card | No false FDX-B or FDX-A identification | Not tested |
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

## Reproducible benchmark collection

The app exports terminal diagnostics only after hardware cleanup. For each attempt, copy `apps_data/pet_chip_reader/diagnostics.txt` to a uniquely named local file before the next scan. It contains per-configuration duration, session counts and exported decoder evidence. Preserve that original alongside firmware/app checksum and scope recordings. Successful-read backup is useful, but cannot replace keeping every failed attempt.

Record one trial per exported snapshot with Python3.9+:

```sh
python3 scripts/benchmark.py trials.csv --capture trial-A-01.txt \
  --configuration A --attempt A-01 --orientation flat --distance-mm 1 \
  --reference-match yes
python3 scripts/benchmark.py trials.csv
```

For Unleashed firmware Animals snapshots, use `--configuration A134` and an independent CSV instead of `A`; `A` specifically validates the Momentum125000 snapshot label. Native B/C and adaptive D retain their existing labels.

`--reference-match yes` requires independently comparing the displayed ID against the reference scanner/tag record. Otherwise leave `unknown`, or use `no` for a mismatch. Optional `--measured-hz` and `--relative-amplitude` accept actual scope/pickup readings only; omit them without instruments. Calculated frequencies must never be entered as measurements. The script validates the strategy, rejects duplicate trial IDs, records firmware and available frame counts, and summarizes attempts, app-validated detections, independent reference matches, successful median/range, errors and incomplete cleanup. Failed reads have no invented detection time. CSV files and snapshots may be sensitive.

Use the same jig/orientations/distances, ten-second attempts, at least20trials per position/configuration, and record all failures. Interleave A/B/C/D to reduce ordering effects. Separate firmware targets and cold/learned D sets using distinct CSVs; reset learning only before cold sets. A three-second target is an engineering goal, not a measured guarantee. If firmware succeeds but native at the same carrier fails, investigate acquisition first. If native125 succeeds but native134 fails, measure carrier/amplitude and compare accepted-frame evidence. A native frame count of zero cannot distinguish absent response, synchronization failure and CRC failure because the public decoder exposes only accepted frames.
