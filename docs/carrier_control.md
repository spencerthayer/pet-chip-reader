# Standalone carrier and acquisition

## Feasibility and pinned sources

The target remains unmodified Momentum mntm-012, API 87.1, source [`e1784e7418d8b074e971983ceb6fef0f37e52ae4`](https://github.com/Next-Flip/Momentum-Firmware/tree/e1784e7418d8b074e971983ceb6fef0f37e52ae4). Export evidence comes from the checksum-locked SDK's `targets/f7/api_symbols.csv`, not merely header declarations. See [SDK export report](sdk_exports.md).

Reference paths at that revision:

- [`targets/f7/furi_hal/furi_hal_rfid.c`](https://github.com/Next-Flip/Momentum-Firmware/blob/e1784e7418d8b074e971983ceb6fef0f37e52ae4/targets/f7/furi_hal/furi_hal_rfid.c): carrier, comparator, capture and cleanup.
- [`lib/lfrfid/lfrfid_worker_modes.c`](https://github.com/Next-Flip/Momentum-Firmware/blob/e1784e7418d8b074e971983ceb6fef0f37e52ae4/lib/lfrfid/lfrfid_worker_modes.c): pulse filtering, pairing, dictionary input and repeated-frame validation.
- [`lib/lfrfid/protocols/protocol_fdx_b.c`](https://github.com/Next-Flip/Momentum-Firmware/blob/e1784e7418d8b074e971983ceb6fef0f37e52ae4/lib/lfrfid/protocols/protocol_fdx_b.c): unchanged CRC/control bits and microsecond windows.
- [Unleashed ASK134 reference](https://github.com/DarkFlippers/unleashed-firmware/blob/789ec24e18b20f4bba9fd0873ce5f668b832bcb0/lib/lfrfid/lfrfid_worker_modes.c): `ask_134` selects `furi_hal_rfid_tim_read_start(134200, 0.5)`; ordinary ASK uses `(125000, 0.5)`. Its HAL and FDX-B decoder also contain capture-origin and duty-bias changes absent from pinned Momentum. See [full comparison](adaptive_scanning.md). The app does not import Unleashed's enum or require its firmware.
- [Official RFID HAL comparison](https://github.com/flipperdevices/flipperzero-firmware/blob/be4fb60ebd1a37e6c7217093f7038694196e1723/targets/f7/furi_hal/furi_hal_rfid.c): source investigation only, not physical validation.

## Timer calculation, not measurement

The exported signature is `void furi_hal_rfid_tim_read_start(float freq, float duty_cycle)`. HAL enables TIM1, configures its complementary CH1 output and the established antenna pins, then starts PWM. Its zero-initialized timer configuration gives prescaler zero and up-counting. With the normal 64 MHz timer clock:

```text
ARR = uint32_t((float(SystemCoreClock) / float(requested_hz)) - 1)
CCR1 = uint32_t(float(ARR) * 0.5f)
calculated_hz = timer_clock_hz / ((PSC + 1) * (ARR + 1))
```

| Requested | PSC | ARR | CCR1 | Calculated with 64 MHz |
| --- | --- | --- | --- | --- |
| 125000 Hz | 0 | 511 | 255 | 125000 Hz |
| 134200 Hz | 0 | 475 | 237 | 134453.7815 Hz |

The HAL truncates rather than rounding the period to the nearest integer. The native worker preserves its `0.5f` duty argument, pin configuration and electrical operating scheme. The compare value uses ARR, not ARR+1; it is not an independently calibrated 50% physical waveform. No register retuning, antenna power change or compensation for antenna resonance is performed. Clock assumptions and calculated values are diagnostics, not oscilloscope results. Physical frequency, stability and amplitude are **not measured**.

## Signal path

```text
TIM1 PWM -> standard LF antenna drive -> transponder modulation
 -> comparator COMP1 -> TIM2 capture CH3/CH4 -> HAL interrupt callback
 -> application pulse buffer -> worker-thread timing input
 -> exported ProtocolDict -> firmware FDX-B decoder
 -> identical repeated decoded bytes -> application result
```

`furi_hal_rfid_tim_read_capture_start(callback, context)` owns comparator enabling and TIM2 capture setup. TIM2 uses prescaler 63, a 32-bit period and internal timer clock. At 64 MHz each capture count is one microsecond. CH3 falling capture reports `level=true` with positive-pulse width; CH4 rising capture reports `level=false` with whole-period duration and resets the timer. The application must not mistake that second value for the low-pulse duration: the low duration is period minus positive width. This is interrupt-driven acquisition. Despite the firmware ISR's historical `dma` name, the read-capture path does not start DMA; the exported DMA API is for emulation and is not used.

Firmware-style noise filtering rejects durations at or below 16 microseconds and discards the paired edge when necessary. Acquisition loss must reset partial pairing and decoder/repeated-frame state rather than combining samples across a gap. The ISR does no decoding, SD writes or formatted logging.

The decoder's nominal short/long intervals are 128/256 microseconds with 60-microsecond jitter windows. Changing only TIM1 carrier does not change TIM2 capture units. At 134.2 kHz an RF/32 bit is approximately 238.45 microseconds (half approximately 119.23), inside the existing windows. No decoder window, CRC, control-bit or repeated-frame requirement is relaxed. An accepted decoder frame alone is not yet the worker's validated result.

## Ownership and limitations

The app never runs both scanner backends together and never changes TIM1 under an active firmware worker. Frequency switching stops capture and carrier, releases hardware, then starts a fresh session. HAL capture stop disables COMP1, unregisters TIM2's ISR and disables TIM2's bus. Carrier stop disables TIM1; pin reset restores the firmware idle pin arrangement. Worker teardown must join before freeing the capture buffer, callback context or dictionary.

There is no exported universal RFID mutex or fallible HAL reservation API. The native implementation uses the pinned HAL's peripheral/bus state and firmware application execution model; these checks are not a cross-firmware reservation protocol for arbitrary concurrent private hardware users. Busy peripherals must produce an explicit error, not reset another owner's hardware. The carrier HAL functions return `void`; failure paths in application preflight are testable, but hardware faults are not reported through a HAL error return. See implementation evidence for the exact acquisition boundary.

Native hardware behavior remains experimental. Auto Detect begins with the firmware125 path unless prior validated reads prefer another configuration. Native125 is retained as the acquisition control for the [controlled hardware comparison](hardware_validation.md). Neither a higher requested frequency nor successful compilation demonstrates longer range.

## Bounded automatic switching

The minimum dwell defaults to5seconds. Only decoder-accepted frames extend it, until2seconds after the most recent exported frame observation and never beyond minimum+5seconds. Raw pulse noise cannot postpone switching. Firmware exposes only a first-frame callback, not every subsequent frame. Pending reception is processed before dwell decisions; public APIs do not expose partial-frame synchronization. Four matching frames still stop immediately. Cancellation, timeout and overflow recovery take priority; switching/recovery discards incomplete decoder/repeat state.

Auto Detect starts firmware125 when cold, then native134200, alternating until identification/cancellation. A validated-success majority may change the first configuration. Advanced native-only alternation begins at125000. No broad sweep, private timing correction or decoder replacement is introduced. See [policy and feedback limits](adaptive_scanning.md).

There is no supported read-HAL power boost. Standard drive and duty0.5 remain unchanged. Holds and frequency selection are software policy, not measured RF improvements.
