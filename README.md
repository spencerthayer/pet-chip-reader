# Pet Chip Reader for Flipper Zero

A native C FAP for offline FDX-B animal-chip identification, saved pet profiles and local scan history. Includes an application-owned carrier/acquisition worker alongside the firmware compatibility worker. Both reuse the firmware's public FDX-B decoder. No firmware patch, separate RF decoder, network service or RFID accessory is required by the app.

**Physical reading has not been tested.** Flipper's approximately 125 kHz antenna is not optimized for 134.2 kHz animal chips. Range may be extremely short. Hold still for at least three seconds per position. A failed read does not prove an animal has no chip. Use a veterinary universal scanner for reliable identification.

![Illustrated 128 by 64 scan, result and actions screens](docs/ui.svg)

*Illustrations, not device screenshots. The displayed ID is synthetic.*

## Install

1. Use **Momentum mntm-012 on Flipper Zero f7** for the packaged artifact. Exact firmware commit: `e1784e7418d8b074e971983ceb6fef0f37e52ae4`, SDK API `87.1`.
2. Verify [dist/pet_chip_reader.fap](dist/pet_chip_reader.fap) against [dist/SHA256SUMS](dist/SHA256SUMS), then copy it to SD path `/ext/apps/Tools/pet_chip_reader.fap` using qFlipper.
3. Open **Apps > Tools > Pet Chip Reader > Scan FDX-B**. Left cancels, Right restarts, and Back returns. Hold the antenna very close and still.

The [install and troubleshooting guide](docs/install.md) covers rebuilding, firmware mismatches and releases. [Firmware compatibility](docs/firmware_compatibility.md) distinguishes the shipped Momentum binary from official-firmware source compatibility. Do not bypass loader API warnings.

## Look up a scanned microchip

Use the [AAHA Universal Pet Microchip Lookup](https://www.aaha.org/for-veterinary-professionals/microchip-search/) on a phone or computer:

1. Scan the chip, then open **Actions > Details** or **Lookup** to read its full identifier. A saved scan can also be opened from **Scan history**.
2. Enter the full 15-digit FDX-B identifier on the AAHA website, preserving leading zeros and omitting any display separator or spaces. Do not enter the raw hexadecimal bytes.
3. Follow the registry information returned by AAHA and contact the listed registry for recovery assistance. If nothing is found, check local pet recovery services or ask a veterinarian.

The Flipper does not perform the online lookup. AAHA helps identify participating registries; it does not provide a public owner-contact record. A chip identifier contains no owner contact information, and finding it does not prove ownership or registration. Use **Settings > Export history** for a local CSV/JSON copy if needed; exports can contain private pet names and notes.

## Features

- Animated 128×64 scan screen, elapsed time, backend/requested-carrier display, continuous scanning, cancellation/restart, optional 30-second attempts, auto resume and duplicate suppression.
- Leading-zero-safe chip identifiers, allocation/national fields, animal/extra flags, raw decoded bytes and firmware-recognized temperature when available. No invented RSSI.
- Independent vibration, sound and LED settings, plus persisted display and scan preferences.
- SD profiles with names/notes, first/last seen dates, latest 128 saved observations, auto-save, confirmed deletion, CSV/JSON export and explicit storage-error handling.
- Offline AAHA lookup URL for manual use elsewhere. No registry access, owner details or ownership verification.
- Experimental native 125 kHz and requested 134.2 kHz modes, automatic frequency switching, configurable dwell and opt-in diagnostic export. Firmware Compatibility remains the default.

**FDX-B only.** FDX-A and HDX are not supported by this app. See [supported protocols and practical limits](docs/supported_protocols.md).

## Carrier modes

| Mode | Backend | Requested carrier |
| --- | --- | --- |
| Firmware Compatibility (default) | Firmware ASKOnly | 125000 Hz, firmware-controlled |
| FDX-B Native | Application-owned | 134200 Hz |
| Standard Native | Application-owned | 125000 Hz |
| Automatic | Application-owned | 134200 Hz first, then alternating 125000 Hz |

Native modes are **not hardware-verified**. The pinned HAL quantizes requested 134200 Hz to approximately **134453.78 Hz** with a 64 MHz timer clock. That is calculated, not measured. No range improvement is claimed. Default automatic dwell is five seconds; every change stops acquisition and carrier before starting a new session. See [carrier configuration](docs/carrier_control.md), [exported SDK capabilities](docs/sdk_exports.md) and the [controlled hardware comparison](docs/hardware_validation.md).

## Build and test

```sh
python3 tests/run_tests.py
python3 scripts/build.py
```

Use macOS or Linux with Python 3.9+ and `venv`; host tests also need a C compiler with AddressSanitizer and UndefinedBehaviorSanitizer. CI uses Python 3.11 on Ubuntu 24.04. The build script verifies the SDK checksum, selects the pinned Momentum SDK in a project-local uFBT directory and builds only this app with strict import checking. It does not flash a device.

The exact inputs are in [scripts/firmware.lock.json](scripts/firmware.lock.json). Outputs include the FAP, machine-readable [build manifest](dist/build-manifest.json), checksums and a source/documentation [release ZIP](dist/pet-chip-reader-mntm-012.zip). GitHub Actions builds pull requests and publishes those assets when a `v*` tag is pushed. No remote workflow run or publication is claimed by the local build.

Host tests and SDK compilation do not validate hardware behavior. The [hardware acceptance checklist](docs/hardware_validation.md) explicitly records all device checks as not tested.

## Data and documentation

Data lives under `/ext/apps_data/pet_chip_reader/`. Profiles are limited to 48, names to 32 characters and notes to 96. History keeps the latest 128 saved scans. Dates come from the device clock. Names, notes, IDs and exports are plaintext local data, not encrypted. Back up the directory before firmware/storage changes. A present corrupt database is preserved rather than overwritten automatically.

- [Screens, controls and settings](docs/ui.md)
- [Architecture, storage safeguards and export format](docs/architecture.md)
- [Research and source references](docs/research.md)
- [Native carrier and acquisition](docs/carrier_control.md)
- [SDK export capability report](docs/sdk_exports.md)
- [Install, build, release and troubleshooting](docs/install.md)
- [Hardware validation](docs/hardware_validation.md)

Licensed under the GNU GPL version 3. See [LICENSE](LICENSE). Firmware and external documentation remain under their respective licenses. No application source is copied from FDX-B Maker.
