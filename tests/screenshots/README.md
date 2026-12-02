# Documentation screenshots

This separate app includes the production UI source and draws the actual Flipper widgets. Its app ID is `pet_chip_docs`, its display name is `Pet Chip Screenshots`, and its entry point remains `pet_chip_reader_app`. It is not a release app or a replacement for Pet Chip.

All profile/result/history images use synthetic payload `985000000000123`, name `Milo`, notes `Demo profile`, and timestamp `2026-01-02 12:00:00 UTC`. Payload encoding matches `make_tag(raw, 985, 123)` in `tests/test_pet_core.c`. No decoder callback, physical chip read, learned success, RF measurements, or RSSI is represented. The scan image is a static production view with no reader running. Diagnostics report no scan attempted. These images cannot establish v1.3/v1.4 hardware-read success.

The documentation build uses only `/ext/apps_data/pet_chip_reader_screenshots`, never the production data directory. Each launch resets its in-memory fixture. Interactive edits, exports, and confirmation actions can write only to that isolated directory. Scan actions are intercepted and ticks do not run production scan logic. No scanner worker is started and no scan/result notification is sent. The fixture does not modify the device RTC.

## Production hook

The production UI guards `PET_DIR` with `#ifndef PET_DIR`. Documentation builds call `pet_documentation_ready(app, argument)` after loading records and allocating views, instead of normal startup. The hook is defined after including the production source; release builds do not compile or call it.

## Build and capture

Run only after the production source changes are final. From the repository root, use the existing build virtual environment and checksum-locked SDK in a separate uFBT home, so production build outputs remain untouched:

```bash
.cache/build-venv/bin/python - <<'PY'
import hashlib, json, os, pathlib, subprocess
root = pathlib.Path.cwd()
lock = json.loads((root / 'scripts/firmware.lock.json').read_text())
sdk = root / '.cache/sdk' / lock['sdk_url'].rsplit('/', 1)[1]
assert hashlib.sha256(sdk.read_bytes()).hexdigest() == lock['sdk_sha256']
env = dict(os.environ, UFBT_HOME=str(root / '.cache/ufbt-screenshots'),
           FBT_TOOLCHAIN_PATH=str(root / '.cache/compiler'),
           FBT_TOOLCHAIN_VERSION=lock['toolchain_version'],
           SOURCE_DATE_EPOCH=str(lock['source_date_epoch']))
ufbt = str(root / '.cache/build-venv/bin/ufbt')
app = root / 'tests/screenshots'
subprocess.run([ufbt, 'update', '--hw-target', lock['hardware_target'], '--local', str(sdk)], cwd=app, env=env, check=True)
subprocess.run([ufbt, 'fap_pet_chip_docs', 'STRICT_FAP_IMPORT_CHECK=1'], cwd=app, env=env, check=True)
PY
```

Artifact: `.cache/ufbt-screenshots/build/pet_chip_docs.fap`. Copy only this documentation FAP to a distinct path on the device. Do not overwrite the release FAP. Launch with the firmware loader CLI, for example `loader open /ext/apps/Tools/pet_chip_docs.fap profile`, and capture the device framebuffer using the normal screenshot tool. Close the app before launching the next screen.

Supported screen arguments: `home`, `scan`, `result`, `actions`, `saved-pets`, `profile`, `profile-actions`, `history`, `details`, `lookup`, `settings`, `advanced`, `diagnostics`, `export`, `edit-name`, `edit-notes`, `confirm-delete`, `confirm-clear`, `confirm-reset`, `help`. An absent or unknown argument opens Home.

Save captures as `assets/readme/screens/<screen>.png`. Retain this provenance when presenting result or scan screenshots: documentation fixture rendered on device, not evidence of a new RF read.

USB capture, after installing the separate documentation FAP:

```bash
python3.11 tests/screenshots/capture.py --port /dev/cu.usbmodemFLIPPER
```

Use a Python environment with `pyserial` installed. `--sdk-scripts` selects the SDK scripts directory and `--output` selects the PNG directory. The helper refuses to begin when any app is running, opens each documentation screen, captures a 4x nearest-neighbor framebuffer PNG, exits the documentation app with Back, and verifies the loader is idle before continuing. It does not install/remove FAPs, flash firmware, or close unrelated apps. Back exits the documentation app immediately.
