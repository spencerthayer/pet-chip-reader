#!/usr/bin/env python3
"""Synthetic snapshots test aggregation, not physical scanning performance."""
import csv
from pathlib import Path
import subprocess
import sys
import tempfile


def run():
    root = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix="pet-benchmark-") as directory:
        path = Path(directory)
        report, output = path / "diagnostics.txt", path / "attempts.csv"
        base = "Strategy: Firmware 125000\nActive backend/carrier: Firmware 125000\nScan duration: 5000 ms\nFrequency switches: 0\nCleanup complete: yes\nInit/acquisition error: none reported\n"
        command = [sys.executable, str(root / "scripts/benchmark.py"), str(output), "--capture", str(report),
                   "--configuration", "A", "--orientation", "flat", "--distance-mm", "1"]
        report.write_text(base + "Validated detections: 1\nTime to first detection: 1234 ms\n"
            "Running firmware: Momentum test\nCommit: synthetic\n\n"
            "Firmware 125000\nSessions: 1\nDuration: 5000 ms\nFirst accepted-frame callbacks: 1\n\n"
            "Native 134200\nSessions: 1\nDuration: 1000 ms\nCapture events (may be noise): 123\nAccepted frames: 4\n")
        result = subprocess.run(command + ["--attempt", "synthetic-1", "--reference-match", "yes"], capture_output=True, text=True, check=True)
        assert "1/1 validated; 1 reference matches" in result.stdout and "median 1234 ms" in result.stdout
        before = output.read_bytes()
        duplicate = subprocess.run(command + ["--attempt", "synthetic-1"], capture_output=True)
        assert duplicate.returncode != 0 and output.read_bytes() == before
        report.write_text(base + "Validated detections: 0\n")
        invalid = subprocess.run(command + ["--attempt", "invalid", "--reference-match", "yes"], capture_output=True)
        assert invalid.returncode != 0 and output.read_bytes() == before
        result = subprocess.run(command + ["--attempt", "synthetic-2"], capture_output=True, text=True, check=True)
        assert "1/2 validated" in result.stdout
        report.write_text(base.replace("Firmware 125000", "Native 134200") + "Validated detections: 0\n")
        assert subprocess.run(command + ["--attempt", "wrong-mode"], capture_output=True).returncode != 0
        with output.open(newline="") as stream:
            rows = list(csv.DictReader(stream))
        assert len(rows) == 2 and rows[0]["measured_hz"] == "" and rows[0]["relative_amplitude"] == ""
        assert rows[1]["time_to_first_ms"] == "" and rows[1]["reference_match"] == "unknown"
        assert rows[0]["firmware"] == "Momentum test" and rows[0]["commit"] == "synthetic"
        assert rows[0]["firmware_first_frames"] == "1" and rows[0]["native_134_frames"] == "4"
        assert rows[0]["native_125_frames"] == "" and rows[1]["firmware_first_frames"] == ""
        report.write_text(base.replace("125000", "134200") + "Validated detections: 1\n"
            "Time to first detection: 1000 ms\nRunning firmware: Unleashed test\nCommit: synthetic\n\n"
            "Firmware 134200\nSessions: 1\nDuration: 5000 ms\nFirst accepted-frame callbacks: 1\n")
        unleashed_command = command.copy()
        unleashed_command[unleashed_command.index("A")] = "A134"
        result = subprocess.run(unleashed_command + ["--attempt", "synthetic-unleashed"], capture_output=True, text=True, check=True)
        assert "A134: 1/1 validated" in result.stdout
        with output.open(newline="") as stream:
            last = list(csv.DictReader(stream))[-1]
        assert last["strategy"]=="Firmware 134200" and last["firmware_first_frames"]=="1"
    print("benchmark: snapshot capture, duplicate/mode protection, failures and independently parsed summary passed")


if __name__ == "__main__":
    run()
