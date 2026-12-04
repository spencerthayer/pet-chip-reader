# Standalone SDK capability report

Target: Momentum mntm-012, API 87.1. Evidence: `api_symbols.csv` from the SDK whose digest is pinned in `scripts/firmware.lock.json`. A `+` entry is an exported API; declarations alone are insufficient. Final artifact validation uses `STRICT_FAP_IMPORT_CHECK=1` and the SDK's APPCHK. This table is a feasibility report, not an assertion of physical RF performance.

| Required capability | Symbol(s) | Pinned export | Use / alternative |
| --- | --- | --- | --- |
| Carrier and antenna setup | `furi_hal_rfid_tim_read_start(float, float)` | `+` | Native 125000 or 134200 Hz, existing 0.5 duty argument |
| Stop carrier | `furi_hal_rfid_tim_read_stop`, `furi_hal_rfid_pins_reset` | `+` | Stop before releasing callback context |
| Pause/resume PWM | `furi_hal_rfid_tim_read_pause`, `furi_hal_rfid_tim_read_continue` | `+` | Available; not a substitute for teardown at frequency changes |
| Timer capture + comparator start | `furi_hal_rfid_tim_read_capture_start` | `+` | HAL installs TIM2 ISR and enables COMP1 |
| Capture/comparator stop + ISR detach | `furi_hal_rfid_tim_read_capture_stop` | `+` | HAL unregisters TIM2 ISR and disables capture peripheral |
| Direct comparator access | `furi_hal_rfid_comp_start`, `furi_hal_rfid_comp_stop`, `furi_hal_rfid_comp_set_callback` | `+` | Available; timer capture path already manages comparator |
| Raw period/compare setters | `furi_hal_rfid_set_read_period`, `furi_hal_rfid_set_read_pulse` | `+` | Available but not used to retune an active worker |
| DMA emulation | `furi_hal_rfid_tim_emulate_dma_start`, `furi_hal_rfid_tim_emulate_dma_stop` | `+` | Not read acquisition. Never used by this read-only app |
| Peripheral state | `furi_hal_bus_is_enabled` | `+` | Busy preflight, not a global reservation API |
| System-wide RFID initialization | `furi_hal_rfid_init` | `-` | Not callable. Firmware initializes RFID at boot; application must not initialize it again |
| Decoder descriptor | `lfrfid_protocols` | `+` variable | Borrow FDX-B and FDX-A descriptors into one dictionary |
| Decoder initialization/input | `protocol_dict_decoders_start`, `protocol_dict_decoders_feed_by_feature`, `protocol_dict_decoders_feed_by_id`, `protocol_dict_decoders_feed` | `+` | Native capture feeds every dictionary decoder with `protocol_dict_decoders_feed`; reuse firmware demodulation/CRC/control/parity validation |
| Decoded bytes and repeat threshold | `protocol_dict_get_data`, `protocol_dict_get_data_size`, `protocol_dict_get_validate_count` | `+` | Preserve raw bytes and each protocol's repeat threshold |
| Dictionary lifetime/rendering | `protocol_dict_alloc`, `protocol_dict_free`, `protocol_dict_render_data` | `+` | Existing app parser/results stay shared |
| Firmware compatibility backend | `lfrfid_worker_alloc`, `lfrfid_worker_start_thread`, `lfrfid_worker_read_start`, `lfrfid_worker_stop`, `lfrfid_worker_stop_thread`, `lfrfid_worker_free` | `+` | Retained ASKOnly 125 kHz path |
| Unleashed ASK134 mode | `LFRFIDWorkerReadTypeASK134` | Not part of Momentum API | Selected only by the separately compiled Unleashed target |
| Firmware private buffer/varint worker internals | `buffer_stream_*`, `varint_pair_*` | Not exported in this SDK | Application-owned bounded acquisition buffering; no private-address resolution |
| Exclusive RFID reservation | No universal RFID acquire/release function found | Unavailable | Application serializes its backends and checks busy timer buses; no hardcoded registers or firmware patch |
| RSSI or physical carrier frequency | No measurement API in the RFID worker callback | Unavailable | The worker still does not report RSSI or a measured carrier |
| Chip bit-timing at the comparator pin | `furi_hal_adc_acquire`, `furi_hal_adc_configure_ex`, `furi_hal_adc_read`, `furi_hal_adc_release`; channel `FuriHalAdcChannel14` | `+` on both pinned SDKs | Crossings of the comparator level spaced like FDX-B half-bits or bits. Scale 2.048 V, no oversampling, 24.5-clock sample time. Not distance |
| Raw pin bursts with sample times | The ADC symbols above plus `furi_hal_cortex_timer_get` (cycle counter in `.start`) and `SystemCoreClock` | `+` on both pinned SDKs | Advanced > Pin capture logs 512-sample bursts with per-sample cycle offsets. Carrier-only segments use `furi_hal_rfid_tim_read_start` without capture |
| Accepted-frame feedback | Native dictionary success; firmware `LFRFIDWorkerReadSenseCardStart` callback | Public interfaces above | Native counts each accepted frame; firmware exposes only first-frame activity, not repeat counts |
| Partial synchronization / CRC failures | No public per-stage decoder accessor | Unavailable | Cannot distinguish no response, failed synchronization and bad CRC from an empty accepted-frame count |

Auto Detect adds no private imports. It sequentially uses the same exported firmware/native paths; learned configuration and diagnostic storage are application code. Unleashed's capture-origin and duty-bias decoder changes are firmware internals, not exported Momentum capabilities.

Exact timer and acquisition semantics, source links and quantization are in [carrier control](carrier_control.md). Exported APIs make the standalone read pipeline possible. They do not provide a general coexistence guarantee against arbitrary background code using the same comparator or timers.

## Unleashed target

The locked `unlshd-095` SDK uses API88.26. Its public `lfrfid_worker_read_start` accepts the declared `LFRFIDWorkerReadTypeASK134` enum. That enum is a compile-time argument, not a separately imported function or a portable capability probe. Its worker starts the carrier at134200Hz with duty0.5 and uses its own acquisition and decoder pipeline. Normal scans therefore reuse that path rather than adapting private Unleashed internals.

The pinned Unleashed symbol table exports the worker lifecycle functions, `lfrfid_protocols`, dictionary decoding/data access, RFID carrier/capture HAL, `furi_hal_bus_is_enabled` and notification APIs used by this app. Each target is built with strict import checking. API87 and88 loader-major validation occurs before application code can inspect firmware origin; runtime detection cannot make one artifact compatible with both. See [compatibility](firmware_compatibility.md).
