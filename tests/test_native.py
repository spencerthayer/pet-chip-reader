#!/usr/bin/env python3
"""Exercise production scanner with host HAL seams and optional pinned decoder."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

PIN = "e1784e7418d8b074e971983ceb6fef0f37e52ae4"
ROOT = Path(__file__).resolve().parents[1]


def run(firmware_repo=None):
    if firmware_repo:
        if not Path(firmware_repo).is_dir():
            raise SystemExit(f"Firmware checkout does not exist: {firmware_repo}")
        revision = subprocess.run(
            ["git", "-C", str(firmware_repo), "rev-parse", "--verify", f"{PIN}^{{commit}}"],
            capture_output=True, text=True,
        )
        if revision.returncode or revision.stdout.strip() != PIN:
            raise SystemExit(f"Firmware checkout must contain pinned Momentum commit {PIN}")
    with tempfile.TemporaryDirectory(prefix="pet-native-tests-") as directory:
        tmp = Path(directory)
        sources = [ROOT / "src/rfid/scanner_backend.c", ROOT / "tests/test_native_scanner.c"]
        flags = ["-I", str(ROOT / "tests/mocks_native")]
        if firmware_repo:
            sdk = ROOT / ".cache/ufbt/current/sdk_headers/f7_sdk"
            if not sdk.is_dir():
                raise SystemExit("Pinned decoder test requires the installed f7 SDK headers")
            for name in ("lib/lfrfid/protocols/protocol_fdx_b.c", "lib/lfrfid/protocols/protocol_fdx_b.h", "lib/bit_lib/bit_lib.c"):
                output = tmp / Path(name).name
                output.write_bytes(subprocess.check_output(["git", "-C", str(firmware_repo), "show", f"{PIN}:{name}"]))
                if output.suffix == ".c":
                    sources.append(output)
            flags += ["-DPET_REAL_FDXB", "-I", str(sdk), "-I", str(sdk / "lib"),
                      "-I", str(sdk / "lib/bit_lib"), "-I", str(sdk / "lib/lfrfid/protocols")]
        executable = tmp / "test_native_scanner"
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-fshort-enums", "-g", "-pthread",
                        *flags, *map(str, sources), "-o", str(executable)], check=True)
        subprocess.run([str(executable)], check=True, timeout=20)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firmware-repo", type=Path,
                        help=f"Momentum checkout containing {PIN}; enables real decoder/CRC tests and requires installed SDK headers. Omit for SDK-independent HAL-seam tests.")
    run(parser.parse_args().firmware_repo)
