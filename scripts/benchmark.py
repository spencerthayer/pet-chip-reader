#!/usr/bin/env python3
"""Collect exported scanner snapshots and summarize controlled RF trials, offline."""
import argparse
import csv
import io
from pathlib import Path
import statistics
import re

COLUMNS = ["configuration", "attempt", "orientation", "distance_mm", "strategy", "active_configuration",
           "scan_duration_ms", "validated_detections", "time_to_first_ms", "frequency_switches",
           "cleanup_complete", "error", "reference_match", "measured_hz", "relative_amplitude",
           "firmware", "commit", "firmware_first_frames", "native_125_frames", "native_134_frames"]
STRATEGIES = {"A": "Firmware 125000", "A134": "Firmware 134200", "B": "Native 125000", "C": "Native 134200", "D": "Auto Detect"}


def capture(text, args):
    values = dict(line.split(": ", 1) for line in text.splitlines() if ": " in line)
    if values.get("Strategy") != STRATEGIES[args.configuration]:
        raise ValueError("Snapshot strategy does not match selected comparison configuration")
    required = ["Active backend/carrier", "Scan duration", "Validated detections", "Frequency switches",
                "Cleanup complete", "Init/acquisition error"]
    if any(key not in values for key in required):
        raise ValueError("Incomplete diagnostic snapshot")
    duration = int(values["Scan duration"].removesuffix(" ms"))
    detections = int(values["Validated detections"])
    if duration < 0 or detections not in (0, 1) or values["Cleanup complete"] not in ("yes", "no"):
        raise ValueError("Invalid diagnostic counters")
    first = int(values["Time to first detection"].removesuffix(" ms")) if detections else ""
    if detections and not 0 <= first <= duration:
        raise ValueError("Invalid first-detection time")
    if args.reference_match == "yes" and not detections:
        raise ValueError("Cannot match a reference without a validated detection")
    row = dict(zip(COLUMNS, [args.configuration, args.attempt, args.orientation, args.distance_mm,
        values["Strategy"], values["Active backend/carrier"], duration, detections, first,
        int(values["Frequency switches"]), values["Cleanup complete"], values["Init/acquisition error"],
        args.reference_match, args.measured_hz or "", args.relative_amplitude or "",
        values.get("Running firmware", ""), values.get("Commit", "")]))
    for key, section, counter in [
        ("firmware_first_frames", "Firmware (?:125000|134200)", "First accepted-frame callbacks"),
        ("native_125_frames", "Native 125000", "Accepted frames"),
        ("native_134_frames", "Native 134200", "Accepted frames"),
    ]:
        match = re.search(r"^" + section + r"\n(?:(?!\n\n).)*?^" + counter + r": (\d+)$", text, re.M | re.S)
        row[key] = match.group(1) if match else ""
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv", type=Path, help="Local CSV trial record, created on first capture")
    parser.add_argument("--capture", type=Path, help="Exported diagnostics.txt for one completed attempt")
    parser.add_argument("--configuration", choices=STRATEGIES)
    parser.add_argument("--attempt", help="Unique trial identifier")
    parser.add_argument("--orientation", help="Fixed jig orientation label")
    parser.add_argument("--distance-mm", type=float)
    parser.add_argument("--reference-match", choices=["yes", "no", "unknown"], default="unknown")
    parser.add_argument("--measured-hz", type=float, help="Optional oscilloscope measurement, never a calculated value")
    parser.add_argument("--relative-amplitude", type=float, help="Optional pickup amplitude from fixed setup")
    args = parser.parse_args()
    try:
        rows = []
        if args.csv.exists():
            with args.csv.open(newline="") as stream:
                reader = csv.DictReader(stream)
                if reader.fieldnames != COLUMNS:
                    raise ValueError("Unexpected CSV schema; keep the existing file and choose a new output")
                rows = list(reader)
        if args.capture:
            if not args.configuration or not args.attempt or not args.orientation or args.distance_mm is None:
                raise ValueError("Capture requires configuration, attempt, orientation and distance-mm")
            if args.distance_mm < 0 or any(value is not None and value <= 0 for value in (args.measured_hz, args.relative_amplitude)):
                raise ValueError("Distance must be nonnegative; supplied measurements must be positive")
            if any(row["attempt"] == args.attempt for row in rows):
                raise ValueError("Attempt already recorded; do not count it twice")
            row = capture(args.capture.read_text(), args)
            output = io.StringIO(newline="")
            writer = csv.DictWriter(output, fieldnames=COLUMNS)
            if not args.csv.exists():
                writer.writeheader()
            writer.writerow(row)
            with args.csv.open("a", newline="") as stream:
                stream.write(output.getvalue())
            rows.append(row)
        for config in STRATEGIES:
            trials = [row for row in rows if row["configuration"] == config]
            if not trials:
                continue
            successes = [row for row in trials if int(row["validated_detections"]) == 1]
            times = [int(row["time_to_first_ms"]) for row in successes]
            matches = sum(row["reference_match"] == "yes" for row in successes)
            errors = sum(row["error"] != "none reported" for row in trials)
            incomplete = sum(row["cleanup_complete"] != "yes" for row in trials)
            timing = f"median {statistics.median(times):g} ms, range {min(times)}..{max(times)} ms" if times else "no detection times"
            print(f"{config}: {len(successes)}/{len(trials)} validated; {matches} reference matches; {errors} errors; {incomplete} incomplete cleanups; {timing}")
    except (ValueError, KeyError, OSError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
