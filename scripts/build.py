#!/usr/bin/env python3
"""Build the app against the checksum-locked release SDK, without flashing hardware."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parent.parent
CACHE = ROOT / ".cache"
DIST = ROOT / "dist"
LOCK_FILES = {"momentum": "firmware.lock.json", "unleashed": "unleashed.lock.json"}


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def run(*args, env=None):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, env=env, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firmware", choices=LOCK_FILES, default="momentum")
    args = parser.parse_args()
    lock = json.loads((ROOT / "scripts" / LOCK_FILES[args.firmware]).read_text())
    cache = CACHE / args.firmware
    dist = DIST if args.firmware == "momentum" else DIST / args.firmware
    ufbt_home = CACHE / ("ufbt" if args.firmware == "momentum" else "ufbt-unleashed")
    cache.mkdir(parents=True, exist_ok=True)
    sdk = cache / "sdk" / lock["sdk_url"].rsplit("/", 1)[1]
    sdk.parent.mkdir(exist_ok=True)
    if not sdk.exists():
        temporary = sdk.with_suffix(".download")
        with urllib.request.urlopen(lock["sdk_url"]) as response, temporary.open("wb") as target:
            shutil.copyfileobj(response, target)
        temporary.replace(sdk)
    if sha256(sdk) != lock["sdk_sha256"]:
        raise SystemExit(f"SDK checksum mismatch: remove {sdk} and retry. No build performed.")

    venv = CACHE / "build-venv"
    python = venv / "bin/python"
    if not python.exists():
        run(sys.executable, "-m", "venv", venv)
    run(python, "-m", "pip", "install", "--disable-pip-version-check", "-r", ROOT / "scripts/requirements-build.txt")
    ufbt = venv / "bin/ufbt"
    env = os.environ.copy()
    env.update(
        UFBT_HOME=str(ufbt_home),
        PET_FIRMWARE=args.firmware,
        FBT_TOOLCHAIN_PATH=str(CACHE / "compiler"),
        FBT_TOOLCHAIN_VERSION=lock["toolchain_version"],
        SOURCE_DATE_EPOCH=str(lock["source_date_epoch"]),
    )
    # Always redeploy the verified SDK: never trust a previously selected channel.
    run(ufbt, "update", "--hw-target", lock["hardware_target"], "--local", sdk, env=env)
    run(ufbt, "fap_pet_chip_reader", "STRICT_FAP_IMPORT_CHECK=1", env=env)
    compiled = ufbt_home / "build/pet_chip_reader.fap"
    if not compiled.is_file():
        raise SystemExit(f"Build did not produce {compiled}")
    dist.mkdir(parents=True, exist_ok=True)
    artifact = dist / "pet_chip_reader.fap"
    shutil.copyfile(compiled, artifact)
    manifest = dict(lock)
    manifest["application_version"] = re.search(
        r'fap_version\s*=\s*"([^"]+)"', (ROOT / "application.fam").read_text()).group(1)
    manifest["artifact"] = artifact.name
    manifest["artifact_sha256"] = sha256(artifact)
    manifest["artifact_bytes"] = artifact.stat().st_size
    manifest["hardware_validation"] = "Controlled carrier/transponder comparison outstanding; see docs/hardware_validation.md"
    manifest["scanner_modes"] = ["Auto Detect", "Firmware Compatibility", "FDX-B Native", "Standard Native", "Native alternating"]
    manifest["default_scanner_mode"] = "Firmware Compatibility"
    carrier = 134200 if args.firmware == "unleashed" else 125000
    manifest["default_carrier_hz"] = carrier
    manifest["default_backend"] = "firmware_lfrfid_worker"
    manifest["default_strategy_name"] = (
        "Firmware 134.2k" if args.firmware == "unleashed" else "Firmware 125k"
    )
    manifest["firmware_worker_read_type"] = (
        "LFRFIDWorkerReadTypeASK134" if args.firmware == "unleashed" else "LFRFIDWorkerReadTypeASKOnly"
    )
    manifest["cold_start_configuration"] = f"Firmware Compatibility, {carrier} Hz"
    manifest["native_requested_carriers_hz"] = [125000, 134200]
    manifest["physical_carrier_measurement"] = "Not measured"
    manifest_path = dist / "build-manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")

    # Fixed ZIP metadata avoids host timestamps and filesystem traversal order.
    package = dist / f"pet-chip-reader-{lock['version']}.zip"
    paths = [ROOT / "README.md", ROOT / "LICENSE", artifact, manifest_path]
    for directory in ("docs", "scripts", "src", "assets", "tests"):
        folder = ROOT / directory
        if folder.is_dir():
            paths.extend(path for path in folder.rglob("*") if path.is_file() and "__pycache__" not in path.parts)
    paths.extend(ROOT.glob("*.c"))
    paths.extend(ROOT.glob("*.h"))
    paths.append(ROOT / "application.fam")
    # Both firmware bundles use the same install paths, never the other target's dist files.
    archive_paths = {artifact: "dist/pet_chip_reader.fap", manifest_path: "dist/build-manifest.json"}
    with zipfile.ZipFile(package, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for path in sorted(set(paths)):
            name = archive_paths.get(path, path.relative_to(ROOT).as_posix())
            info = zipfile.ZipInfo(name, date_time=(2025, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o100644 << 16
            archive.writestr(info, path.read_bytes())
    checksums = dist / "SHA256SUMS"
    checksums.write_text("".join(f"{sha256(path)}  {path.name}\n" for path in (artifact, manifest_path, package)))
    print(checksums.read_text(), end="")


if __name__ == "__main__":
    main()
