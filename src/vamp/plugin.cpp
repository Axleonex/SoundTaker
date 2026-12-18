#include "soundtaker/transcription.hpp"

#include <vamp-sdk/Plugin.h>
#include <vamp-sdk/PluginAdapter.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

namespace {

class SoundTakerNotes final : public Vamp::Plugin {
public:
    explicit SoundTakerNotes(float sample_rate) : Plugin(sample_rate) {
        settings_.detector = soundtaker::Detector::mpm;
    }

    std::string getIdentifier() const override { return "soundtaker-notes"; }
    std::string getName() const override { return "SoundTaker Notes"; }
    std::string getDescription() const override {
        return "Offline transcription of a single guitar line to timed MIDI pitches.";
    }
    std::string getMaker() const override { return "SoundTaker"; }
    int getPluginVersion() const override { return 1; }
    std::string getCopyright() const override { return "Copyright SoundTaker contributors"; }
    InputDomain getInputDomain() const override { return TimeDomain; }
    std::size_t getPreferredBlockSize() const override { return 1024; }
    std::size_t getPreferredStepSize() const override { return 1024; }
    std::size_t getMinChannelCount() const override { return 1; }
    std::size_t getMaxChannelCount() const override { return 1; }

    ParameterList getParameterDescriptors() const override {
        ParameterDescriptor detector;
        detector.identifier = "detector";
        detector.name = "Pitch detector";
        detector.description = "Pitch tracking algorithm";
        detector.minValue = 0.0F;
        detector.maxValue = 1.0F;
        detector.defaultValue = 0.0F;
        detector.isQuantized = true;
        detector.quantizeStep = 1.0F;
        detector.valueNames = {"McLeod", "YIN"};
        return {detector};
    }

    float getParameter(std::string identifier) const override {
        return identifier == "detector" && settings_.detector == soundtaker::Detector::yin
            ? 1.0F : 0.0F;
    }

    void setParameter(std::string identifier, float value) override {
        if (identifier == "detector" && block_size_ == 0 && std::isfinite(value)) {
            settings_.detector = value >= 0.5F ? soundtaker::Detector::yin
                                                : soundtaker::Detector::mpm;
        }
    }

    OutputList getOutputDescriptors() const override {
        OutputDescriptor notes;
        notes.identifier = "notes";
        notes.name = "Notes";
        notes.description = "Start, duration and pitch of detected notes";
        notes.unit = "MIDI pitch";
        notes.hasFixedBinCount = true;
        notes.binCount = 1;
        notes.isQuantized = true;
        notes.quantizeStep = 1.0F;
        notes.sampleType = OutputDescriptor::VariableSampleRate;
        notes.sampleRate = m_inputSampleRate;
        notes.hasDuration = true;
        return {notes};
    }

    bool initialise(std::size_t channels, std::size_t step, std::size_t block) override {
        if (channels != 1 || step == 0 || block == 0 ||
            (m_inputSampleRate != 44100.0F && m_inputSampleRate != 48000.0F) ||
            block > maximum_frames() || step > maximum_frames()) {
            return false;
        }
        block_size_ = block;
        reset();
        return true;
    }

    void reset() override {
        audio_.clear();
        origin_.reset();
        latest_block_start_ = 0;
        failed_ = false;
        finished_ = false;
    }

    FeatureSet process(const float* const* buffer, Vamp::RealTime time) override {
        if (block_size_ == 0 || failed_ || finished_ || !buffer || !buffer[0]) {
            return {};
        }

        const std::int64_t frame = static_cast<std::int64_t>(time.sec) * rate() +
            std::llround(double(time.nsec) * rate() / nanos_per_second);
        if (!origin_) {
            origin_ = frame;
        }
        const auto relative = frame - *origin_;
        if (relative < 0 || static_cast<std::uint64_t>(relative) > maximum_frames() - block_size_) {
            failed_ = true;
            audio_.clear();
            return {};
        }
        const auto start = static_cast<std::size_t>(relative);
        const auto end = start + block_size_;
        latest_block_start_ = std::max(latest_block_start_, start);
        if (end <= audio_.size()) {
            return {};
        }
        try {
            // Keep the first copy of overlapped samples. Timestamps determine
            // where each block starts, including any gap in a host callback.
            const auto write_begin = std::max(audio_.size(), start);
            audio_.resize(end, 0.0F);
            std::transform(buffer[0] + (write_begin - start), buffer[0] + block_size_,
                           audio_.begin() + write_begin,
                           [](float value) { return std::isfinite(value) ? value : 0.0F; });
        } catch (...) {
            failed_ = true;
            audio_.clear();
        }
        return {};
    }

    FeatureSet getRemainingFeatures() override {
        if (finished_ || failed_ || !origin_ || audio_.empty()) {
            return {};
        }
        finished_ = true;
        std::vector<float> samples;
        samples.swap(audio_);
        try {
            // Vamp pads a short final block with zeros and reports no frame
            // count for it. Preserve silence before that block's timestamp.
            while (samples.size() > latest_block_start_ && samples.back() == 0.0F) {
                samples.pop_back();
            }
            if (samples.empty()) {
                return {};
            }
            const auto notes = soundtaker::transcribe(std::span<const float>{samples}, rate(), settings_);
            FeatureSet result;
            auto& output = result[0];
            output.reserve(notes.size());
            for (const auto& note : notes) {
                const auto start = *origin_ + static_cast<std::int64_t>(note.start_sample);
                const auto length = static_cast<std::int64_t>(note.end_sample - note.start_sample);
                Feature feature;
                feature.hasTimestamp = true;
                feature.timestamp = frame_time(start);
                feature.hasDuration = true;
                feature.duration = frame_time(length);
                feature.values.push_back(static_cast<float>(note.midi));
                output.push_back(std::move(feature));
            }
            return result;
        } catch (...) {
            // The Vamp callbacks cannot signal C++ exceptions to the host.
            return {};
        }
    }

private:
    static constexpr double nanos_per_second = 1'000'000'000.0;

    unsigned rate() const { return static_cast<unsigned>(m_inputSampleRate); }

    std::size_t maximum_frames() const {
        // Cap the offline input buffer at 30 minutes of mono PCM.
        return static_cast<std::size_t>(rate()) * 30 * 60;
    }

    Vamp::RealTime frame_time(std::int64_t frame) const {
        const auto seconds = frame / rate();
        if (seconds < std::numeric_limits<int>::min() ||
            seconds > std::numeric_limits<int>::max()) {
            throw std::out_of_range("SoundTaker timestamp is outside the Vamp time range");
        }
        return {static_cast<int>(seconds),
                static_cast<int>(std::llround(double(frame % rate()) * nanos_per_second / rate()))};
    }

    soundtaker::Settings settings_;
    std::vector<float> audio_;
    std::optional<std::int64_t> origin_;
    std::size_t block_size_{};
    std::size_t latest_block_start_{};
    bool failed_{};
    bool finished_{};
};

Vamp::PluginAdapter<SoundTakerNotes> adapter;

}  // namespace

#if !defined(_WIN32) && defined(__GNUC__)
#define SOUNDTAKER_VAMP_EXPORT __attribute__((visibility("default")))
#else
#define SOUNDTAKER_VAMP_EXPORT
#endif

extern "C" SOUNDTAKER_VAMP_EXPORT const VampPluginDescriptor*
vampGetPluginDescriptor(unsigned int host_version, unsigned int index) {
    if (host_version < 2 || index != 0) {
        return nullptr;
    }
    try {
        return adapter.getDescriptor();
    } catch (...) {
        return nullptr;
    }
}
