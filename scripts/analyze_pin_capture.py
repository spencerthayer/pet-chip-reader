#!/usr/bin/env python3
"""Summarize pin_capture.csv from Advanced > Pin capture.

Answers one question: does the RFID receive pin (PC5) carry a swing that depends on
a chip, beyond what the carrier, a hand, or nothing at all produce?

Per burst it measures the raw sample spread, the envelope spread after averaging
over one carrier period (by sample time), and the bit-timing score the scan screen's
rel % uses: crossings of the comparator level whose spacing fits FDX-B half-bit or
bit timing. Rows are grouped by source and condition; medians of steady bursts are
compared. Counts are 12-bit over the ADC scale (2.048 V)."""
import argparse
import csv
from pathlib import Path
import statistics
CONDITIONS = ["carrier_off", "no_chip", "hand", "search_noframe", "search_frame",
              "chip_0cm", "chip_1cm", "chip_2cm", "chip_3cm", "chip_5cm"]
CHIPS = CONDITIONS[5:]
SOURCES = ["off", "carrier", "reader"]
LOW_RAIL = 8  # Matches PET_PIN_LOW_RAIL.
# Match src/rfid/relative_signal.h.
THRESHOLD, HYSTERESIS, TOLERANCE, FLOOR = 1212, 60, 0.2, 1.0
INTEGER_FIELDS = ("run_epoch", "run_seq", "carrier_hz", "burst", "source_ms", "decodes",
                  "frame_sensed", "cpu_hz", "adc_scale_mv", "count")


def load(path):
    with Path(path).open(newline="") as stream:
        for line, row in enumerate(csv.DictReader(stream), start=2):
            for field in INTEGER_FIELDS:
                row[field] = int(row[field])
            row["samples"] = [int(value) for value in row["samples"].split()]
            row["offsets"] = [int(value) for value in row["offsets"].split()]
            if not row["count"] == len(row["samples"]) == len(row["offsets"]):
                raise SystemExit(f"{path}:{line}: count does not match samples/offsets")
            yield row


def percentile(ordered, percent):
    """Same index rule as the app: (count - 1) * percent // 100."""
    return ordered[(len(ordered) - 1) * percent // 100]


def envelope(samples, offsets, window):
    """Centered moving average over `window` cycles of sample time."""
    half = window / 2
    result = []
    low = high = 0
    total = 0
    for offset in offsets:
        while high < len(offsets) and offsets[high] <= offset + half:
            total += samples[high]
            high += 1
        while offsets[low] < offset - half:
            total -= samples[low]
            low += 1
        result.append(total / (high - low))
    return result


def bit_score(samples, offsets, cpu_hz, carrier_hz):
    """Same as pet_signal_bit_score: good^2 / gaps between hysteretic threshold crossings."""
    half = 16 * cpu_hz / carrier_hz
    state, crossings = None, []
    for value, offset in zip(samples, offsets):
        level = 1 if value > THRESHOLD + HYSTERESIS else 0 if value < THRESHOLD - HYSTERESIS else None
        if level is None:
            continue
        if state is not None and level != state:
            crossings.append(offset)
        state = level
    gaps = [b - a for a, b in zip(crossings, crossings[1:])]
    good = sum(1 for gap in gaps if round(gap / half) in (1, 2) and abs(gap / half - round(gap / half)) < TOLERANCE)
    return good * good / len(gaps) if gaps else 0.0


def burst_metrics(row, carrier_hz):
    samples, offsets = row["samples"], row["offsets"]
    ordered = sorted(samples)
    smooth = envelope(samples, offsets, row["cpu_hz"] / carrier_hz)
    smooth_ordered = sorted(smooth)
    ripple = (sum((a - b) ** 2 for a, b in zip(samples, smooth)) / len(samples)) ** 0.5
    seconds = offsets[-1] / row["cpu_hz"]
    return {
        "p2": percentile(ordered, 2), "p50": ordered[len(ordered) // 2], "p98": percentile(ordered, 98),
        "min": ordered[0], "max": ordered[-1],
        "low_rail": ordered[0] <= LOW_RAIL,
        "raw_spread": percentile(ordered, 98) - percentile(ordered, 2),
        "env_spread": percentile(smooth_ordered, 98) - percentile(smooth_ordered, 2),
        "ripple": ripple,
        "rate_khz": (len(samples) - 1) / seconds / 1000 if seconds else 0.0,
        "bit": bit_score(samples, offsets, row["cpu_hz"], carrier_hz),
    }


def summarize(rows, settle_ms=1000):
    """Medians of steady bursts per (source, condition)."""
    rows = list(rows)
    carriers = [row["carrier_hz"] for row in rows if row["carrier_hz"]]
    nominal = max(carriers) if carriers else 125000
    groups = {}
    for row in rows:
        condition = row["condition"]
        if condition == "search":  # Split a search by whether the decoder was accepting frames.
            condition = "search_frame" if row["frame_sensed"] else "search_noframe"
        key = (row["source"], condition)
        group = groups.setdefault(key, {"bursts": [], "decodes": 0, "frames": 0, "skipped": 0})
        group["decodes"] = max(group["decodes"], row["decodes"])
        if row["source_ms"] < settle_ms:
            group["skipped"] += 1
            continue
        group["frames"] += row["frame_sensed"]
        group["bursts"].append(burst_metrics(row, row["carrier_hz"] or nominal))
    summary = {}
    for key, group in groups.items():
        bursts = group["bursts"]
        entry = {"bursts": len(bursts), "skipped": group["skipped"], "decodes": group["decodes"],
                 "frames": group["frames"]}
        if bursts:
            for name in ("p2", "p50", "p98", "min", "max", "raw_spread", "env_spread", "ripple", "rate_khz", "bit"):
                entry[name] = statistics.median(burst[name] for burst in bursts)
            entry["low_rail_bursts"] = sum(burst["low_rail"] for burst in bursts) / len(bursts)
            entry["chip_bursts"] = sum(burst["bit"] > FLOOR for burst in bursts) / len(bursts)
        summary[key] = entry
    return summary


def verdict(summary, source):
    """Return (code, message). code: visible, absent, inconclusive or incomplete."""
    def spread(condition):
        entry = summary.get((source, condition))
        return entry["env_spread"] if entry and entry["bursts"] else None
    controls = [value for value in (spread("no_chip"), spread("hand")) if value is not None]
    chips = [(condition, spread(condition)) for condition in CHIPS if spread(condition) is not None]
    if not controls or not chips:
        return "incomplete", "needs steady no_chip or hand bursts and at least one chip row"
    floor = max(max(controls), 1.0)
    ratios = [(condition, value / floor) for condition, value in chips]
    text = ", ".join(f"{condition} {ratio:.1f}x" for condition, ratio in ratios)
    falling = all(a[1] >= b[1] * 0.9 for a, b in zip(ratios, ratios[1:]))
    if ratios[0][1] >= 2.0 and falling:
        return "visible", f"chip swing stands out from the controls and falls with distance ({text})"
    if max(ratio for _, ratio in ratios) < 1.3:
        return "absent", f"no chip-dependent swing beyond the no-chip/hand controls ({text})"
    return "inconclusive", f"chip rows differ from the controls without a clear distance trend ({text})"


def report(summary):
    lines = ["Medians of steady bursts. Counts: 12-bit over 2.048 V. env = after averaging one carrier period.",
             "bit = chip bit-timing score (rel % input); chip% = bursts scoring above the 0% floor.",
             f"{'source':8} {'condition':14} {'n':>3} {'p2':>5} {'p50':>5} {'p98':>5} {'min':>5} {'max':>5} "
             f"{'low%':>5} {'raw':>5} {'env':>6} {'ripple':>6} {'kS/s':>6} {'bit':>5} {'chip%':>5} {'reads':>5}"]
    order = {name: index for index, name in enumerate(CONDITIONS)}
    keys = sorted(summary, key=lambda key: (SOURCES.index(key[0]) if key[0] in SOURCES else 9,
                                            order.get(key[1], 99), key[1]))
    for key in keys:
        entry = summary[key]
        if not entry["bursts"]:
            lines.append(f"{key[0]:8} {key[1]:14} {0:>3}  (no steady bursts; {entry['skipped']} settling)")
            continue
        lines.append(
            f"{key[0]:8} {key[1]:14} {entry['bursts']:>3} {entry['p2']:>5.0f} {entry['p50']:>5.0f} "
            f"{entry['p98']:>5.0f} {entry['min']:>5.0f} {entry['max']:>5.0f} "
            f"{entry['low_rail_bursts'] * 100:>5.0f} {entry['raw_spread']:>5.0f} {entry['env_spread']:>6.1f} "
            f"{entry['ripple']:>6.1f} {entry['rate_khz']:>6.0f} {entry['bit']:>5.1f} "
            f"{entry['chip_bursts'] * 100:>5.0f} {entry['decodes']:>5}")
    lines.append("")
    for source in ("carrier", "reader"):
        code, message = verdict(summary, source)
        lines.append(f"{source}: {code}: {message}")
    frame, quiet = summary.get(("reader", "search_frame")), summary.get(("reader", "search_noframe"))
    if frame and quiet and frame["bursts"] and quiet["bursts"]:
        lines.append(f"search: bit score {frame['bit']:.1f} with decoder frames vs {quiet['bit']:.1f} without; "
                     f"{quiet['chip_bursts'] * 100:.0f}% of no-frame bursts above the floor, "
                     f"validated reads {max(frame['decodes'], quiet['decodes'])}")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("csv", type=Path, help="pin_capture.csv copied from apps_data/pet_chip_reader/")
    parser.add_argument("--settle-ms", type=int, default=1000,
                        help="ignore bursts this soon after a source (re)starts (default 1000)")
    args = parser.parse_args()
    print(report(summarize(load(args.csv), args.settle_ms)))


if __name__ == "__main__":
    main()
