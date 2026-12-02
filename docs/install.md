# Install, build and troubleshoot

## Install the packaged FAP

1. Check the firmware under Flipper Settings > System > About. The distributed artifact targets **Momentum mntm-012, f7, API 87.1**. Do not install it on a different major API and override the loader's warnings.
2. Download `pet_chip_reader.fap`, `build-manifest.json` and `SHA256SUMS` from the same release, or use this repository's `dist/` files. Verify `shasum -a 256 pet_chip_reader.fap` matches `SHA256SUMS`. On Linux, `sha256sum` is equivalent.
3. In qFlipper's file manager, copy the FAP to the SD card at `/ext/apps/Tools/pet_chip_reader.fap`. An SD-card reader can copy it to `apps/Tools/pet_chip_reader.fap` instead. Create the directory if needed.
4. Open Apps > Tools > Pet Chip. An app installation does not update firmware. Follow Momentum's instructions separately if changing firmware.

Back up the app's SD data before firmware changes, deleting the app's data directory or replacing the microSD card. Names, notes and chip IDs are local personal data. Exports are plaintext and should be shared only with permission.

## Momentum main-menu shortcut

Open **Momentum > Interface > Mainmenu > Add Item > External App**, select **Tools > Pet Chip**, then back out to save. This adds a shortcut alongside Apps, Sub-GHz and RFID without moving the FAP or modifying firmware. Existing menu items remain. Official menu customization may differ.

Momentum stores this customization in `/int/.mainmenu_apps.txt`; use its UI rather than replacing the file with a guessed list of defaults. Keep the FAP at `/ext/apps/Tools/pet_chip_reader.fap` so subsequent updates preserve the shortcut.

## Rebuild the pinned release

Use macOS or Linux with Python 3.9 or newer, `venv`, Internet access and the usual platform archive tools. Windows users can use Ubuntu in WSL. Python 3.11 is selected in CI.

```sh
python3 scripts/build.py
```

The script creates `.cache/build-venv`, installs the exact versions in `scripts/requirements-build.txt`, verifies the release SDK SHA256 before extraction, selects that SDK in `.cache/ufbt`, and builds only `fap_pet_chip_reader` with strict import checking. Toolchain generation 39 is downloaded by uFBT into `.cache/compiler`; no system compiler or firmware flash is required.

Output:

- `dist/pet_chip_reader.fap`: installable app.
- `dist/build-manifest.json`: exact target, firmware commit, SDK digest and artifact digest.
- `dist/SHA256SUMS`: digests of the FAP, manifest and ZIP.
- `dist/pet-chip-reader-mntm-012.zip`: app, source, build scripts, license and documentation.

The ZIP uses fixed member timestamps and sorted paths. The lock pins build inputs, not physical-device compatibility. Bit-for-bit output across operating systems is not asserted. Always compare the generated manifest and checksums for the specific build being installed.

For application data tests, use the command documented in [architecture](architecture.md). These are host tests, not an RF simulator.

## GitHub Actions releases

The build workflow runs on pull requests, pushes to the named integration branches and manual dispatch. It tests the app, builds with the same locked SDK and uploads `dist/` as a workflow artifact. A pushed `v*` tag additionally publishes the FAP, manifest, checksums and source/documentation ZIP as release assets. Only the release job has repository write permission. Third-party actions are pinned to full commit SHAs.

No release or tag is created by the local build script. Workflow execution and GitHub publication require a repository with Actions enabled; their remote execution has not been observed in this local development environment.

## Troubleshooting

| Symptom | Action |
| --- | --- |
| API mismatch or missing imports | Stop. Use the documented Momentum release or rebuild against the actual firmware SDK. Do not bypass the loader check. |
| SDK digest mismatch | Remove only the SDK ZIP named in the error under `.cache/sdk/`, then retry. Do not replace the pinned digest to accept an unknown file. |
| Download, TLS or proxy error | Restore network access and rerun. The script never substitutes an unverified SDK. |
| Python cannot create a virtual environment | Install the platform's Python `venv` package, or use a Python distribution containing it. |
| App not listed | Confirm `.fap` suffix, SD path and that the copy completed. Reopen the Apps browser. |
| No chip detected | Hold still for three seconds per position and move slowly. Try a known reference chip. Short RF range and unsupported chip types are expected limits; obtain a veterinary scan if needed. |
| Native mode unavailable, clock unsupported or RFID peripheral busy | Stop the attempt. Use Advanced > Scan strategy > Firmware125 > Run selected strategy. Do not bypass errors or run another RFID/iButton/NFC operation concurrently. |
|125kHz reads but134.2kHz fails | First compare firmware125 against native125. Export diagnostics for each; then compare native134.2 using the controlled hardware procedure. Unleashed also changes acquisition/decoding, so copying its carrier alone does not reproduce its receive pipeline. Antenna tuning is not an established cause. |
| Scope does not show exactly 134200 Hz | The pinned HAL quantizes to approximately 134453.78 Hz at a 64 MHz clock. Distinguish requested, calculated and measured values; see carrier documentation. |
| Save/export fails or database is corrupt | Keep scanning if needed; do not assume the result is saved. Back up app data before recovery. See the data safeguards in [architecture](architecture.md). |
| Chip number does not identify an owner | The app does not contain registry data. Use Lookup's static AAHA page on a phone or computer and enter the chip number there. |
| Auto keeps starting with an unwanted configuration | Advanced > Reset learned preferences (confirmation required). Profiles/history remain. Scan Pet starts firmware125 when cold; every unsuccessful dwell still explores another carrier. |
| Corrupt learning.bin | The file is preserved and learning uses RAM defaults. Back up app data, then use the confirmed learning reset. Failed SD writes are not reported as saved. |
