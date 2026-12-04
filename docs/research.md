# Pet Chip Reader research

Initial research recorded before the original firmware-backend implementation, 2026-12-01. The integration decision below is historical: the firmware backend is now retained alongside an application-owned native carrier/acquisition backend. See [carrier control](carrier_control.md) and the [pinned SDK export report](sdk_exports.md) for the extension.

## Sources inspected

- [Momentum firmware](https://github.com/Next-Flip/Momentum-Firmware), commit `d3f89dfe2ef6b01839201598e9be1590cba80322`: `lib/lfrfid/lfrfid_worker.h`, worker implementation/modes, `protocols/lfrfid_protocols.h`, `protocol_fdx_a.c`, `protocol_fdx_b.c`, `lib/toolbox/protocols/protocol_dict.h`, and `targets/f7/api_symbols.csv`.
- [Official firmware](https://github.com/flipperdevices/flipperzero-firmware), commit `be4fb60ebd1a37e6c7217093f7038694196e1723`: exported worker/dictionary API and FDX-A/B registrations.
- [Unleashed firmware](https://github.com/DarkFlippers/unleashed-firmware), commit `789ec24e18b20f4bba9fd0873ce5f668b832bcb0`: public worker header and read modes, plus FDX-A/B descriptors and field extraction inspected through `git show HEAD:...` because those tracked protocol files were absent from the working tree. FDX-B retains eleven decoded bytes, ASK capability and validation count three. This checkout additionally exposes `LFRFIDWorkerReadTypeASK134`; its worker explicitly starts a 134200 Hz carrier for that mode, versus 125000 Hz for `ASKOnly`. That extension is not in the inspected Momentum or official API and is not used by this app.
- [FDX-B Maker](https://github.com/snowsign/fdxb-maker), local checkout commit `506a5d58c2c2ba6d13a11608e520d8ddb57f6540`: README field ranges, data construction/deconstruction, and use of the firmware dictionary. It creates tag files, not an independent reader API. No application source is copied.

## Integration decision

Use the exported `lfrfid_worker_*` API and `ProtocolDict`, with a dictionary containing only the existing firmware FDX-B protocol descriptor obtained from `lfrfid_protocols[LFRFIDProtocolFDXB]`. The worker accepts dictionary-local protocol indices, so the application uses index zero. `ASKOnly` remains active until decoded success or explicit stop. Firmware performs control-bit, CRC and repeated-data validation (`validate_count = 3`); application code must not duplicate the RF decoder or interpret signal events as a valid tag. No raw capture, GPIO polling, emulation or write operations are needed.

The worker callback runs on its own thread. It publishes a result through a queue without touching the GUI. Before reading dictionary data, restarting, cancelling or freeing objects, the application stops the mode and joins/frees the worker. Joining prevents late callbacks and removes the idle/restart race in the asynchronous `stop` API. A fresh worker starts the next attempt. Public APIs are exported in the inspected Momentum and official symbol tables, including `lfrfid_protocols`, dictionary access and worker lifecycle.

FDX-A is present in official and Momentum firmware, rendered as a distinct ten-character hexadecimal identifier by the firmware; it must not be presented as a fifteen-digit FDX-B identifier. This application's scan scope is FDX-B only. No HDX protocol implementation or public HDX reader mode was found in the inspected RFID protocol sets. Neither unsupported type is advertised as readable. Unleashed's extra carrier mode is a firmware-specific capability, not portable evidence of app compatibility.

## Identifier and metadata

The firmware provides eleven decoded bytes, excluding the over-air CRC. Bits are MSB-addressed within each byte; the 38-bit national identifier and following ten-bit allocation code are transmitted least significant bit first. Preserve those eleven bytes unchanged. Produce the display identifier with a minimum three-digit code and twelve-digit national number, including leading zeroes. Values 1000 through 1023 fit the physical code field but are non-standard, and produce sixteen-digit output; do not truncate them or label that result a standard fifteen-digit identifier. Codes 900 through 998 denote manufacturer allocations, 999 is test, and higher codes are reserved/non-standard. Do not label every allocation code as a country.

Expose animal bit, extra-data flag and raw extra bytes. Temperature is shown only when the firmware's own `protocol_dict_render_data` reports a recognized temperature, gated additionally on the extra-data flag. Do not add an independent proprietary-temperature decoder or claim clinical accuracy. No RSSI exists in the public worker callback. The scan screen instead samples ADC channel 14 on PC5, the comparator node, and draws how far the carrier peak (98th percentile) falls below the opening reading. The carrier trough is not part of the reading. It is not RSSI, distance, or a value that compares across Flippers or tags. Hardware has not yet shown that the swing rises consistently as the coil gets closer, or that sampling the shared pin leaves decoding intact.

## Practical limits and lookup

User-supplied official animal-reading guidance: keep the reader still for at least three seconds at each location. Flipper's antenna is optimized for approximately 125 kHz while common animal chips use 134.2 kHz, so range may be extremely short and failure to read does not establish that no chip exists. Start around the shoulders and neck and reposition slowly. The UI must say this explicitly.

The lookup action displays the verified static AAHA landing URL supplied by the user: <https://www.aaha.org/for-veterinary-professionals/microchip-search/>. There is no assumed chip-ID query parameter, network request, registry response or ownership claim. The Flipper is offline; the user opens the URL elsewhere and enters the displayed identifier.

## Storage and verification plan

Keep local SD profiles, original decoded bytes, names, notes, first/last RTC dates and bounded scan history. Unknown RTC values remain explicitly unknown. Versioned checksummed storage must reject malformed, truncated or inconsistent records without replacing the original file. Missing/unmounted SD must not prevent scanning. Save using a synced temporary file and recoverable replacement, and never overwrite detected corruption silently. Settings persist with the same storage safeguards. CSV and JSON exports escape user-provided text; deleting data requires explicit UI confirmation. Capacity limits are visible errors rather than silent profile eviction.

Portable synthetic tests will exercise the same identifier parser, duplicate/lifecycle policy, storage codec and exporters used by the application. Firmware compilation checks API compatibility. Neither synthetic tests nor a successful build establish physical microchip-reading performance; hardware acceptance remains required.
