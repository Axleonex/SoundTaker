"""Evaluate WAV-to-note accuracy with a versioned, performer-disjoint corpus."""

import argparse
from bisect import bisect_right
import csv
from collections import deque
from dataclasses import dataclass
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import sys


@dataclass(frozen=True)
class Note:
    start: float
    end: float
    midi: float
    reattack: bool = False


def read_truth(path):
    with path.open(encoding="utf-8-sig", newline="") as file:
        notes = []
        for row in csv.DictReader(file):
            if row.get("reattack", "0") not in ("0", "1"):
                raise ValueError(f"{path}: reattack must be 0 or 1")
            item = Note(float(row["start_s"]), float(row["end_s"]), float(row["midi"]),
                        row.get("reattack", "0") == "1")
            if not (math.isfinite(item.end) and 0 <= item.start < item.end and
                    0 <= item.midi <= 127):
                raise ValueError(f"{path}: invalid note")
            notes.append(item)
    return sorted(notes, key=lambda note: note.start)


def read_estimate(path):
    result = json.loads(path.read_text(encoding="utf-8"))
    if result["schema_version"] != 1:
        raise ValueError("Unknown SoundTaker note schema")
    rate = result["source"]["sample_rate"]
    tuning_offset = 12 * math.log2(result["analysis"]["tuning_hz"] / 440.0)
    return [Note(note["start_sample"] / rate, note["end_sample"] / rate,
                 note["midi"] + note["deviation_cents"] / 100 + tuning_offset)
            for note in result["notes"]]


def midi_events(track):
    def read_delta(position):
        value = 0
        for _ in range(4):
            byte = track[position]
            position += 1
            value = (value << 7) | (byte & 127)
            if byte < 128:
                return value, position
        raise ValueError("Invalid MIDI variable-length value")

    tick, position, running = 0, 0, None
    while position < len(track):
        delta, position = read_delta(position)
        tick += delta
        byte = track[position]
        if byte >= 128:
            running = byte
            position += 1
        if running == 0xFF:
            kind = track[position]
            length, start = read_delta(position + 1)
            position = start + length
            if position > len(track):
                raise ValueError("Truncated MIDI meta-event")
            if kind == 0x51:
                tempo = int.from_bytes(track[start:position], "big")
                if length != 3 or not tempo:
                    raise ValueError("Invalid MIDI tempo event")
                yield tick, "tempo", tempo, 0
            elif kind == 0x2F:
                return
            running = None
        elif running in (0xF0, 0xF7):
            length, start = read_delta(position)
            position = start + length
            if position > len(track):
                raise ValueError("Truncated MIDI system exclusive event")
            running = None
        else:
            if running is None or running >= 0xF0:
                raise ValueError("Invalid MIDI channel status")
            event, channel = running & 0xF0, running & 0x0F
            size = 1 if event in (0xC0, 0xD0) else 2
            payload = track[position:position + size]
            if len(payload) != size or any(value >= 128 for value in payload):
                raise ValueError("Invalid MIDI channel payload")
            if event in (0x80, 0x90) and channel != 9:
                yield tick, "on" if event == 0x90 and payload[1] else "off", payload[0], channel
            position += size
    raise ValueError("Missing MIDI end-of-track event")


def read_edited_midi(path):
    """Read the pitched note track(s) of an exported SMF 0 or 1 using its tempo map."""
    data = path.read_bytes()
    try:
        tag, length, format_id, track_count, ppqn = struct.unpack_from(">4sIHHH", data)
        if (tag != b"MThd" or length < 6 or format_id not in (0, 1) or
                not (0 < ppqn < 0x8000) or track_count == 0 or
                (format_id == 0 and track_count != 1)):
            raise ValueError("Expected MIDI format 0 or 1 with ticks per quarter note")
        position = 8 + length
        changes = {0: 500000}
        intervals = []
        for _ in range(track_count):
            tag, length = struct.unpack_from(">4sI", data, position)
            start, position = position + 8, position + 8 + length
            if tag != b"MTrk" or position > len(data):
                raise ValueError("Invalid MIDI track")
            active = {}
            for tick, kind, value, channel in midi_events(data[start:position]):
                key = (channel, value)
                if kind == "tempo":
                    changes[tick] = value
                elif kind == "on":
                    active.setdefault(key, deque()).append(tick)
                elif active.get(key):
                    onset = active[key].popleft()
                    if tick > onset:
                        intervals.append((onset, tick, value))
            if any(active.values()):
                raise ValueError("MIDI contains notes without end events")
    except (struct.error, IndexError) as error:
        raise ValueError("Truncated MIDI file") from error

    ticks, elapsed, tempos = [], [], []
    for tick, tempo in sorted(changes.items()):
        seconds = elapsed[-1] + (tick - ticks[-1]) * tempos[-1] / (ppqn * 1e6) if ticks else 0
        ticks.append(tick)
        elapsed.append(seconds)
        tempos.append(tempo)

    def seconds_at(tick):
        index = bisect_right(ticks, tick) - 1
        return elapsed[index] + (tick - ticks[index]) * tempos[index] / (ppqn * 1e6)

    return [Note(seconds_at(start), seconds_at(end), pitch)
            for start, end, pitch in sorted(intervals)]


def match(references, estimates, predicate):
    """Find a maximum one-to-one match by augmenting a bipartite graph."""
    edges = [
        [index for index, estimate in enumerate(estimates)
         if abs(reference.start - estimate.start) <= 0.05 + 1e-9
         and predicate(reference, estimate)]
        for reference in references
    ]
    left, right = {}, {}
    for start in range(len(references)):
        queue = deque([start])
        reached = {}
        seen = {start}
        finish = None
        while queue and finish is None:
            node = queue.popleft()
            for candidate in edges[node]:
                if candidate in reached:
                    continue
                reached[candidate] = node
                if candidate not in right:
                    finish = candidate
                    break
                owner = right[candidate]
                if owner not in seen:
                    seen.add(owner)
                    queue.append(owner)
        while finish is not None:
            node = reached[finish]
            previous = left.get(node)
            left[node] = finish
            right[finish] = node
            finish = previous
    return left


def same_pitch(reference, estimate):
    return abs(reference.midi - estimate.midi) <= 0.5 + 1e-9


def same_note(reference, estimate):
    tolerance = max(0.05, 0.20 * (reference.end - reference.start))
    return same_pitch(reference, estimate) and abs(reference.end - estimate.end) <= tolerance + 1e-9


def octave_error(reference, estimate):
    interval = abs(reference.midi - estimate.midi)
    octaves = round(interval / 12)
    return octaves >= 1 and abs(interval - 12 * octaves) <= 0.5 + 1e-9


def counts(references, estimates):
    onset = match(references, estimates, same_pitch)
    offsets = match(references, estimates, same_note)
    used = set(onset.values())
    octave = match(
        [note for index, note in enumerate(references) if index not in onset],
        [note for index, note in enumerate(estimates) if index not in used],
        octave_error,
    )
    return {
        "reference": len(references),
        "estimated": len(estimates),
        "onset_matches": len(onset),
        "offset_matches": len(offsets),
        "octave_errors": len(octave),
        "reattacks": sum(note.reattack for note in references),
        "matched_reattacks": sum(references[index].reattack for index in onset),
    }


def scores(data):
    def precision_recall_f1(correct):
        refs, estimates = data["reference"], data["estimated"]
        return {
            "precision": correct / estimates if estimates else None,
            "recall": correct / refs if refs else None,
            "f1": 2 * correct / (refs + estimates) if refs + estimates else None,
        }

    return {
        **data,
        "onset_pitch": precision_recall_f1(data["onset_matches"]),
        "onset_pitch_offset": precision_recall_f1(data["offset_matches"]),
        "reattack_recall": (data["matched_reattacks"] / data["reattacks"]
                            if data["reattacks"] else None),
    }


def check_corpus(manifest):
    corpus = json.loads(manifest.read_text(encoding="utf-8"))
    if corpus.get("schema_version") != 1 or corpus.get("kind") not in ("synthetic", "recorded"):
        raise ValueError("Expected a schema_version 1 synthetic or recorded manifest")
    splits = {"dev": {"performer": set(), "excerpt": set()},
              "test": {"performer": set(), "excerpt": set()}}
    ids, wav_hashes = set(), set()
    for clip in corpus["clips"]:
        label = clip["id"]
        if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_-]*", label) or label.lower() in ids:
            raise ValueError(f"Invalid or duplicate clip id {label!r}")
        ids.add(label.lower())
        split = splits[clip["split"]]
        for key in split:
            if not isinstance(clip[key], str) or not clip[key].strip():
                raise ValueError(f"{label}: missing {key}")
            split[key].add(clip[key].strip().casefold())
        for key in ("wav", "truth"):
            path = manifest.parent / clip[key]
            with path.open("rb") as file:
                actual = hashlib.file_digest(file, "sha256").hexdigest()
            if actual != clip[f"{key}_sha256"].lower():
                raise ValueError(f"{label}: {key} SHA-256 mismatch")
            if key == "wav":
                if actual in wav_hashes:
                    raise ValueError(f"{label}: duplicate audio in the corpus")
                wav_hashes.add(actual)
    for key in ("performer", "excerpt"):
        if splits["dev"][key] & splits["test"][key]:
            raise ValueError(f"Development and test overlap by {key}")
        if corpus["kind"] == "recorded" and not all(splits[split][key] for split in splits):
            raise ValueError("Recorded comparisons require both development and test clips")
    return corpus


def evaluate(executable, manifest, output, split, detectors):
    corpus = check_corpus(manifest)
    clips = [clip for clip in corpus["clips"] if clip["split"] == split]
    if not clips:
        raise ValueError(f"The {split} split is empty")
    output.mkdir()
    result = {"corpus_kind": corpus["kind"], "split": split, "detectors": {}}
    for detector in detectors:
        detector_dir = output / detector
        detector_dir.mkdir()
        rows, aggregate = {}, counts([], [])
        for clip in clips:
            directory = detector_dir / clip["id"]
            subprocess.run([str(executable.resolve()), str(manifest.parent / clip["wav"]),
                            "--out", str(directory), "--detector", detector],
                           check=True, stdout=subprocess.DEVNULL)
            data = counts(read_truth(manifest.parent / clip["truth"]),
                          read_estimate(directory / "notes.json"))
            rows[clip["id"]] = scores(data)
            for key, value in data.items():
                aggregate[key] += value
        summary = scores(aggregate)
        summary["recorded_test_gate_met"] = (
            (summary["onset_pitch"]["f1"] or 0) >= 0.85 and
            (summary["reattack_recall"] or 0) >= 0.80
        ) if corpus["kind"] == "recorded" and split == "test" else None
        result["detectors"][detector] = {"aggregate": summary, "clips": rows}
    (output / "report.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return result


def main():
    if sys.argv[1:2] == ["score-midi"]:
        parser = argparse.ArgumentParser(prog="evaluate.py score-midi",
                                         description="Score the corrected MIDI from either trial arm.")
        parser.add_argument("truth", type=Path)
        parser.add_argument("midi", type=Path)
        args = parser.parse_args(sys.argv[2:])
        try:
            print(json.dumps(scores(counts(read_truth(args.truth), read_edited_midi(args.midi))),
                             indent=2))
        except (OSError, ValueError, KeyError) as error:
            parser.exit(1, f"Scoring failed: {error}\n")
        return
    parser = argparse.ArgumentParser(
        description=__doc__,
        epilog="Use score-midi TRUTH.csv EDITED.mid to score a corrected trial export.",
    )
    parser.add_argument("executable", type=Path)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("output", type=Path, help="A new directory for the report and clip exports")
    parser.add_argument("--split", choices=("dev", "test"), default="test")
    parser.add_argument("--detector", choices=("yin", "mpm", "both"), default="both")
    args = parser.parse_args()
    detectors = ("yin", "mpm") if args.detector == "both" else (args.detector,)
    try:
        result = evaluate(args.executable, args.manifest, args.output, args.split, detectors)
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Evaluation failed: {error}\n")
    for detector, data in result["detectors"].items():
        summary = data["aggregate"]
        print(detector, json.dumps(summary))


if __name__ == "__main__":
    main()
