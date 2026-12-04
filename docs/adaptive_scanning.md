# Auto Detect: evidence, policy and limits

Version 1.5 adds a dedicated Unleashed firmware Animals path while retaining Momentum's continuous firmware125 reader for normal scanning. Launch, Scan Pet, restart and automatic resume use Unleashed ASK134 at134200 or Momentum ASKOnly at125000 without adaptive switching. The policy below remains an opt-in Advanced test. Frequency switching can discard incomplete/repeated-frame state. Earlier failure logs recorded one15second firmware session, then12.3seconds native134200, no accepted frames and no HAL errors. This establishes interruption of the proven path, not the physical cause of the failed read.

## Reported discrepancy

The user reports a complete read at125000Hz and no read of the same cat at native134200Hz. A reviewer also reports dog-chip success with the app's current firmware125 mode and consistently fast built-in Unleashed Animals reads, but failure with the app's native modes. These are not controlled comparisons. The new Unleashed build addresses the firmware-mode mismatch by selecting the dedicated Animals worker, not by changing native acquisition or weakening validation. Hardware retesting is required. Native parity, measured carrier, pickup amplitude, reference-ID comparison and repeated detection rate remain outstanding. Antenna detuning is plausible, not an established cause.

## Source comparison

Pinned targets: [Momentum mntm-012, e1784e74](https://github.com/Next-Flip/Momentum-Firmware/tree/e1784e7418d8b074e971983ceb6fef0f37e52ae4), API87.1, and [Unleashed unlshd-095, 9c632776](https://github.com/DarkFlippers/unleashed-firmware/tree/9c6327764c18fc8376b5941aa8bde79fe681fe8f), API88.26. The app uses each target's exported firmware worker for normal scanning and exported HAL capture for experimental native scanning. It does not replace the firmware FDX-B decoder.

| Stage | Pinned Momentum / native app | Pinned Unleashed firmware |
| --- | --- | --- |
| Carrier | Firmware ASKOnly125000; native125000 or134200, HAL duty0.5 | ASK134 selects134200 with the same duty |
| Stabilization |450ms, then decoder/capture |450ms |
| Capture |TIM2 PSC63, microsecond pulse and period; rising-edge ISR resets timer counter |Free-running TIM2 with capture-origin subtraction avoids ISR-latency shortening |
| Input |Reject <=16us; high=pulse, low=period-pulse |Same worker input contract |
| Decoder |Exported pinned FDX-B, 128/256us intervals with60us windows |Additional parallel rise-to-rise period decoder and running duty-bias correction |
| Integrity |Firmware preambles, control bits, CRC16; initial frame plus3 identical11-byte payloads |Validation remains required |
| Switching |Application stops and joins old backend before new session |Dedicated134 mode does not need alternation |

Sources: [Momentum worker](https://github.com/Next-Flip/Momentum-Firmware/blob/e1784e7418d8b074e971983ceb6fef0f37e52ae4/lib/lfrfid/lfrfid_worker_modes.c), [HAL](https://github.com/Next-Flip/Momentum-Firmware/blob/e1784e7418d8b074e971983ceb6fef0f37e52ae4/targets/f7/furi_hal/furi_hal_rfid.c), [FDX-B](https://github.com/Next-Flip/Momentum-Firmware/blob/e1784e7418d8b074e971983ceb6fef0f37e52ae4/lib/lfrfid/protocols/protocol_fdx_b.c); [Unleashed worker](https://github.com/DarkFlippers/unleashed-firmware/blob/9c6327764c18fc8376b5941aa8bde79fe681fe8f/lib/lfrfid/lfrfid_worker_modes.c), [HAL](https://github.com/DarkFlippers/unleashed-firmware/blob/9c6327764c18fc8376b5941aa8bde79fe681fe8f/targets/f7/furi_hal/furi_hal_rfid.c), [FDX-B](https://github.com/DarkFlippers/unleashed-firmware/blob/9c6327764c18fc8376b5941aa8bde79fe681fe8f/lib/lfrfid/protocols/protocol_fdx_b.c). See [SDK pins and separate artifacts](firmware_compatibility.md).

The source investigation found no proven app pulse/period conversion or carrier-duty defect relative to pinned Momentum. Native resets after an accepted frame, and skipping the trailing low duration when the high duration completes a frame, match that worker. No guessed timing offset or relaxed validation was added. Unleashed's internal changes explain why copying just its requested frequency does not reproduce its entire receive pipeline; they do not establish why this cat failed at134.2kHz. Using Unleashed's exported Animals worker retains its receive pipeline without importing another decoder into the app. Native modes remain experimental.

A source-evident policy defect was corrected: repeated, differing valid frames could previously renew the dwell forever. All automatic dwell extensions now have an absolute five-second ceiling beyond the configured minimum. Raw pulse noise no longer extends dwell.

## Observable feedback

| Observation | Native worker | Firmware worker |
| --- | --- | --- |
| Carrier started |HAL call returned; not physical confirmation |Start requested, no independent ready/field measurement |
| Comparator captures |Count and microsecond timing pairs |Private, unavailable |
| Coarse pulse activity |64-pair duty ratio0.2..0.8 |SenseStart/End callbacks |
| Partial synchronization / incomplete frame |Not exposed by public decoder |Not exposed |
| CRC/control failure count |Not exposed |Not exposed |
| Decoder-accepted frame |Count each dictionary success |First SenseCardStart callback only |
| Matching repeats |Native counts; validation unchanged |Private; only final Done exposed |
| Fully validated identifier |Accepted after unchanged repetition checks |Done callback |
| RSSI / measured field amplitude |Unavailable from either reader callback |Unavailable from either reader callback |

Coarse duty-ratio activity can occur on an empty desk. It is feedback, not a quality score, and never chooses a preferred configuration or extends dwell. White activity LEDs may still respond to noise and remain silent. A decoder-accepted frame triggers orange hold-still pulses and quiet rapid chirps, independently controlled by LED and Sound settings. This indication expires two seconds after the latest exported frame event; it is not a proximity estimate or confirmed identity. Green, the success melody and vibration still require a complete repeated-frame-validated identifier. The firmware worker exposes only its first accepted-frame event, so neither its hold-still feedback nor its dwell extension pretends to track later matching frames.

## Selection and dwell

Advanced Auto Detect starts with the learned preferred configuration (the target's firmware reader when cold). Its minimum dwell defaults to5seconds, including450ms stabilization. Accepted frames extend the session until2seconds after the latest exported frame observation, capped at minimum+5seconds. Firmware exposes only the first-frame callback. A full repeated-frame result stops immediately. Scan Pet itself never uses this switching policy.

When unproductive, Auto Detect stops and joins the old backend, drops the field for50ms and clears decoder/repeat/pairing state. Momentum alternates firmware125 and native134200; Unleashed alternates firmware Animals134200 and native125, rather than retrying the same carrier with another backend. A learned native preference can supply the first session. No frame or repeated-data state is shared across configurations or overruns.

Public interfaces do not expose an in-progress partial-frame boundary. The policy therefore cannot promise never to interrupt an unknown incomplete frame. Conservative dwell, accepted-frame grace, processing pending reception before checking dwell and unchanged validation are the available safeguards. Cancellation, total timeout and explicit peripheral errors take priority. Errors are visible, not hidden frequency fallbacks.

Manual controls are under **Settings > Advanced / diagnostics > Scan strategy > Run selected strategy**. Available controls are Firmware134.2k on Unleashed or Firmware125k on Momentum, Native125k, Native134.2k, Native alternating starting125, and Auto Detect. Stable strategy indices are unchanged. The normal scanning screen hides radio details. Advanced test screens and exported diagnostics retain active/requested configuration, calculated timing, per-configuration sessions/durations/counters, terminal state and cleanup outcome.

## Bounded learning

`learning.bin` is independent of `pets.bin` and `scanner.cfg`. Its unchanged checksummed PLR1 codec stores the last16 validated accepted FDX-B reads: original11-byte payload (FDX-B implied), backend, requested carrier, whole-attempt time to first detection, RTC date or0, firmware version and commit. FDX-A reads are not recorded. Firmware mode0 accepts both125000 and134200Hz records without rewriting existing files; its active carrier follows the build target. Majority success count selects the next Advanced starting configuration; ties prefer firmware, then native134, then native125. This is success ordering, not a calibrated success-rate model: failed attempts do not prove a carrier is unsuitable. Every unproductive automatic attempt still explores the alternative. PSC2 settings remain unchanged.

One recoverable write occurs per new accepted result, not per pulse/frame/tick. Automatic duplicate suppression also suppresses learning duplicate results. Learning does not change profile identities or silently remove pets. Missing SD permits RAM learning; missing preferences start cold. A corrupt primary is preserved and locks preference writes, even if a backup exists; a missing primary can recover a valid backup. **Reset learned preferences** requires confirmation, resets only learning, and reports an SD failure rather than claiming persistence. Learning records and backups contain private identifiers even when Auto save profiles is off.

## Hardware limits and deliberate exclusions

Changing PWM frequency is not antenna retuning. Official guidance describes a125kHz-optimized antenna and short animal-chip reading distance; neither antenna Q/bandwidth nor pickup amplitude has been measured here. No public electronic antenna-tuning, receive-gain or safe power-boost control was established in the pinned read APIs. Carrier quantization remains125000 and approximately134453.782Hz for134200 requested at64MHz. TIM2 timing units remain microseconds at both settings.

No broad125..140kHz sweep is implemented. The inspected APIs establish the existing125/134.2 requests, not a characterized safe/beneficial operating sweep. No measured evidence justifies intermediate candidates. No Sub-GHz bypass setting affects this LF antenna or decoder. The app never modifies transmit power, direct timer registers, firmware symbol tables or firmware binaries. It does not flash firmware, write chips or emulate them.

## Verification boundaries

Host tests exercise production worker logic with HAL mocks, synthetic timings through the unmodified pinned FDX-B decoder at both carriers, bounded holds, CRC/control rejection, wrapping clocks, switching/cancellation, repeated starts and cleanup. Core/IO tests cover old PET1/PSC1 compatibility and PLR1 corruption/reset/fault handling. These are not RF trials. See [hardware validation and benchmark collection](hardware_validation.md) for the A/B/C/D procedure. No detection-rate, range or speed improvement is claimed; the reported125/134 discrepancy remains physically unresolved until those trials are performed.
