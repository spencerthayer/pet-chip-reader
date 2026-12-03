# Supported protocols

| Chip type | Application support | Reason |
| --- | --- | --- |
| ISO 11784/11785 FDX-B, nominal 134.2 kHz | Scan target | Firmware FDX-B decoder reused by both firmware and native acquisition backends. Real firmware125 reads are reported; the new Unleashed Animals path requires hardware retesting. |
| FDX-A, commonly described as ten-digit animal IDs | Not supported by this app | A different protocol and identifier representation. It must not be padded into an FDX-B ID. |
| HDX | Not supported | No compatible public HDX reader implementation was found in the inspected firmware. |
| NFC, UHF, other LF access cards | Not supported | The scan dictionary contains FDX-B only. |

FDX-B results retain the firmware's eleven decoded bytes. The displayed number combines a minimum three-digit allocation code with a twelve-digit national identifier. Leading zeroes are preserved. Manufacturer allocations are not country codes. A physical ten-bit code can contain reserved values above 999; those are identified as non-standard rather than truncated to fifteen digits.

The firmware decoder validates RF frames, including CRC and control bits. Each backend requires repeated matching decoded data before publishing a result. No separate FDX-B decoder is introduced. Native modes request 125000 or 134200 Hz; the latter calculates to approximately 134453.78 Hz with the pinned HAL and a 64 MHz timer clock. Neither frequency has been physically measured. See [carrier control](carrier_control.md). There is no RSSI. The scan screen's relative percentage is ADC swing at the comparator pin, not a distance indicator.

Normal scanning uses Unleashed's dedicated firmware Animals ASK134 reader at 134200 Hz in the unlshd-095 build, or unchanged firmware ASKOnly at 125000 Hz in the Momentum build. Native modes remain experimental, with reviewer-reported failure. No chip writing or emulation is supported.

Temperature is available only for chips recognized by the firmware's temperature rendering and with the extra-data flag set. It is not a general temperature reader or a veterinary measurement. Extra data and raw decoded bytes remain visible even when a temperature is not recognized.

## Reading limits

The Flipper antenna is optimized around 125 kHz, while these animal chips operate at 134.2 kHz. Read distance may be extremely short. Hold still for at least three seconds at each location, then reposition slowly. Start around the shoulders and neck; implantation sites and migration vary.

**No result does not establish that an animal has no chip.** Use a veterinary universal scanner when identification matters. This application is an offline identification aid, not an ownership, veterinary or registration authority.

[Research and source references](research.md) records the inspected firmware commits, protocol field layout and official guidance supplied for this project.
