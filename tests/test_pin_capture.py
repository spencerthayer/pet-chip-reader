#!/usr/bin/env python3
"""Compile the capture writer, then read its output with the offline analyzer."""
import os
from pathlib import Path
import runpy
import subprocess
import tempfile


def run():
    root = Path(__file__).resolve().parents[1]
    analyze = runpy.run_path(str(root / "scripts/analyze_pin_capture.py"))
    with tempfile.TemporaryDirectory(prefix="pet-pin-") as directory:
        path = Path(directory)
        executable = path / "test_pin_capture"
        subprocess.run([
            os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g",
            str(root / "src/rfid/pin_capture.c"), str(root / "tests/test_pin_capture.c"),
            "-lm", "-o", str(executable),
        ], check=True)
        subprocess.run([str(executable), directory], check=True)

        rows = list(analyze["load"](path / "visible.csv"))
        assert len(rows) == 40 * 16
        assert rows[0]["condition"] == "carrier_off" and rows[0]["carrier_hz"] == 0
        assert len(rows[0]["samples"]) == 512 and rows[0]["offsets"][1] == 96 and rows[0]["cpu_hz"] == 64000000

        visible = analyze["summarize"](rows, 1000)
        for source in ("carrier", "reader"):
            assert visible[(source, "no_chip")]["bursts"] == 30  # 10 settling bursts skipped
            code, message = analyze["verdict"](visible, source)
            assert code == "visible", (source, message)
        # Carrier ripple is removed by the one-period average; raw spread keeps it.
        no_chip = visible[("carrier", "no_chip")]
        assert no_chip["raw_spread"] > 70 and no_chip["env_spread"] < 15
        assert visible[("carrier", "chip_0cm")]["env_spread"] > 500
        # The reader's dips to 0 show as low-rail bursts without masking the verdict.
        assert abs(visible[("reader", "no_chip")]["low_rail_bursts"] - 1 / 3) < 0.05
        assert visible[("carrier", "no_chip")]["low_rail_bursts"] == 0

        flat = analyze["summarize"](analyze["load"](path / "flat.csv"), 1000)
        for source in ("carrier", "reader"):
            code, message = analyze["verdict"](flat, source)
            assert code == "absent", (source, message)
        partial = {key: value for key, value in flat.items() if not key[1].startswith("chip")}
        assert analyze["verdict"](partial, "carrier")[0] == "incomplete"
        text = analyze["report"](visible)
        assert "carrier: visible" in text and "reader: visible" in text
        search = visible[("reader", "search_frame")], visible[("reader", "search_noframe")]
        assert search[0]["bursts"] + search[1]["bursts"] == 30 and search[0]["frames"] == search[0]["bursts"]
        assert search[0]["env_spread"] > 5 * search[1]["env_spread"] and "search: bit score" in text
    print("pin capture analysis: writer round trip, carrier-ripple removal, low-rail bursts and verdicts passed")


if __name__ == "__main__":
    run()
