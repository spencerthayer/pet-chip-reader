# Install, build and troubleshoot

## Install the packaged FAP

1. Check firmware under Flipper Settings > System > About. Choose Momentum mntm-012/API87.1 or Unleashed unlshd-095/API88.26. Their FAPs are not interchangeable; never override loader warnings.
2. Use `dist/` for Momentum or `dist/unleashed/` for Unleashed. Each has `pet_chip_reader.fap`, a matching `build-manifest.json`, `SHA256SUMS` and bundle. Published Unleashed release assets use suffixes: `pet_chip_reader-unleashed.fap`, `build-manifest-unleashed.json` and `SHA256SUMS-unleashed`. Verify the FAP against its matching checksum file.
3. In qFlipper's file manager, copy the selected FAP to `/ext/apps/Tools/pet_chip_reader.fap`, keeping that installed filename for either target. An SD-card reader can copy it to `apps/Tools/pet_chip_reader.fap` instead. Create the directory if needed.
4. Open Apps > Tools > Pet Chip. Installation does not update firmware. Unleashed normal scans use its Animals worker at134.2kHz; Momentum retains its125kHz worker.

Back up the app's SD data before firmware changes, deleting the app's data directory or replacing the microSD card. Names, notes and chip IDs are local personal data. Exports are plaintext and should be shared only with permission.

## Momentum main-menu shortcut

Open **Momentum > Interface > Mainmenu > Add Item > External App**, select **Tools > Pet Chip**, then back out to save. This adds a shortcut alongside Apps, Sub-GHz and RFID without moving the FAP or modifying firmware. Existing menu items remain. Official menu customization may differ.

Momentum stores this customization in `/int/.mainmenu_apps.txt`; use its UI rather than replacing the file with a guessed list of defaults. Keep the FAP at `/ext/apps/Tools/pet_chip_reader.fap` so subsequent updates preserve the shortcut.

## Rebuild the pinned release

Use macOS or Linux with Python 3.9 or newer, `venv`, Internet access and the usual platform archive tools. Windows users can use Ubuntu in WSL. Python 3.11 is selected in CI.

```sh
python3 scripts/build.py
python3 scripts/build.py --firmware unleashed
```

The script creates `.cache/build-venv`, installs the exact versions in `scripts/requirements-build.txt`, verifies the selected SDK SHA256 before extraction, and builds only `fap_pet_chip_reader` with strict imports. SDK/object directories are `.cache/ufbt` and `.cache/ufbt-unleashed`; downloads are isolated under `.cache/momentum` and `.cache/unleashed`. Toolchain generation39 is shared under `.cache/compiler`. No firmware flash is performed.

Output:

- `dist/pet_chip_reader.fap`: installable app.
- `dist/build-manifest.json`: exact target, firmware commit, SDK digest and artifact digest.
- `dist/SHA256SUMS`: digests of the FAP, manifest and ZIP.
- `dist/pet-chip-reader-mntm-012.zip`: app, source, build scripts, license and documentation.

Unleashed produces the same FAP/manifest/checksum filenames under `dist/unleashed/`, plus `pet-chip-reader-unlshd-095.zip`.

The ZIP uses fixed member timestamps and sorted paths. The lock pins build inputs, not physical-device compatibility. Bit-for-bit output across operating systems is not asserted. Always compare the generated manifest and checksums for the specific build being installed.

For application data tests, use the command documented in [architecture](architecture.md). These are host tests, not an RF simulator.

## GitHub Actions releases

The build workflow tests and builds both locked firmware targets in a matrix, with separate workflow artifacts. A pushed `v*` tag publishes both sets, with suffixed Unleashed filenames to avoid collisions. Only the release job has repository write permission. Third-party actions are pinned to full commit SHAs.

No release or tag is created by the local build script. The earlier v1.4 Momentum release completed on GitHub Actions; the new dual-target workflow still needs its own remote run.

## Troubleshooting

| Symptom | Action |
| --- | --- |
| API mismatch or missing imports | Use the matching Momentum or Unleashed build and documented SDK. Do not bypass the loader check. |
| SDK digest mismatch | Remove only the SDK ZIP named in the error under the selected target's cache, then retry. Do not replace the digest to accept an unknown file. |
| Download, TLS or proxy error | Restore network access and rerun. The script never substitutes an unverified SDK. |
| Python cannot create a virtual environment | Install the platform's Python `venv` package, or use a Python distribution containing it. |
| App not listed | Confirm `.fap` suffix, SD path and that the copy completed. Reopen the Apps browser. |
| No chip detected | Hold still for three seconds per position and move slowly. Try a known reference chip. Short RF range and unsupported chip types are expected limits; obtain a veterinary scan if needed. |
| Native mode unavailable, clock unsupported or RFID peripheral busy | Stop the attempt. Select the target's Firmware strategy in Advanced and run it. Do not bypass errors or run another RFID/iButton/NFC operation concurrently. |
|125kHz reads but134.2kHz fails | First compare firmware125 against native125. Export diagnostics for each; then compare native134.2 using the controlled hardware procedure. Unleashed also changes acquisition/decoding, so copying its carrier alone does not reproduce its receive pipeline. Antenna tuning is not an established cause. |
| Scope does not show exactly 134200 Hz | The pinned HAL quantizes to approximately 134453.78 Hz at a 64 MHz clock. Distinguish requested, calculated and measured values; see carrier documentation. |
| Save/export fails or database is corrupt | Keep scanning if needed; do not assume the result is saved. Back up app data before recovery. See the data safeguards in [architecture](architecture.md). |
| Chip number does not identify an owner | The app does not contain registry data. Use Lookup's static AAHA page on a phone or computer and enter the chip number there. |
| Auto keeps starting with an unwanted configuration | Advanced > Reset learned preferences (confirmation required). Profiles/history remain. Normal Scan Pet always uses the target's uninterrupted firmware reader; learned preferences affect only Advanced Auto Detect. |
| Corrupt learning.bin | The file is preserved and learning uses RAM defaults. Back up app data, then use the confirmed learning reset. Failed SD writes are not reported as saved. |
