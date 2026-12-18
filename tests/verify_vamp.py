"""Load the native Vamp library and compare its output to the SoundTaker CLI."""

import ctypes as c
from pathlib import Path
import sys
import tempfile
import wave

from verify import HOST_NOTES, make_wave, run_cli


class OutputDescriptor(c.Structure):
    _fields_ = [
        ("identifier", c.c_char_p), ("name", c.c_char_p), ("description", c.c_char_p),
        ("unit", c.c_char_p), ("hasFixedBinCount", c.c_int), ("binCount", c.c_uint),
        ("binNames", c.POINTER(c.c_char_p)), ("hasKnownExtents", c.c_int),
        ("minValue", c.c_float), ("maxValue", c.c_float), ("isQuantized", c.c_int),
        ("quantizeStep", c.c_float), ("sampleType", c.c_int), ("sampleRate", c.c_float),
        ("hasDuration", c.c_int),
    ]


class FeatureV1(c.Structure):
    _fields_ = [
        ("hasTimestamp", c.c_int), ("sec", c.c_int), ("nsec", c.c_int),
        ("valueCount", c.c_uint), ("values", c.POINTER(c.c_float)), ("label", c.c_char_p),
    ]


class FeatureV2(c.Structure):
    _fields_ = [("hasDuration", c.c_int), ("durationSec", c.c_int), ("durationNsec", c.c_int)]


class Feature(c.Union):
    _fields_ = [("v1", FeatureV1), ("v2", FeatureV2)]


class FeatureList(c.Structure):
    _fields_ = [("count", c.c_uint), ("features", c.POINTER(Feature))]


class PluginDescriptor(c.Structure):
    pass


# Fields and calling convention follow vamp/vamp.h (Vamp C API v2).
Handle = c.c_void_p
InputBuffer = c.POINTER(c.POINTER(c.c_float))
Features = c.POINTER(FeatureList)
PluginDescriptor._fields_ = [
    ("apiVersion", c.c_uint),
    ("identifier", c.c_char_p), ("name", c.c_char_p), ("description", c.c_char_p),
    ("maker", c.c_char_p), ("pluginVersion", c.c_int), ("copyright", c.c_char_p),
    ("parameterCount", c.c_uint), ("parameters", c.c_void_p),
    ("programCount", c.c_uint), ("programs", c.c_void_p),
    ("inputDomain", c.c_int),
    ("instantiate", c.CFUNCTYPE(Handle, c.POINTER(PluginDescriptor), c.c_float)),
    ("cleanup", c.CFUNCTYPE(None, Handle)),
    ("initialise", c.CFUNCTYPE(c.c_int, Handle, c.c_uint, c.c_uint, c.c_uint)),
    ("reset", c.CFUNCTYPE(None, Handle)),
    ("getParameter", c.CFUNCTYPE(c.c_float, Handle, c.c_int)),
    ("setParameter", c.CFUNCTYPE(None, Handle, c.c_int, c.c_float)),
    ("getCurrentProgram", c.CFUNCTYPE(c.c_uint, Handle)),
    ("selectProgram", c.CFUNCTYPE(None, Handle, c.c_uint)),
    ("getPreferredStepSize", c.CFUNCTYPE(c.c_uint, Handle)),
    ("getPreferredBlockSize", c.CFUNCTYPE(c.c_uint, Handle)),
    ("getMinChannelCount", c.CFUNCTYPE(c.c_uint, Handle)),
    ("getMaxChannelCount", c.CFUNCTYPE(c.c_uint, Handle)),
    ("getOutputCount", c.CFUNCTYPE(c.c_uint, Handle)),
    ("getOutputDescriptor", c.CFUNCTYPE(c.POINTER(OutputDescriptor), Handle, c.c_uint)),
    ("releaseOutputDescriptor", c.CFUNCTYPE(None, c.POINTER(OutputDescriptor))),
    ("process", c.CFUNCTYPE(Features, Handle, InputBuffer, c.c_int, c.c_int)),
    ("getRemainingFeatures", c.CFUNCTYPE(Features, Handle)),
    ("releaseFeatureSet", c.CFUNCTYPE(None, Features)),
]

NANOSECONDS = 1_000_000_000


def read_pcm(path):
    with wave.open(str(path), "rb") as audio:
        width = audio.getsampwidth()
        assert audio.getnchannels() == 1
        code = audio.readframes(audio.getnframes())
    scale = 1 << (width * 8 - 1)
    return [int.from_bytes(code[i:i + width], "little", signed=True) / scale
            for i in range(0, len(code), width)]


def consume(plugin, result, rate):
    if not result:
        return []
    output = []
    try:
        count = result[0].count
        for i in range(count):
            note = result[0].features[i].v1
            duration = result[0].features[count + i].v2
            assert note.hasTimestamp and duration.hasDuration and note.valueCount == 1
            timestamp_ns = note.sec * NANOSECONDS + note.nsec
            duration_ns = duration.durationSec * NANOSECONDS + duration.durationNsec
            output.append((round(timestamp_ns * rate / NANOSECONDS),
                           round(duration_ns * rate / NANOSECONDS),
                           note.values[0]))
    finally:
        plugin.releaseFeatureSet(result)
    return output


def process_audio(plugin, handle, samples, rate, step, block, origin=0):
    # Include an overlap and zero-pad the last partial block as a real Vamp host does.
    for start in range(0, len(samples), step):
        pcm = (c.c_float * block)(*samples[start:start + block])
        buffers = (c.POINTER(c.c_float) * 1)(pcm)
        seconds, nanos = divmod(round((start + origin) * NANOSECONDS / rate), NANOSECONDS)
        assert not consume(plugin, plugin.process(handle, buffers, seconds, nanos), rate)
    return consume(plugin, plugin.getRemainingFeatures(handle), rate)


def verify_playback(descriptor, executable, temp, rate, width, mode, origin, step, block):
    source = temp / f"vamp-{rate}.wav"
    # End inside the final block without any artificial trailing silence.
    make_wave(source, HOST_NOTES, rate=rate, width=width, seconds=HOST_NOTES[-1].end)
    cli = run_cli(executable, source, temp / f"cli-{rate}", "--detector", mode)
    assert [item["midi"] for item in cli["notes"]] == [note.midi for note in HOST_NOTES]
    expected = [(n["start_sample"] + origin, n["end_sample"] - n["start_sample"], n["midi"])
                for n in cli["notes"]]
    samples = read_pcm(source)
    assert len(samples) % block != 0

    plugin = descriptor.contents
    handle = plugin.instantiate(descriptor, rate)
    assert handle
    try:
        assert plugin.getOutputCount(handle) == 1
        assert plugin.getMinChannelCount(handle) == plugin.getMaxChannelCount(handle) == 1
        output = plugin.getOutputDescriptor(handle, 0)
        assert output
        try:
            assert output.contents.identifier == b"notes"
            assert output.contents.unit == b"MIDI pitch"
            assert output.contents.sampleType == 2 and output.contents.hasDuration
            assert output.contents.binCount == 1
        finally:
            plugin.releaseOutputDescriptor(output)

        assert plugin.getParameter(handle, 0) == 0
        plugin.setParameter(handle, 0, float(mode == "yin"))
        assert plugin.getParameter(handle, 0) == float(mode == "yin")
        assert plugin.initialise(handle, 1, step, block)
        actual = process_audio(plugin, handle, samples, rate, step, block, origin)
        assert actual == expected, (rate, mode, actual, expected)
        assert not consume(plugin, plugin.getRemainingFeatures(handle), rate)

        # Reset must discard samples and timestamps but retain the detector.
        plugin.reset(handle)
        silence = [0.0] * step
        assert not process_audio(plugin, handle, silence, rate, step, block)
        assert plugin.getParameter(handle, 0) == float(mode == "yin")

        plugin.reset(handle)
        actual = process_audio(plugin, handle, samples, rate, step, block)
        assert actual == [(start - origin, duration, midi) for start, duration, midi in expected]
    finally:
        plugin.cleanup(handle)


def main():
    library_path, cli_path = (Path(s).resolve() for s in sys.argv[1:])
    library = c.CDLL(str(library_path))
    get_descriptor = library.vampGetPluginDescriptor
    get_descriptor.argtypes = [c.c_uint, c.c_uint]
    get_descriptor.restype = c.POINTER(PluginDescriptor)
    assert not get_descriptor(1, 0)
    assert not get_descriptor(2, 1)
    descriptor = get_descriptor(2, 0)
    assert descriptor and descriptor.contents.apiVersion == 2
    assert descriptor.contents.identifier == b"soundtaker-notes"
    assert descriptor.contents.inputDomain == 0

    plugin = descriptor.contents
    assert plugin.parameterCount == 1
    handle = plugin.instantiate(descriptor, 32000)
    assert handle
    try:
        assert not plugin.initialise(handle, 1, 512, 512)
    finally:
        plugin.cleanup(handle)

    with tempfile.TemporaryDirectory(prefix="soundtaker-vamp-") as directory:
        temp = Path(directory)
        verify_playback(descriptor, cli_path, temp, 48000, 2, "mpm", 4321, 512, 1024)
        verify_playback(descriptor, cli_path, temp, 44100, 3, "yin", -789, 1024, 1024)
    print("Vamp API v2 descriptor, reset and sample-accurate note parity passed")


if __name__ == "__main__":
    main()
