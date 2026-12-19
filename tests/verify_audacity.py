"""Exercise the Audacity analyzer with a local Nyquist 3.22 interpreter."""
from array import array
import math
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
import wave

PLUGIN = Path(__file__).resolve().parents[1] / "docs/app/SoundTaker.ny"


def check(ny, folder, rate, stereo):
    source = folder / "input.wav"
    samples = array("h")
    for i in range(2 * rate):
        t = i / rate
        frequency = 440 if t < 1 else 329.63
        active = 0.2 <= t < 0.5 or 0.6 <= t < 0.9 or 1 <= t < 1.6 or 1.8 <= t < 1.82
        if stereo:
            samples.append(0)
        samples.append(round(16000 * math.sin(math.tau * frequency * t)) if active else 0)
    if sys.byteorder == "big":
        samples.byteswap()
    with wave.open(str(source), "wb") as wav:
        wav.setparams((2 if stereo else 1, 2, rate, 0, "NONE", ""))
        wav.writeframes(samples.tobytes())

    plugin = PLUGIN.read_text(encoding="utf-8")
    body, final = plugin.rsplit("\n(st-analyze *track*)", 1)
    assert not final.strip() and ";type analyze" in body
    script = folder / "verify.lsp"
    script.write_text(body + f"""
(setf minms 60 floorlevel -44 channel {int(stereo)})
(setf *track* (s-read "{source.as_posix()}"))
(dolist (region (st-analyze *track*))
  (format t "ST-LABEL ~a ~a ~a~%" (first region) (second region) (third region)))
(setf channel 0)
(if (stringp (st-analyze (s-rest 0.25))) (format t "ST-SILENCE~%"))
""", encoding="utf-8")
    result = subprocess.run([ny], input=f'(load "{script.as_posix()}")\n(exit)\n',
                            text=True, capture_output=True, timeout=30, check=True)
    output = result.stdout + result.stderr
    labels = re.findall(r"ST-LABEL (\S+) (\S+) (\S+)", output)
    assert "ST-SILENCE" in output and len(labels) == 3, output
    expected = [(0.2, 0.5, "A4"), (0.6, 0.9, "A4"), (1, 1.6, "E4")]
    for (start, end, note), (a, b, pitch) in zip(labels, expected):
        assert note == pitch and abs(float(start)-a) < .03 and abs(float(end)-b) < .03, labels
    print(rate, "stereo right" if stereo else "mono", labels)


if __name__ == "__main__":
    with TemporaryDirectory() as tmp:
        for hz in (44100, 48000):
            for two in (False, True):
                check(sys.argv[1] if len(sys.argv) > 1 else "ny", Path(tmp), hz, two)
