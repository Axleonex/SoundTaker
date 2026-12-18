// Browser-side bridge to the same mono transcription path used by Vamp.
// Each analysis runs in a dedicated worker that owns its WebAssembly memory.
#include "soundtaker/transcription.hpp"
#include <bit>

namespace {
std::vector<float> samples;
std::vector<double> output;
}

extern "C" {
[[clang::export_name("prepare")]] float* prepare(unsigned count) {
    if (!count || count > 48000 * 1200) return nullptr;
    samples.resize(count);
    return samples.data();
}

[[clang::export_name("fingerprint")]] std::uint64_t fingerprint() {
    std::uint64_t value = 14695981039346656037ULL;
    for (float sample : samples)
        value = (value ^ std::bit_cast<std::uint32_t>(sample)) * 1099511628211ULL;
    return value;
}

[[clang::export_name("analyze")]] unsigned analyze(unsigned rate) {
    if (samples.empty() || (rate != 48000 && rate != 44100)) return 0;
    soundtaker::Settings settings;
    settings.detector = soundtaker::Detector::mpm;
    const auto notes = soundtaker::transcribe(samples, rate, settings);
    output.clear();
    output.reserve(notes.size() * 5);
    for (const auto& n : notes) {
        output.insert(output.end(), {double(n.start_sample), double(n.end_sample),
            double(n.midi), n.deviation_cents, double(n.review == soundtaker::Review::unstable_pitch)});
    }
    return notes.size();
}

[[clang::export_name("results")]] const double* results() { return output.data(); }
}
