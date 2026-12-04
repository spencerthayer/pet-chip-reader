#!/usr/bin/env python3
"""Compile production portable code, run assertions, parse actual exports independently."""
import csv
import json
import os
from pathlib import Path
import runpy
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="pet-signal-") as signal_dir:
    signal = Path(signal_dir) / "test_relative_signal"
    subprocess.run([
        os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g",
        str(root / "src/rfid/relative_signal.c"), str(root / "tests/test_relative_signal.c"),
        "-lm", "-o", str(signal),
    ], check=True)
    subprocess.run([str(signal)], check=True)
print("relative signal: carrier peak, deadband, median, and line bands passed")
runpy.run_path(str(root / "tests/test_pin_capture.py"))["run"]()
with tempfile.TemporaryDirectory(prefix="pet-chip-tests-") as directory:
    executable = Path(directory) / "test_pet_core"
    subprocess.run([
        os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g",
        str(root / "src/pet_core.c"), str(root / "tests/test_pet_core.c"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable), directory], check=True)
    with (Path(directory) / "export.csv").open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    with (Path(directory) / "export.json").open() as stream:
        data = json.load(stream)
    assert len(data["profiles"]) == 2 and len(data["history"]) == 5
    first = data["profiles"][0]
    assert first["id"] == "985000000000123"
    assert first["name"] == 'Milo, "cat"'
    assert first["notes"] == "Line one\nLine two\\end"
    assert first["first"] == 90 and first["last"] == 120
    assert data["history"][0]["scan"] == 0
    assert data["history"][1]["scan"] == 100
    assert rows[0]["id"] == first["id"]
    assert rows[0]["name"] == first["name"] and rows[0]["notes"] == first["notes"]
    assert rows[2]["scan_rtc_epoch"] == "0"
    assert len(first["raw"]) == 22 and rows[0]["raw"] == first["raw"]
print("exports: independent CSV/JSON parsing and zero-preserving identifiers passed")

# The default mode uses HAL mocks only. Supplying the research checkout additionally
# exercises the unmodified pinned firmware decoder with synthetic capture timings.
runpy.run_path(str(root / "tests/test_native.py"))["run"](os.environ.get("PET_FIRMWARE_REPO"))
runpy.run_path(str(root / "tests/test_settings.py"))["run"]()
runpy.run_path(str(root / "tests/test_learning_storage.py"))["run"]()
runpy.run_path(str(root / "tests/test_benchmark.py"))["run"]()
