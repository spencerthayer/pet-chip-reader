# Pet Chip Reader

<p>
  <img src="assets/readme/hero.svg" width="100%" alt="Pet Chip Reader for Flipper Zero. Read a pet's microchip and keep the ID offline.">
</p>

Pet Chip Reader is a standalone Flipper Zero app for reading FDX-B animal microchips. Select **Scan Pet**, hold the Flipper close to the chip, and let it scan. Save the ID with a pet's name and notes, or export it later.

It uses the Flipper's built-in LF RFID antenna and the firmware's FDX-B decoder. Everything stays on the device. The app doesn't write to implanted chips, change registry ownership, or connect to the internet.

[Install](#install) · [Scan a pet](#scan-a-pet) · [Look up an ID](#look-up-an-id) · [Build](#build-from-source) · [Testing](docs/hardware_validation.md)

## Read on a real pet chip

The app has successfully read a real FDX-B pet microchip several times through the 125 kHz path. Native 134.2 kHz has not read that same chip successfully. That difference is still under investigation.

<p align="center">
  <img src="assets/readme/device-home.png" width="384" alt="Actual Flipper screen with Scan Pet selected, followed by Saved Pets and History.">
</p>

*Actual device capture from Pet Chip v1.2. See the [scan and result illustrations](docs/ui.svg) for the other screens; their example ID is synthetic.*

The Flipper's antenna is tuned near 125 kHz, not optimized for veterinary scanning. Hold it very close and still for at least three seconds at each position. Range can be extremely short, and a failed read does not mean a pet has no chip. Use a veterinary scanner when reliable identification is needed.

## Install

You'll need a Flipper Zero f7, a microSD card and compatible Momentum firmware.

1. Get [`pet_chip_reader.fap`](dist/pet_chip_reader.fap). The matching [build manifest](dist/build-manifest.json) and [checksums](dist/SHA256SUMS) are in `dist/`, along with the [source and app bundle](dist/pet-chip-reader-mntm-012.zip). Published assets, when available, are on [GitHub Releases](https://github.com/spencerthayer/pet-chip-reader/releases).
2. Run `shasum -a 256 pet_chip_reader.fap` and compare the result with the FAP entry in `SHA256SUMS`. On Linux, use `sha256sum pet_chip_reader.fap`.
3. In qFlipper's file manager, copy the app to `/ext/apps/Tools/pet_chip_reader.fap`. With a card reader, copy it to `apps/Tools/pet_chip_reader.fap` on the card. Create `Tools` if needed.
4. Open **Apps > Tools > Pet Chip**.

Installing the app does not change firmware. The build targets Momentum **mntm-012**, f7, API **87.1**. Device checks used Momentum development **d3f89dfe**, also API 87.1. Other builds and official firmware are not established test targets; don't bypass loader compatibility warnings. See [firmware compatibility](docs/firmware_compatibility.md).

<details>
<summary>Add Pet Chip to Momentum's main menu</summary>

Open **Momentum > Interface > Mainmenu > Add Item > External App**, select **Tools > Pet Chip**, then back out to save. Keep the FAP at the same SD-card path when updating so the shortcut continues to work.

</details>

## Scan a pet

1. Set the Flipper's local date and time before saving scans.
2. Select **Scan Pet**. The firmware 125 kHz reader stays running until detection or cancellation, without switching frequencies.
3. Keep the back of the Flipper close to the chip location. Hold still for at least three seconds, then move slowly to the next position.
4. When a validated ID appears, press **OK** for Details/Actions or **Right** to scan again. **Back** returns.

Scanning continues until a chip is identified or you cancel. During a scan, **Left** or **Back** cancels and **Right** restarts. Turning Continuous scan off limits an attempt to 30 seconds. Auto resume is separate; it waits three seconds after a result. Open Details/Actions to stop that automatic restart.

| Feedback | What it means |
| --- | --- |
| Blue LED | The reader is searching. |
| Yellow LED | Pulse activity or a decoder-accepted frame. Noise can trigger it. |
| Green LED, tones and vibration | A complete identifier passed repeated-frame validation. |

Sound, vibration and LEDs can each be switched off in Settings. Yellow is not a proximity or signal-strength measurement.

The app reads **FDX-B only**, not FDX-A or HDX. Details include the full ID with leading zeros, country or manufacturer allocation, national number, animal/extra-data flags and raw decoded bytes. Temperature appears only when the chip and firmware support it. It is not a clinical measurement.

## Keep a local pet record

Auto save scans is on by default. A result can be saved manually through **Actions > Save / open pet profile** when autosave is off.

**Saved Pets** shows pet names and large, two-line IDs. Profiles hold notes and first/last scan dates. **History** lists saved observations, newest first. **Settings > Export history** writes CSV or JSON to the SD card. Profile deletion and clearing history require confirmation; clearing history keeps the profiles.

All data lives under `/ext/apps_data/pet_chip_reader/`. It is plaintext and can include private pet names, notes and chip IDs. Back up this directory before changing firmware, replacing the card or deleting app data.

<details>
<summary>Storage limits, clock accuracy and recovery</summary>

- The app keeps up to 48 profiles and the latest 128 saved observations.
- Names allow 32 characters; notes allow 96.
- Dates come from the Flipper clock. An invalid clock produces an unknown date. Correcting the clock later does not repair old timestamps.
- Checksummed, versioned files and recoverable replacements protect saved records. Corrupt files are preserved rather than silently overwritten. SD failures are reported, and unsaved changes may exist only in RAM.
- A separate `learning.bin` stores the last 16 accepted reads with IDs and successful scanner settings, even when profile autosave is off. Reset learning in Advanced without deleting profiles or history.

See [storage and recovery](docs/architecture.md) before removing corrupt files. Display settings do not protect the underlying data from someone with access to the device or card.

</details>

## Look up an ID

Open [AAHA Universal Pet Microchip Lookup](https://www.aaha.org/for-veterinary-professionals/microchip-search/) on a phone or computer.

Enter the complete 15-digit ID from **Details**, **Lookup** or a saved record. Keep leading zeros; omit spaces and display separators. Use the decimal ID, not raw hexadecimal bytes. Follow the registry information AAHA returns. A veterinarian or local recovery service can help when it finds no match.

The app's Lookup screen shows this same URL for manual entry. It does not make a network request. A chip ID contains no owner contact details, and a lookup result does not establish ownership.

## Continuous reading and advanced tests

Version 1.3 restores uninterrupted firmware 125 kHz reading for **Scan Pet**, restart and automatic resume. Version 1.2 forced frequency switching into this workflow; it was reported unable to repeat the cat's earlier successful reads. The stored strategy and learned preferences no longer redirect a normal scan. Profiles, history and notification settings are retained.

Native and adaptive modes remain opt-in under **Settings > Advanced / diagnostics > Run selected strategy**. Advanced Auto Detect starts with a learned configuration (firmware 125 kHz when cold), then alternates if unproductive. Its default minimum dwell is five seconds with bounded extra time for accepted frames. This experimental policy can interrupt a weak read, so it is not the normal scan path.

Choosing a strategy in Advanced affects only **Run selected strategy**.

| Advanced strategy | Reader / requested carrier |
| --- | --- |
| Firmware Compatibility | Firmware ASKOnly, 125000 Hz |
| Standard Native | App-owned worker, 125000 Hz |
| FDX-B Native | App-owned worker, 134200 Hz |
| Native alternating | App-owned worker, 125000 Hz first, then 134200 Hz |

Native RF operation remains experimental. The pinned HAL calculates about **134453.78 Hz** for a 134200 Hz request at a 64 MHz clock. That is a calculation, not a scope measurement. The app does not change antenna power or require a firmware patch.

[Read the investigation](docs/adaptive_scanning.md) for the acquisition/decoder comparison with Unleashed, available feedback and selection policy. [Carrier documentation](docs/carrier_control.md) covers timer calculations and hardware ownership.

## What has been checked

| Check | Evidence |
| --- | --- |
| Real FDX-B pet chip | Read successfully several times at 125 kHz |
| Device UI and lifecycle | Settings, automatic switching, cancellation, restart and exit checked on Momentum d3f89dfe |
| Decoder logic | Synthetic timings through the pinned firmware decoder, including CRC/control-bit rejection |
| Local data | Host tests for parsing, profiles, history, exports, learning and storage failures |
| Build | Momentum mntm-012 SDK, API 87.1, strict import checking |

Physical carrier frequency, field amplitude, comparative detection rate and repeatable range have not been measured. The failed 134.2 kHz read remains unexplained, and native/firmware parity has not been established. No range or speed improvement is claimed. See the [hardware test record](docs/hardware_validation.md).

## Build from source

Use macOS or Linux with Python 3.9+, `venv`, internet access and the usual archive tools. Host tests need a C compiler with AddressSanitizer and UndefinedBehaviorSanitizer. Windows users can build under WSL.

```sh
python3 tests/run_tests.py
python3 scripts/build.py
```

The [lockfile](scripts/firmware.lock.json) pins Momentum mntm-012 at `e1784e7418d8b074e971983ceb6fef0f37e52ae4` and the SDK checksum. The script builds only this app, checks imports and writes the FAP, manifest, checksums and source bundle to `dist/`. It does not flash the Flipper.

The tests use synthetic inputs, not RF hardware. For the unmodified pinned decoder tests, see [host verification](docs/architecture.md#host-verification). Reproducible trial collection is described in the [hardware benchmark procedure](docs/hardware_validation.md#reproducible-benchmark-collection).

## Troubleshooting and technical notes

For a failed scan, keep the antenna still, try another orientation and use a known reference chip. A failed read cannot rule out an implanted chip. Don't run another RFID/iButton/NFC operation alongside a native scan.

For missing apps, firmware mismatches, SD errors or diagnostic exports, start with [installation and troubleshooting](docs/install.md#troubleshooting).

- [Controls and settings](docs/ui.md)
- [Supported protocols](docs/supported_protocols.md)
- [Architecture, data formats and recovery](docs/architecture.md)
- [Firmware research](docs/research.md) and [SDK exports](docs/sdk_exports.md)

## License

[GNU GPL v3](LICENSE). Firmware and external documentation retain their own licenses. No application source is copied from FDX-B Maker.
