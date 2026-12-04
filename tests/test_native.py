#!/usr/bin/env python3
"""Exercise production scanner with host HAL seams and optional pinned decoder."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

PIN = "e1784e7418d8b074e971983ceb6fef0f37e52ae4"
ROOT = Path(__file__).resolve().parents[1]


def run(firmware_repo=None, firmware="momentum"):
    pin = PIN if firmware == "momentum" else "9c6327764c18fc8376b5941aa8bde79fe681fe8f"
    if firmware_repo:
        if not Path(firmware_repo).is_dir():
            raise SystemExit(f"Firmware checkout does not exist: {firmware_repo}")
        revision = subprocess.run(
            ["git", "-C", str(firmware_repo), "rev-parse", "--verify", f"{pin}^{{commit}}"],
            capture_output=True, text=True,
        )
        if revision.returncode or revision.stdout.strip() != pin:
            raise SystemExit(f"Firmware checkout must contain pinned {firmware} commit {pin}")
    with tempfile.TemporaryDirectory(prefix="pet-native-tests-") as directory:
        tmp = Path(directory)
        sources = [ROOT / "src/rfid/scanner_backend.c", ROOT / "tests/test_native_scanner.c"]
        flags = ["-I", str(ROOT / "tests/mocks_native")]
        if firmware_repo:
            home = "ufbt" if firmware == "momentum" else "ufbt-unleashed"
            sdk = ROOT / f".cache/{home}/current/sdk_headers/f7_sdk"
            if not sdk.is_dir():
                raise SystemExit("Pinned decoder test requires the installed f7 SDK headers")
            names = ["lib/lfrfid/protocols/protocol_fdx_b.c", "lib/lfrfid/protocols/protocol_fdx_b.h",
                     "lib/lfrfid/protocols/protocol_fdx_a.c", "lib/bit_lib/bit_lib.c",
                     "lib/lfrfid/tools/fsk_demod.c", "lib/lfrfid/tools/fsk_demod.h",
                     "lib/lfrfid/tools/fsk_ocs.c", "lib/lfrfid/tools/fsk_osc.h"]
            if firmware == "unleashed":
                # The decoder's descriptor references a write-request formatter.
                # Link the unmodified dependency in host tests only; no writes run.
                names += ["lib/lfrfid/protocols/lfrfid_write_fill.h", "lib/lfrfid/protocols/lfrfid_write_fill.c"]
            for name in names:
                # FDX-A includes <lfrfid/tools/...>, which the SDK headers do not ship.
                output = tmp / (Path(name).relative_to("lib") if "/tools/" in name else Path(name).name)
                output.parent.mkdir(parents=True, exist_ok=True)
                output.write_bytes(subprocess.check_output(["git", "-C", str(firmware_repo), "show", f"{pin}:{name}"]))
                if output.suffix == ".c":
                    sources.append(output)
            flags += ["-DPET_REAL_FDXB", "-I", str(sdk), "-I", str(sdk / "lib"),
                      "-I", str(sdk / "lib/bit_lib"), "-I", str(sdk / "lib/lfrfid/protocols"), "-I", str(tmp)]
        executable = tmp / "test_native_scanner"
        for target in (("momentum", "unleashed") if firmware == "momentum" else ("unleashed",)):
            defines = ["-DPET_FIRMWARE_UNLEASHED"] if target == "unleashed" else []
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-fshort-enums", "-g", "-pthread",
                            *defines, *flags, *map(str, sources), "-o", str(executable)], check=True)
            subprocess.run([str(executable)], check=True, timeout=20)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firmware", choices=("momentum", "unleashed"), default="momentum")
    parser.add_argument("--firmware-repo", type=Path,
                        help="Checkout containing the selected locked firmware revision; enables real decoder/CRC tests after SDK installation.")
    args = parser.parse_args()
    run(args.firmware_repo, args.firmware)
