"""Generate fixtures externally and test the editor's bundled or external FFmpeg."""

import csv
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import wave

from verify import Note, make_wave, read_midi


def fixtures(ffmpeg, root):
    def encode(*args):
        subprocess.run(
            [ffmpeg, "-hide_banner", "-loglevel", "error", "-y", *args], check=True, timeout=60
        )

    first, second = root / "first.wav", root / "second.wav"
    make_wave(first, [Note(0.4, 0.9, 52)], rate=44100)
    make_wave(second, [Note(0.4, 0.9, 57)], rate=44100)
    mp3 = root / "Guitare \u266a & takes.MP3"
    mp4 = root / "Two tracks \u65e5.mp4"
    mp3_mp4 = root / "MP3 track.mp4"
    silent = root / "Video only.mp4"
    color = "color=s=96x64:r=20:d=3"
    encode("-i", first, "-c:a", "libmp3lame", "-b:a", "128k", mp3)
    encode("-f", "lavfi", "-i", color, "-i", first, "-itsoffset", "0.35", "-i", second,
           "-map", "0:v:0", "-map", "1:a:0", "-map", "2:a:0", "-c:v", "mpeg4", "-c:a", "aac",
           "-metadata:s:a:0", "language=eng", "-metadata:s:a:1", "language=jpn", mp4)
    encode("-f", "lavfi", "-i", color, "-c:v", "mpeg4", silent)
    encode("-f", "lavfi", "-i", color, "-i", first, "-c:v", "mpeg4", "-c:a", "libmp3lame", mp3_mp4)
    return mp3, mp4, mp3_mp4, silent


def verify_exports(output, source, pitch, onset):
    for name in ("notes.mid", "notes.mmp", "audacity-labels.txt", "notes.csv", "notes.json"):
        assert (output / name).read_bytes() == (output / "all-notes" / name).read_bytes(), name
    data = json.loads((output / "notes.json").read_text(encoding="utf-8"))
    assert data["source"]["filename"] == source.name
    notes = data["notes"]
    assert [note["midi"] for note in notes] == [pitch], notes
    start, end = notes[0]["start_sample"], notes[0]["end_sample"]
    assert abs(start / 48000 - onset) <= 0.055, notes
    assert read_midi(output / "notes.mid") == [(pitch, (start + 12) // 25, (end + 12) // 25)]
    with (output / "notes.csv").open(newline="") as file:
        row, = csv.DictReader(file)
    assert (int(row["start_sample"]), int(row["end_sample"])) == (start, end)
    label_start, label_end, label_name = (output / "audacity-labels.txt").read_text().strip().split("\t")
    assert abs(float(label_start) - start / 48000) < 1e-6
    assert abs(float(label_end) - end / 48000) < 1e-6
    assert label_name == row["note"]
    with wave.open(str(output / "source.wav"), "rb") as audio:
        assert (audio.getframerate(), audio.getnchannels(), audio.getsampwidth()) == (48000, 1, 3)
        assert audio.getnframes() == data["source"]["sample_count"] > end
    project, link, original, *_ = (output / "verification.stk").read_text(encoding="utf-8").splitlines()
    assert project == "SoundTakerProject 2"
    sidecar = Path(json.loads(link))
    assert sidecar.parent == Path(".")
    assert json.loads(original) == source.name
    assert (output / sidecar).read_bytes() == (output / "source.wav").read_bytes()


def verify(executable, ffmpeg, root):
    assert (ffmpeg.parent / "ffprobe.exe").is_file(), "FFmpeg must be accompanied by ffprobe.exe"
    unconfigured_env = os.environ.copy()
    unconfigured_env.pop("SOUNDTAKER_FFMPEG_DIR", None)
    external_env = dict(unconfigured_env, SOUNDTAKER_FFMPEG_DIR=str(ffmpeg.parent))
    invalid_env = dict(unconfigured_env, SOUNDTAKER_FFMPEG_DIR=str(root / "missing-converter"))
    mp3, mp4, mp3_mp4, silent = fixtures(ffmpeg, root)
    # A developer may already have installed a converter beside the app.
    # Isolate the missing-converter check from that installation.
    standalone_exe = executable
    import_env = external_env
    if (executable.parent / "ffmpeg").exists():
        import_env = unconfigured_env
        standalone = root / "standalone"
        standalone.mkdir()
        standalone_exe = standalone / executable.name
        shutil.copyfile(executable, standalone_exe)
        for library in executable.parent.glob("*.dll"):
            shutil.copyfile(library, standalone / library.name)
    corrupt = root / "Broken.MP4"
    corrupt.write_bytes(b"This is not an MP4")
    for name, source, track, pitch, onset in (
        ("mp3", mp3, 0, 52, 0.4),
        ("mp4-mp3", mp3_mp4, 0, 52, 0.4),
        ("mp4-first", mp4, 0, 52, 0.4),
        ("mp4-delayed", mp4, 1, 57, 0.75),
    ):
        output = root / name
        original = hashlib.sha256(source.read_bytes()).hexdigest()
        run = subprocess.run([executable, "--verify-media", source, output, str(track)], timeout=45,
                             env=import_env)
        message = output / "error.txt"
        assert run.returncode == 0, message.read_text() if message.exists() else run
        verify_exports(output, source, pitch, onset)
        assert hashlib.sha256(source.read_bytes()).hexdigest() == original
    for name, source, track, phrase, environment in (
        ("video-only", silent, 0, "no audio tracks", import_env),
        ("corrupt", corrupt, 0, "Could not read", import_env),
        ("bad-index", mp4, 2, "out of range", import_env),
        ("invalid-converter", mp4, 0, "Set SOUNDTAKER_FFMPEG_DIR", invalid_env),
        ("missing-converter", mp4, 0, "MP3 and MP4 import requires FFmpeg", unconfigured_env),
    ):
        program = standalone_exe if name == "missing-converter" else executable
        output = root / f"failed-{name}"
        run = subprocess.run([program, "--verify-media", source, output, str(track)], timeout=45,
                             env=environment)
        assert run.returncode != 0
        assert phrase in (output / "error.txt").read_text()
        assert len(list(output.iterdir())) == 1


if __name__ == "__main__":
    executable, ffmpeg = (Path(arg).resolve() for arg in sys.argv[1:3])
    if len(sys.argv) == 4:
        directory = Path(sys.argv[3]).resolve()
        directory.mkdir()
        verify(executable, ffmpeg, directory)
    else:
        with tempfile.TemporaryDirectory(prefix="soundtaker-media-") as temporary:
            verify(executable, ffmpeg, Path(temporary))
