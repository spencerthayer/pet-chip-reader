# Supported protocols

| Chip type | Application support | Reason |
| --- | --- | --- |
| ISO 11784/11785 FDX-B, nominal 134.2 kHz | Scan target | Firmware FDX-B decoder reused by both firmware and native acquisition backends. Real firmware125 reads are reported; the new Unleashed Animals path requires hardware retesting. |
| FDX-A (FECAVA), 125 kHz, ten hexadecimal characters | Scan target | Firmware FDX-A decoder (FSK, per-byte odd parity) in the same dictionary as FDX-B. Synthetic decoder tests only; no physical FDX-A chip has been read with this app. |
| HDX | Not supported | No compatible public HDX reader implementation was found in the inspected firmware. |
| AVID encrypted (FriendChip), Trovan Unique | Not supported | Proprietary 125/128 kHz formats with no firmware decoder. Many older US chips use these, not FDX-A. |
| NFC, UHF, other LF access cards | Not supported | The scan dictionary contains FDX-B and FDX-A only. |

FDX-B results retain the firmware's eleven decoded bytes. The displayed number combines a minimum three-digit allocation code with a twelve-digit national identifier. Leading zeroes are preserved. Manufacturer allocations are not country codes. A physical ten-bit code can contain reserved values above 999; those are identified as non-standard rather than truncated to fifteen digits.

FDX-A results retain the firmware's five decoded bytes. Bit 7 of each byte is odd parity; the decoder rejects frames with a parity error. The displayed ID is the remaining 35 bits as ten hexadecimal characters, matching the Flipper firmware's own rendering and Proxmark's `lf destron` output. It has not been compared with a veterinary scanner's display. FDX-A carries no country or manufacturer code, animal or extra-data flag, or temperature, and its ID is never padded into a fifteen-digit FDX-B form. A profile's identity includes its protocol, so an FDX-A ID never matches an FDX-B profile.

FDX-A chips are designed for 125 kHz, and their FSK subcarrier periods scale with the reader carrier. The Momentum build's normal 125 kHz reader covers them. The Unleashed build's normal reader runs at 134.2 kHz, where FDX-A reads are untested and may fail; use **Advanced > Native 125k** or **Auto Detect** (which alternates to native 125 kHz on Unleashed) for FDX-A there. The `rel` meter scores FDX-B bit timing only and stays low for FDX-A chips. FDX-A reads are not added to `learning.bin`.

The firmware decoders validate RF frames: FDX-B CRC and control bits, FDX-A Manchester pairs and parity. Each backend requires repeated frames matching in both protocol and decoded data before publishing a result. No separate decoder is introduced. Native modes request 125000 or 134200 Hz; the latter calculates to approximately 134453.78 Hz with the pinned HAL and a 64 MHz timer clock. Neither frequency has been physically measured. See [carrier control](carrier_control.md). There is no RSSI. The scan screen's relative percentage is ADC swing at the comparator pin, not a distance indicator.

Normal scanning uses Unleashed's dedicated firmware Animals ASK134 reader at 134200 Hz in the unlshd-095 build, or unchanged firmware ASKOnly at 125000 Hz in the Momentum build. Native modes remain experimental, with reviewer-reported failure. No chip writing or emulation is supported.

Temperature is available only for FDX-B chips recognized by the firmware's temperature rendering and with the extra-data flag set. It is not a general temperature reader or a veterinary measurement. Extra data and raw decoded bytes remain visible even when a temperature is not recognized.

## Reading limits

The Flipper antenna is optimized around 125 kHz, while FDX-B chips operate at 134.2 kHz. Read distance may be extremely short. Hold still for at least three seconds at each location, then reposition slowly. Start around the shoulders and neck; implantation sites and migration vary.

**No result does not establish that an animal has no chip.** Use a veterinary universal scanner when identification matters. This application is an offline identification aid, not an ownership, veterinary or registration authority.

[Research and source references](research.md) records the inspected firmware commits, protocol field layout and official guidance supplied for this project.
