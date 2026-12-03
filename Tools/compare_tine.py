"""Measure paired dry and prototype Suitcase renders."""

import argparse
import json
import math
import sys
import wave
from pathlib import Path

from compare_calibration import decibels, measure, read_pcm, rms, subtract, tone_power


def measure_tine(samples, rate, nominal, hold):
    result = measure(samples, rate, nominal, hold)
    pitch = result["pitchHz"] or nominal
    for name, start_ms, end_ms in (("attackModesDb", 0, 40), ("heldModesDb", 160, 240)):
        section = samples[round(rate * start_ms / 1000):round(rate * end_ms / 1000)]
        windowed = [
            sample * (0.5 - 0.5 * math.cos(math.tau * i / (len(section) - 1)))
            for i, sample in enumerate(section)
        ]
        fundamental = tone_power(windowed, pitch, rate)
        result[name] = {}
        for label, ratio in (("2.74x", 2.74), ("6.90x", 6.9)):
            power = tone_power(windowed, pitch * ratio, rate) if pitch * ratio < rate / 2 else 0
            result[name][label] = decibels(math.sqrt(power / fundamental)) if fundamental and power else None
    return result


def analyze(directory):
    manifest = json.loads((directory / "tine-comparison.json").read_text(encoding="utf-8"))
    if manifest["formatVersion"] != 1:
        raise ValueError("Unsupported tine comparison manifest version")
    onset = manifest["noteOnMs"]
    hold = manifest["holdMs"]
    pairs = []
    for pair in manifest["pairs"]:
        name = pair["name"]
        if Path(name).name != name:
            raise ValueError(f"Invalid render name: {name}")
        dry_rate, dry = read_pcm(directory / f"{name}-dry.wav", onset, hold)
        wet_rate, wet = read_pcm(directory / f"{name}-suitcase.wav", onset, hold)
        if dry_rate != wet_rate or len(dry) != 2 or len(wet) != 2:
            raise ValueError(f"{name}: expected stereo pairs at the same sample rate")
        nominal = 440 * 2 ** ((pair["note"] - 69) / 12)
        dry_metrics = measure_tine(dry[0], dry_rate, nominal, hold)
        wet_metrics = {label: measure_tine(channel, wet_rate, nominal, hold) for label, channel in zip(("L", "R"), wet)}
        count = round(dry_rate * hold / 1000)
        wet_rms = (sum(rms(channel[:count]) ** 2 for channel in wet) / 2) ** 0.5
        dry_rms = rms(dry[0][:count])
        window = max(1, round(dry_rate * 0.020))
        balance = []
        for start in range(0, count - window + 1, window):
            left, right = (rms(channel[start:start + window]) for channel in wet)
            if min(left, right) > 0:
                balance.append(decibels(left / right))
        pairs.append({
            **pair,
            "wetMinusDryHoldLevelDb": decibels(wet_rms / dry_rms),
            "leftMinusRightDbRange": [min(balance), max(balance)] if balance else None,
            "dry": dry_metrics,
            "suitcase": wet_metrics,
            "suitcaseMinusDry": {label: subtract(values, dry_metrics) for label, values in wet_metrics.items()},
        })
    return {"sampleRate": manifest["sampleRate"], "preamp": manifest["preamp"], "pairs": pairs}


def compare_baseline(report, baseline):
    previous = {(pair["note"], pair["velocity"]): pair for pair in baseline["pairs"]}
    if len(previous) != len(report["pairs"]):
        raise ValueError("Baseline and current renders have different strike grids")
    for pair in report["pairs"]:
        prior = previous[(pair["note"], pair["velocity"])]
        pair["dryMinusBaseline"] = subtract(pair["dry"], prior["dry"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--baseline", type=Path, help="Previous render directory for comparing dry voicing")
    parser.add_argument("--output", type=Path, help="Write JSON to this new file instead of stdout")
    args = parser.parse_args()
    try:
        data = analyze(args.directory)
        if args.baseline:
            compare_baseline(data, analyze(args.baseline))
        report = json.dumps(data, indent=2, allow_nan=False) + "\n"
        if args.output:
            with args.output.open("x", encoding="utf-8") as target:
                target.write(report)
        else:
            print(report, end="")
    except (KeyError, TypeError, ValueError, ZeroDivisionError, EOFError, OSError, wave.Error) as error:
        print(f"Tine comparison: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
