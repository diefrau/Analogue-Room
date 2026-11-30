"""Measure calibration WAVs and optionally compare them with aligned reference captures."""

import argparse
import json
import math
import struct
import sys
import wave
from pathlib import Path


def read_pcm(path, note_on_ms, hold_ms):
    with wave.open(str(path), "rb") as stream:
        rate = stream.getframerate()
        channels = stream.getnchannels()
        width = stream.getsampwidth()
        if channels not in (1, 2) or width not in (2, 3, 4):
            raise ValueError(f"{path}: expected mono or stereo 16/24/32-bit integer PCM")
        start = round(rate * note_on_ms / 1000)
        frames = round(rate * (hold_ms + 200) / 1000)
        if start < 0 or start + frames > stream.getnframes():
            raise ValueError(f"{path}: expected the complete note and at least 200 ms of release")
        stream.setpos(start)
        raw = stream.readframes(frames)
    if len(raw) != frames * channels * width:
        raise ValueError(f"{path}: truncated PCM data")
    if width == 3:
        pcm = [int.from_bytes(raw[i:i + width], "little", signed=True) for i in range(0, len(raw), width)]
    else:
        pcm = [value for (value,) in struct.iter_unpack("<h" if width == 2 else "<i", raw)]
    scale = float(1 << (width * 8 - 1))
    return rate, [[sample / scale for sample in pcm[i::channels]] for i in range(channels)]


def tone_power(samples, frequency, sample_rate):
    coefficient = 2 * math.cos(math.tau * frequency / sample_rate)
    previous = older = 0.0
    for sample in samples:
        previous, older = sample + coefficient * previous - older, previous
    return max(0.0, previous * previous + older * older - coefficient * previous * older)


def estimate_pitch(samples, nominal, rate):
    # Search near the scheduled MIDI note so strong harmonics cannot win over the fundamental.
    width = nominal * 0.08
    step = min(1.0, rate / (3 * len(samples)))
    count = math.ceil(width / step)
    candidates = [nominal + n * step for n in range(-count, count + 1)]
    powers = [tone_power(samples, frequency, rate) for frequency in candidates]
    index = max(range(len(powers)), key=powers.__getitem__)
    if index in (0, len(powers) - 1) or powers[index] < (len(samples) * 0.00001) ** 2:
        return None, 0.0
    a, b, c = powers[index - 1:index + 2]
    denominator = a - 2 * b + c
    offset = 0.5 * (a - c) / denominator if denominator else 0.0
    pitch = candidates[index] + offset * step
    return pitch, tone_power(samples, pitch, rate)


def decibels(amplitude):
    return round(20 * math.log10(amplitude), 2) if amplitude > 0 else None


def rms(samples):
    return math.sqrt(sum(sample * sample for sample in samples) / len(samples))


def measure(samples, rate, nominal, hold_ms):
    hold = round(rate * hold_ms / 1000)
    steady = samples[round(hold * 0.4):round(hold * 0.8)]
    early = samples[:round(rate * 0.040)]
    tail = samples[hold + round(rate * 0.100):]
    weighted = [
        sample * (0.5 - 0.5 * math.cos(math.tau * i / (len(steady) - 1)))
        for i, sample in enumerate(steady)
    ]
    pitch, fundamental_power = estimate_pitch(weighted, nominal, rate)
    harmonics = {}
    for multiple in range(2, 9):
        power = tone_power(weighted, pitch * multiple, rate) if pitch and pitch * multiple < rate / 2 else 0
        harmonics[f"H{multiple}"] = decibels(math.sqrt(power / fundamental_power)) if power else None
    return {
        "steadyRmsDbfs": decibels(rms(steady)),
        "steadyPeakDbfs": decibels(max(map(abs, steady))),
        "attackFirst40MsRmsDbfs": decibels(rms(early)),
        "release100To200MsRmsDbfs": decibels(rms(tail)),
        "pitchHz": round(pitch, 3) if pitch else None,
        "pitchCentsFromNominal": round(1200 * math.log2(pitch / nominal), 2) if pitch else None,
        "harmonicsDbRelativeToH1": harmonics,
    }


def channel_metrics(rate, tracks, nominal, hold_ms, compare_mono):
    if len(tracks) == 2 and not compare_mono:
        return {key: measure(track, rate, nominal, hold_ms) for key, track in zip(("L", "R"), tracks)}
    mono = tracks[0] if len(tracks) == 1 else [(left + right) * 0.5 for left, right in zip(*tracks)]
    return {"mono": measure(mono, rate, nominal, hold_ms)}


def subtract(current, reference):
    difference = {}
    for key, value in current.items():
        baseline = reference[key]
        if isinstance(value, dict):
            difference[key] = subtract(value, baseline)
        else:
            difference[key] = round(value - baseline, 3) if value is not None and baseline is not None else None
    return difference


def analyze(model_dir, reference_dir, reference_note_on_ms):
    manifest = json.loads((model_dir / "calibration.json").read_text(encoding="utf-8"))
    if manifest["formatVersion"] != 1:
        raise ValueError("Unsupported calibration manifest version")
    nominal = float(manifest["fundamentalHz"])
    hold_ms = float(manifest["holdMs"])
    onset_ms = float(manifest["noteOnMs"])
    if not all(map(math.isfinite, (nominal, hold_ms, onset_ms))) or not (20 <= nominal <= 2000 and 100 <= hold_ms <= 5000):
        raise ValueError("Invalid note frequency or duration in calibration manifest")
    reference_onset = onset_ms if reference_note_on_ms is None else reference_note_on_ms
    if not math.isfinite(reference_onset) or reference_onset < 0:
        raise ValueError("Reference note-on offset must be a finite non-negative number")
    report = {"noteHz": nominal, "holdMs": hold_ms, "modelNoteOnMs": onset_ms, "signals": {}}
    if reference_dir is not None:
        report.update(referenceNoteOnMs=reference_onset, missingReferences=[])

    matches = 0
    for signal in manifest["signals"]:
        name = signal["file"]
        if Path(name).name != name or not name.endswith(".wav"):
            raise ValueError(f"Invalid signal filename: {name}")
        model_rate, model = read_pcm(model_dir / name, onset_ms, hold_ms)
        result = {"settings": signal, "modelSampleRate": model_rate}
        reference_file = reference_dir / name if reference_dir is not None else None
        if reference_file is not None and reference_file.is_file():
            reference_rate, reference = read_pcm(reference_file, reference_onset, hold_ms)
            compare_mono = min(len(model), len(reference)) == 1
            result["model"] = channel_metrics(model_rate, model, nominal, hold_ms, compare_mono)
            result["referenceSampleRate"] = reference_rate
            result["reference"] = channel_metrics(reference_rate, reference, nominal, hold_ms, compare_mono)
            result["modelMinusReference"] = subtract(result["model"], result["reference"])
            matches += 1
        else:
            if reference_dir is not None:
                report["missingReferences"].append(name)
            result["model"] = channel_metrics(model_rate, model, nominal, hold_ms, compare_mono=False)
        report["signals"][name] = result
    if reference_dir is not None and matches == 0:
        raise ValueError("No matching WAV filenames were found in the reference directory")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("model", type=Path, help="Directory created by CalibrationRender")
    parser.add_argument("--reference", type=Path, help="Directory with matching reference WAV filenames")
    parser.add_argument("--reference-note-on-ms", type=float, help="Note-on offset of the reference recordings")
    parser.add_argument("--output", type=Path, help="Write JSON to this new file instead of stdout")
    args = parser.parse_args()
    if args.reference_note_on_ms is not None and args.reference is None:
        parser.error("--reference-note-on-ms requires --reference")
    try:
        report = analyze(args.model, args.reference, args.reference_note_on_ms)
        encoded = json.dumps(report, indent=2, allow_nan=False) + "\n"
        if args.output is None:
            print(encoded, end="")
        else:
            with args.output.open("x", encoding="utf-8") as target:
                target.write(encoded)
    except (KeyError, TypeError, ValueError, EOFError, OSError, wave.Error) as error:
        print(f"Calibration comparison: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
