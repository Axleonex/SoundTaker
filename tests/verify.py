"""Run offline end-to-end checks or generate the independent host fixture."""

import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import wave
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from evaluate import Note, counts, evaluate, match, read_edited_midi  # noqa: E402


HOST_NOTES = (
    Note(0.325, 0.540, 52),
    Note(0.540, 0.790, 52, True),
    Note(0.875, 1.125, 55),
    Note(1.290, 1.585, 52),
)


def make_wave(path, notes, rate=48000, seconds=2.0, width=2, stereo=False, missing=False,
              repetitions=1, sustain=False):
    scale = (1 << (8 * width - 1)) - 1
    audio = bytearray()
    positions = [(round(note.start * rate), round(note.end * rate), note.midi) for note in notes]
    index = 0
    for sample in range(round(seconds * rate)):
        while index < len(positions) and sample >= positions[index][1]:
            index += 1
        value = 0.0
        if index < len(positions) and sample >= positions[index][0]:
            start, _, midi = positions[index]
            time = (sample - start) / rate
            phase = math.tau * 440 * 2 ** ((midi - 69) / 12) * time
            envelope = min(time / 0.002, 1.0) * (1 if sustain else math.exp(-8 * time))
            if missing:
                tone = 0.45 * math.sin(2 * phase) + 0.35 * math.sin(3 * phase)
            else:
                tone = 0.65 * math.sin(phase) + 0.20 * math.sin(2 * phase)
            value = envelope * tone
        integer = round(value * scale)
        audio.extend(integer.to_bytes(width, "little", signed=True))
        if stereo:
            audio.extend((-integer).to_bytes(width, "little", signed=True))
    with wave.open(str(path), "wb") as output:
        output.setparams((2 if stereo else 1, width, rate, 0, "NONE", "not compressed"))
        output.setnframes(len(audio) // (width * (2 if stereo else 1)) * repetitions)
        for _ in range(repetitions):
            output.writeframesraw(audio)


def write_truth(path, notes):
    with path.open("w", encoding="utf-8", newline="") as file:
        writer = csv.writer(file)
        writer.writerow(("start_s", "end_s", "midi", "reattack"))
        writer.writerows((note.start, note.end, note.midi, int(note.reattack)) for note in notes)


def vlq(value):
    packed = [value & 127]
    while value >= 128:
        value >>= 7
        packed.append((value & 127) | 128)
    return bytes(reversed(packed))


def write_fixture(directory):
    directory.mkdir()
    make_wave(directory / "host-timing.wav", HOST_NOTES)
    write_truth(directory / "expected-notes.csv", HOST_NOTES)
    track = bytearray(b"\x00\xff\x51\x03\x07\xa1\x20")
    labels = []
    previous_tick = 0
    for note in HOST_NOTES:
        start = round(note.start * 1920)
        end = round(note.end * 1920)
        pitch = int(note.midi)
        track += vlq(start - previous_tick) + bytes([0x90, pitch, 80])
        track += vlq(end - start) + bytes([0x80, pitch, 0])
        previous_tick = end
        labels.append(f"{note.start + 2.5:.6f}\t{note.end + 2.5:.6f}\t{pitch}")
    track += b"\x00\xff\x2f\x00"
    header = struct.pack(">4sIHHH4sI", b"MThd", 6, 0, 1, 960, b"MTrk", len(track))
    (directory / "reference.mid").write_bytes(header + track)
    (directory / "labels-at-2.5s.txt").write_text("\n".join(labels) + "\n", encoding="utf-8")


def read_midi(path):
    data = path.read_bytes()
    assert struct.unpack_from(">4sIHHH", data) == (b"MThd", 6, 0, 1, 960)
    assert struct.unpack_from(">4sI", data, 14) == (b"MTrk", len(data) - 22)
    cursor, ticks = 22, 0
    tempo, pending, notes = None, None, []
    while cursor < len(data):
        delta = 0
        while True:
            byte = data[cursor]
            cursor += 1
            delta = (delta << 7) | (byte & 127)
            if byte < 128:
                break
        ticks += delta
        status = data[cursor]
        if status == 0xff:
            kind, size = data[cursor + 1:cursor + 3]
            if kind == 0x51:
                assert size == 3
                tempo = int.from_bytes(data[cursor + 3:cursor + 6], "big")
            elif kind == 0x2f:
                assert size == 0 and cursor + 3 == len(data) and pending is None
            else:
                raise AssertionError(f"Unexpected meta event: {kind}")
            cursor += 3 + size
            continue
        pitch, velocity = data[cursor + 1:cursor + 3]
        assert tempo == 500000
        if status == 0x90 and velocity > 0:
            assert pending is None
            pending = (pitch, ticks)
        else:
            assert status == 0x80 and pending and pending[0] == pitch and ticks > pending[1]
            notes.append((pitch, pending[1], ticks))
            pending = None
        cursor += 3
    return notes


def run_cli(executable, source, directory, *options, ok=True):
    result = subprocess.run([str(executable.resolve()), str(source), "--out", str(directory),
                             *options], capture_output=True, text=True)
    assert (result.returncode == 0) == ok, result
    if ok:
        return json.loads((directory / "notes.json").read_text(encoding="utf-8"))
    return result.stderr


def check_exports(data, output, expected, offset):
    sample_rate = data["source"]["sample_rate"]
    notes = data["notes"]
    assert [note["midi"] for note in notes] == [note.midi for note in expected], notes
    midi = read_midi(output / "notes.mid")
    song = ET.parse(output / "notes.mmp")
    assert song.find("head").get("bpm") == "120"
    assert song.find(".//instrument").get("name") == "tripleoscillator"
    pattern = song.findall(".//pattern/note")
    assert len(pattern) == len(notes)
    for event, note in zip(pattern, notes):
        start = int(event.get("pos"))
        assert int(event.get("key")) + 12 == note["midi"]
        assert abs(start - note["start_sample"] * 96 / sample_rate) <= 0.5
        assert abs(start + int(event.get("len")) - note["end_sample"] * 96 / sample_rate) <= 0.5
    labels = (output / "audacity-labels.txt").read_text().splitlines()
    assert len(midi) == len(labels) == len(notes)
    with (output / "notes.csv").open(newline="") as file:
        csv_notes = list(csv.DictReader(file))
    assert len(csv_notes) == len(notes)
    assert len((output / "notes.txt").read_text().splitlines()) == len(notes) + 1
    previous_end = 0
    for actual, expected_note, midi_note, label, row in zip(notes, expected, midi, labels, csv_notes):
        start, end = actual["start_sample"], actual["end_sample"]
        assert previous_end <= start < end <= data["source"]["sample_count"], notes
        assert abs(start / sample_rate - expected_note.start) <= 0.05, (expected_note, actual)
        assert abs(end / sample_rate - expected_note.end) <= 0.05, (expected_note, actual)
        assert midi_note == (actual["midi"], round(start / sample_rate * 1920),
                             round(end / sample_rate * 1920))
        label_start, label_end, label_name = label.split("\t")
        assert abs(float(label_start) - (start / sample_rate + offset)) < 1e-6
        assert abs(float(label_end) - (end / sample_rate + offset)) < 1e-6
        assert label_name == row["note"] and int(row["midi"]) == actual["midi"]
        assert (int(row["start_sample"]), int(row["end_sample"])) == (start, end)
        previous_end = end


def verify(executable, temporary):
    fixture = temporary / "host"
    write_fixture(fixture)
    assert read_midi(fixture / "reference.mid") == [
        (int(note.midi), round(note.start * 1920), round(note.end * 1920)) for note in HOST_NOTES
    ]
    assert counts(HOST_NOTES, read_edited_midi(fixture / "reference.mid"))["offset_matches"] == 4
    host_midi = temporary / "two-track.mid"
    tempo = b"\x00\xff\x51\x03\x0f\x42\x40\x00\xff\x2f\x00"
    notes = vlq(240) + b"\x90\x34\x50" + vlq(480) + b"\x34\x00\x00\xff\x2f\x00"
    host_midi.write_bytes(
        struct.pack(">4sIHHH", b"MThd", 6, 1, 2, 480) +
        b"".join(struct.pack(">4sI", b"MTrk", len(track)) + track for track in (tempo, notes))
    )
    assert read_edited_midi(host_midi) == [Note(0.5, 1.5, 52)]
    for detector in ("yin", "mpm"):
        output = temporary / detector
        data = run_cli(executable, fixture / "host-timing.wav", output, "--detector", detector,
                       "--label-offset", "2.5")
        check_exports(data, output, HOST_NOTES, 2.5)

        output = temporary / f"{detector}-eof"
        source = temporary / "Mélodie 44.wav"
        expected = (Note(0.251, 0.5, 45),)
        make_wave(source, expected, rate=44100, seconds=0.5, width=3,
                  stereo=True, missing=True, sustain=True)
        data = run_cli(executable, source, output, "--detector", detector)
        assert data["source"]["filename"] == source.name
        assert data["source"]["selected_channel"] == "left"
        assert data["notes"][-1]["end_sample"] == 22050
        check_exports(data, output, expected, 0)

    silence = temporary / "silence.wav"
    make_wave(silence, ())
    out = temporary / "silent"
    assert run_cli(executable, silence, out)["notes"] == []
    assert read_midi(out / "notes.mid") == []
    before = (out / "notes.json").read_bytes()
    assert "already exists" in run_cli(executable, silence, out, ok=False)
    assert (out / "notes.json").read_bytes() == before
    bad = temporary / "truncated.wav"
    bad.write_bytes(silence.read_bytes()[:-7])
    missing = temporary / "failed"
    assert run_cli(executable, bad, missing, ok=False)
    assert not missing.exists()
    assert "finite number" in run_cli(executable, silence, missing, "--min-hz", "nan", ok=False)
    assert not missing.exists()
    assert "right channel" in run_cli(executable, silence, missing, "--channel", "right", ok=False)

    odd = temporary / "odd-mono-24.wav"
    make_wave(odd, HOST_NOTES, width=3, seconds=96001 / 48000)
    output = temporary / "odd-exports"
    data = run_cli(executable, odd, output)
    assert data["source"]["sample_count"] == 96001
    check_exports(data, output, HOST_NOTES, 0)
    # Keep the RIFF size consistent while truncating the actual PCM payload.
    truncated = bytearray(odd.read_bytes()[:-1])
    struct.pack_into("<I", truncated, 4, len(truncated) - 8)
    bad.write_bytes(truncated)
    assert "beyond the container" in run_cli(executable, bad, missing, ok=False)
    empty = temporary / "empty.wav"
    make_wave(empty, (), seconds=0)
    assert "no complete PCM" in run_cli(executable, empty, missing, ok=False)
    assert not missing.exists()

    # Verify maximum matching with a case in which greedy assignment loses a match.
    assert len(match([Note(0.10, 0.2, 52), Note(0.14, 0.2, 52)],
                     [Note(0.14, 0.2, 52), Note(0.06, 0.2, 52)], lambda *_: True)) == 2
    assert counts([Note(0, 1, 52, True)], [Note(0, 1, 64)])["octave_errors"] == 1
    clip = {"id": "synthetic-host", "performer": "synth-1", "excerpt": "host-pattern",
            "split": "test", "wav": "host-timing.wav", "truth": "expected-notes.csv"}
    for key in ("wav", "truth"):
        clip[f"{key}_sha256"] = hashlib.sha256((fixture / clip[key]).read_bytes()).hexdigest()
    manifest = fixture / "manifest.json"
    manifest.write_text(json.dumps({"schema_version": 1, "kind": "synthetic", "clips": [clip]}))
    result = evaluate(executable, manifest, temporary / "evaluation", "test", ("yin", "mpm"))
    for detector in result["detectors"].values():
        assert detector["aggregate"]["onset_pitch"]["f1"] == 1.0
        assert detector["aggregate"]["onset_pitch_offset"]["f1"] == 1.0
        assert detector["aggregate"]["reattack_recall"] == 1.0
        assert detector["aggregate"]["recorded_test_gate_met"] is None
    print("Passed pitch, reattacks, leading silence, PCM resampling, EOF, exports, and evaluator checks.")


def verify_desktop(executable, temporary):
    fixture = temporary / "fixture"
    write_fixture(fixture)
    output = temporary / "editor-workflow"
    subprocess.run([str(executable.resolve()), "--verify-workflow",
                    str(fixture / "host-timing.wav"), str(output)],
                   check=True, timeout=45)
    exports = list(output.rglob("notes.json"))
    assert exports, "The editor did not save note exports"
    for path in exports:
        data = json.loads(path.read_text(encoding="utf-8"))
        assert data["source"]["sample_rate"] == 48000
        assert any(note["origin"] == "edited" for note in data["notes"])
        midi = read_edited_midi(path.with_name("notes.mid"))
        assert [note.midi for note in midi] == [note["midi"] for note in data["notes"]]
        for note, exported in zip(data["notes"], midi, strict=True):
            assert abs(note["start_sample"] / 48000 - exported.start) <= 1 / 1920
            assert abs(note["end_sample"] / 48000 - exported.end) <= 1 / 1920
        for name in ("notes.txt", "notes.csv", "audacity-labels.txt"):
            assert path.with_name(name).stat().st_size > 0
    print("Passed the Windows editor load, edit, project reload and export workflow.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", nargs="?", type=Path)
    parser.add_argument("--write-host-fixture", type=Path)
    parser.add_argument("--write-performance-wav", type=Path)
    parser.add_argument("--verify-desktop", type=Path)
    args = parser.parse_args()
    if args.verify_desktop:
        with tempfile.TemporaryDirectory(prefix="soundtaker-desktop-") as directory:
            verify_desktop(args.verify_desktop, Path(directory))
    elif args.write_host_fixture:
        write_fixture(args.write_host_fixture)
    elif args.write_performance_wav:
        if args.write_performance_wav.exists():
            parser.error("Performance WAV already exists")
        make_wave(args.write_performance_wav, HOST_NOTES, seconds=2.0, repetitions=300)
    elif args.executable:
        with tempfile.TemporaryDirectory(prefix="soundtaker-") as directory:
            verify(args.executable, Path(directory))
    else:
        parser.error("Provide the executable or a fixture output path")


if __name__ == "__main__":
    main()
