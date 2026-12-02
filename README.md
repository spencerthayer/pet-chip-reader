# Pet Chip Reader for Flipper Zero

A native C FAP for offline FDX-B animal-chip identification, saved pet profiles and local scan history. **Pet Chip** in the Flipper menu opens a simple **Scan Pet** workflow. Auto Detect starts with the known-working firmware 125 kHz reader and tries native 134.2 kHz when needed. Both reuse the firmware's public FDX-B decoder. No firmware patch, network service or RFID accessory is required.

**A user reports successful 125 kHz reading and unsuccessful native 134.2 kHz reading. Controlled RF validation remains outstanding.** Flipper's approximately 125 kHz antenna is not optimized for 134.2 kHz animal chips. Range may be extremely short. Hold still for at least three seconds per position. A failed read does not prove an animal has no chip. Use a veterinary universal scanner for reliable identification.

![Illustrated 128 by 64 scan, result and actions screens](docs/ui.svg)

*Illustrations, not device screenshots. The displayed ID is synthetic.*

## Requirements

- Flipper Zero f7 with **Momentum mntm-012**, firmware commit `e1784e7418d8b074e971983ceb6fef0f37e52ae4`, SDK API `87.1` for the packaged FAP.
- A microSD card in the Flipper.
- qFlipper, or a microSD card reader, to copy the app.

The packaged FAP targets that exact Momentum release. Do not bypass loader API warnings or assume it works on a different firmware version. See [firmware compatibility](docs/firmware_compatibility.md) for source-build context.

## Install the app

1. Download `pet_chip_reader.fap`, `build-manifest.json` and `SHA256SUMS` from the same [GitHub release](https://github.com/spencerthayer/pet-chip-reader/releases). The repository also contains a packaged copy in `dist/`.
2. Verify the FAP checksum from the directory containing the downloaded files:

   ```sh
   shasum -a 256 -c SHA256SUMS
   ```

   On Linux, use `sha256sum -c SHA256SUMS`.
3. Use qFlipper's file manager to copy `pet_chip_reader.fap` to `/ext/apps/Tools/pet_chip_reader.fap` on the Flipper SD card. Alternatively, copy it to `apps/Tools/pet_chip_reader.fap` on the mounted card. Create the `Tools` directory if it does not exist.
4. On the Flipper, open **Apps > Tools > Pet Chip**, or its Momentum main-menu shortcut if configured.

The app install does not install or update firmware. Back up app data before firmware changes, replacing the SD card, or deleting the app's data directory. For a detailed reinstall/rebuild guide, see [docs/install.md](docs/install.md).

## Scan a microchip

1. Select **Scan Pet** and press OK. Auto Detect chooses the configuration; no frequency knowledge is required.
2. Hold the Flipper antenna very close to the animal's chip location and keep it still for at least three seconds. Move slowly between positions if no result appears.
3. A validated result displays the chip identifier and available allocation details. Press OK for **Details / Actions**, Right to scan again, or Back to cancel/return.
4. Use **Actions > Save / open pet profile** to save a profile, or leave **Auto save scans** enabled in Settings. Open **History** or **Saved Pets** to revisit scans.

Up/Down and OK navigate menus. Back returns to the previous screen; Back at home exits. During a scan, Left cancels and Right restarts. Continuous scanning defaults on; when disabled, each attempt ends after 30 seconds. Auto resume restarts three seconds after a result. Open Details/Actions to stop automatic restart. Sound and haptics are reserved for validated detections; yellow LED activity can still be noise.

The app reads **FDX-B only**. FDX-A and HDX are not supported. Signal/LED feedback indicates signal or partial-frame activity, not a validated chip or proximity measurement. See [controls and settings](docs/ui.md) and [protocol limits](docs/supported_protocols.md).

## Look up a scanned microchip

The Flipper does not perform an online lookup. Use the [AAHA Universal Pet Microchip Lookup](https://www.aaha.org/for-veterinary-professionals/microchip-search/) on a phone or computer:

1. Read the full 15-digit FDX-B identifier in **Actions > Details** or **Lookup**. A saved scan is available in **History**.
2. Enter the identifier exactly, including leading zeros, but omit display separators and spaces. Do not enter raw hexadecimal bytes.
3. Follow the registry information returned by AAHA and contact that registry for recovery assistance. If no registry is found, ask a veterinarian or local pet recovery service.

AAHA identifies participating registries; it does not provide a public owner-contact record. A chip ID contains no owner contact information and does not prove ownership or registration. **Settings > Export history** exports local CSV or JSON; exports may include private pet names and notes.

## Carrier modes and limitations

| Mode | Backend | Requested carrier |
| --- | --- | --- |
| Auto Detect (Scan Pet) | Firmware125 first when cold; native134.2 next | Learned starting order, then conservative alternation |
| Firmware Compatibility | Firmware ASKOnly |125000 Hz, firmware-controlled |
| Standard Native | Application-owned |125000 Hz |
| FDX-B Native | Application-owned |134200 Hz |
| Native alternating | Application-owned |125000 Hz first, alternating134200 Hz |

Manual tests and logging are under **Settings > Advanced / diagnostics**. Selecting a strategy there applies to **Run selected strategy**; Scan Pet always uses Auto Detect. Five-second minimum dwell extends only for decoder-accepted frames, never indefinitely. The last16 accepted reads inform starting order without excluding either carrier; reset this learning in Advanced.

Native RF operation remains experimental. The pinned HAL calculates approximately134453.78 Hz for134200 requested at64 MHz; this is not a measurement. The source investigation found Unleashed has additional capture/decoder changes, not just another carrier mode. No range or detection-rate improvement is claimed. See [investigation and automatic selection](docs/adaptive_scanning.md), [carrier configuration](docs/carrier_control.md) and [controlled hardware comparison](docs/hardware_validation.md).

## Data, privacy and troubleshooting

App data is local under `/ext/apps_data/pet_chip_reader/`. It may contain chip IDs, profile names and notes. Data and exports are plaintext, not encrypted. Profiles:48; history:128; names:32 characters; notes:96. A separate checksummed `learning.bin` keeps16 successful configurations with raw IDs, timing and firmware metadata, even when profile autosave is off. Dates use the device clock. Back up the directory before firmware/storage changes. Corrupt databases/preferences are preserved, not silently replaced.

If a scan fails, hold still at each position, move slowly, and try a known reference tag. No read does not prove no chip is present; use a veterinary universal scanner. If the app is missing, check the `.fap` suffix, SD-card path and copy completion. For API mismatch, storage errors, diagnostic export and other issues, see [troubleshooting](docs/install.md#troubleshooting). Do not bypass loader warnings or run another RFID/iButton/NFC operation concurrently with a native scan.

## Build and test from source

Use macOS or Linux with Python 3.9+, `venv`, Internet access and platform archive tools. Host tests also require a C compiler with AddressSanitizer and UndefinedBehaviorSanitizer. Windows users can use Ubuntu under WSL.

```sh
python3 tests/run_tests.py
python3 scripts/build.py
```

The build script verifies the pinned SDK checksum, selects its SDK in a project-local uFBT directory, and builds only this app with strict import checking. It does not flash a device. The lockfile is [scripts/firmware.lock.json](scripts/firmware.lock.json); build outputs include the FAP, a machine-readable manifest, checksums and a source/documentation ZIP in `dist/`. See [build and release details](docs/install.md#rebuild-the-pinned-release).

## Documentation

- [Screens, controls and settings](docs/ui.md)
- [Architecture, storage safeguards and export format](docs/architecture.md)
- [Research and source references](docs/research.md)
- [Native carrier and acquisition](docs/carrier_control.md)
- [Adaptive strategy, feedback and discrepancy investigation](docs/adaptive_scanning.md)
- [SDK export capability report](docs/sdk_exports.md)
- [Install, build, release and troubleshooting](docs/install.md)
- [Hardware validation](docs/hardware_validation.md)

Licensed under the GNU GPL version 3. See [LICENSE](LICENSE). Firmware and external documentation remain under their respective licenses. No application source is copied from FDX-B Maker.
