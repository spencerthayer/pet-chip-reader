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
    fixture = root / "tests/fixtures/pin_bursts.csv"
    scores = subprocess.run([str(signal), str(fixture)], check=True, capture_output=True, text=True).stdout.split()
    analyze = runpy.run_path(str(root / "scripts/analyze_pin_capture.py"))
    rows = list(analyze["load"](fixture))
    assert len(scores) == 2 * len(rows)
    for row, role, score in zip(rows, scores[0::2], scores[1::2]):
        expected = analyze["bit_score"](row["samples"], row["offsets"], row["cpu_hz"], row["carrier_hz"])
        assert role == row["condition"] and abs(float(score) - expected) < 1e-4, (role, score, expected)
print("relative signal: bit-timing score on recorded cat/desk bursts, C matches analyzer, smoothing and line bands passed")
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
    assert len(data["profiles"]) == 3 and len(data["history"]) == 6
    first = data["profiles"][0]
    assert first["protocol"] == "FDX-B" and first["id"] == "985000000000123"
    assert first["name"] == 'Milo, "cat"'
    assert first["notes"] == "Line one\nLine two\\end"
    assert first["first"] == 90 and first["last"] == 120
    assert data["history"][0]["scan"] == 0
    assert data["history"][1]["scan"] == 100
    assert rows[0]["protocol"] == "FDX-B" and rows[0]["id"] == first["id"]
    assert rows[0]["name"] == first["name"] and rows[0]["notes"] == first["notes"]
    assert rows[3]["type"] == "scan" and rows[3]["scan_rtc_epoch"] == "0"
    assert len(first["raw"]) == 22 and rows[0]["raw"] == first["raw"]
    # FDX-A: 10 hex digits without parity bits; raw keeps the 5 decoded bytes.
    fdxa = data["profiles"][2]
    assert fdxa["protocol"] == "FDX-A" and fdxa["id"] == "0123336709" and fdxa["raw"] == "0123B36789"
    assert data["history"][5]["protocol"] == "FDX-A" and data["history"][5]["scan"] == 300
    assert rows[2]["protocol"] == "FDX-A" and rows[2]["id"] == fdxa["id"] and rows[2]["raw"] == fdxa["raw"]
print("exports: independent CSV/JSON parsing, protocol column and zero-preserving identifiers passed")

# The default mode uses HAL mocks only. Supplying the research checkout additionally
# exercises the unmodified pinned firmware decoder with synthetic capture timings.
runpy.run_path(str(root / "tests/test_native.py"))["run"](os.environ.get("PET_FIRMWARE_REPO"))
runpy.run_path(str(root / "tests/test_settings.py"))["run"]()
runpy.run_path(str(root / "tests/test_learning_storage.py"))["run"]()
runpy.run_path(str(root / "tests/test_benchmark.py"))["run"]()
