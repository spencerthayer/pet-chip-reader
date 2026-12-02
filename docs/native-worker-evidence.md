# Native worker source evidence

Inspected before native worker implementation on 2026-12-01.

## Pinned firmware

Target Momentum `mntm-012`, commit `e1784e7418d8b074e971983ceb6fef0f37e52ae4`, SDK API 87.1. Sources inspected directly with `git show` from `/tmp/pet-chip-momentum`:

- `targets/f7/furi_hal/furi_hal_rfid.c`: `tim_read_start(float,float)` enables TIM1, uses `Autoreload = (SystemCoreClock / freq) - 1`, prescaler zero, `CompareValue = Autoreload * duty_cycle`, then starts PWM. Calculated frequency must use those integer conversions, not the requested value. No timer registers need application access.
- Capture uses TIM2 at prescaler 63, so its counts are microseconds at the target's 64 MHz timer clock. Its callback gives `true` for positive pulse width and `false` for the whole rising-edge period, not two independent edge durations. `tim_read_capture_start` starts the comparator. `tim_read_capture_stop` stops it, unregisters TIM2's ISR, and disables TIM2. Stop capture before carrier, reset pins last, and only then release callback storage.
- `lib/lfrfid/lfrfid_worker_modes.c`: ASK carrier is 125000 Hz at duty argument 0.5; detector stabilization is 450 ms and field drop is 50 ms. Capture ignores durations <=16 us, drops the following event when the rejected event is positive, and packs width/whole-period pairs. Decoder input is positive width followed by negative `(period - width)`. A completed decoder frame must match the previous bytes three further times (`validate_count = 3`), meaning four equal complete frames, not three total. Decoder is restarted after each unvalidated frame.
- `lib/lfrfid/protocols/protocol_fdx_b.c`: eleven decoded bytes, firmware CRC/control checks, ASK feature, validate count three. Native acquisition must feed this existing dictionary descriptor; it does not duplicate the decoder.
- `targets/f7/api_symbols.csv`: exported `furi_hal_rfid_tim_read_start`, capture start/stop, read stop, pins reset, comparator stop, `furi_hal_bus_is_enabled`, protocol dictionary decoder/data/validation calls, worker lifecycle, and `lfrfid_protocols`. `furi_hal_rfid_init` is explicitly NOT exported. Firmware boot initializes RFID; application must not initialize it again.

## 134.2 kHz reference

Unleashed commit `789ec24e18b20f4bba9fd0873ce5f668b832bcb0`, `lib/lfrfid/lfrfid_worker_modes.c`, ASK134 path: `furi_hal_rfid_tim_read_start(134200, 0.5)`, same 450 ms stabilization and ASK capture/decoder path. This is the primary native carrier reference, not a portable Momentum worker enum. The native backend uses Momentum's exported read HAL directly and retains its 0.5 duty argument.

## Ownership and limits

TIM1 carrier and TIM2 capture are exclusive. Public bus-state checks can refuse already-busy timers without touching them. A process-wide scanner claim prevents overlapping scanner instances. Native checks and timer acquisition are performed in short critical sections. Public APIs expose no system-wide RFID lease, comparator ownership query, or firmware-worker ready/acquire handshake. The firmware compatibility path therefore has a preflight bus check, and neither path can promise coexistence with unrelated background firmware/plugins that ignore foreground app ownership. No private firmware state or register access is used to pretend otherwise.

Firmware worker stop-mode is asynchronous. Stop-thread joins it before freeing or exposing dictionary bytes. Native capture unregisters synchronously before buffers are reset/freed. Carrier changes use complete capture/carrier/pin teardown, a 50 ms field drop, and a fresh carrier/stabilization/capture/decoder session. Buffer overflow invalidates decoder and repeated-match history and restarts the acquisition session, preventing validation across dropped data.

The scanner thread balances exported `furi_hal_power_insomnia_enter/exit` around each scan so timer acquisition is not allowed to enter deep sleep. Native startup rejects a clock other than the pinned 64 MHz because capture prescaler 63 is fixed in firmware. Firmware acquisition, decoder and overrun counters are unavailable through its callback and must be shown as unavailable, not measured zero.

Requested frequency, timer-derived calculated frequency, and physical measurement are distinct. Software diagnostics are calculations/counters only. No measured frequency, physical read, range, or chip compatibility is claimed without hardware evidence.

## Host checks

`python3 tests/test_native.py` builds the actual scanner against deterministic Furi/HAL seams without firmware headers. `python3 tests/test_native.py --firmware-repo /tmp/pet-chip-momentum` additionally extracts the exact pinned firmware FDX-B implementation and bit library with `git show`, compiles them unmodified, and feeds encoder-produced timings through the scanner capture callback and real decoder. Render/storage dependencies alone are stubbed. Real-decoder cases require four matching frames and reject corrupted CRC and control bits. Host seam cases cover carrier calculations, all four modes, five-second switching, timeout/wrap, busy timers and resource-allocation faults, cancellation during each acquisition stage, stop/join/free ordering, dropped-pair noise, changed-frame validation, overflow recovery, repeated scans, and one-shot dictionary-local result delivery. These checks do not measure RF hardware.
