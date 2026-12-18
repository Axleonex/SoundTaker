#include "soundtaker/transcription.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>
#include <stdexcept>

#if defined(_M_X64) || defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace soundtaker {
namespace {

using Sample = std::uint64_t;
using Frame = std::array<float, frame_samples>;
constexpr unsigned center_index = frame_samples / 2;
constexpr unsigned gap_hops = 5;
constexpr unsigned pitch_change_hops = 3;
constexpr unsigned attack_confirm_hops = 4;
constexpr unsigned attack_spacing_hops = 8;

template<typename Source>
class Resampler {
public:
    Resampler(Source& source, unsigned rate) : source_(source), rate_(rate) {
        current_ = read_source();
        next_ = read_source();
    }

    float next() {
        const float fraction = float(phase_) / float(analysis_rate);
        const float converted = current_ + (next_ - current_) * fraction;
        phase_ += rate_;
        if (phase_ >= analysis_rate) {
            phase_ -= analysis_rate;
            current_ = next_;
            next_ = read_source();
        }
        return converted;
    }

private:
    float read_source() {
        if (offset_ == count_) {
            count_ = source_.read(block_);
            offset_ = 0;
        }
        return count_ == 0 ? 0.0F : block_[offset_++];
    }

    Source& source_;
    const unsigned rate_;
    unsigned phase_{};
    std::array<float, 4096> block_{};
    std::size_t offset_{};
    std::size_t count_{};
    float current_{};
    float next_{};
};

class SpanReader {
public:
    explicit SpanReader(std::span<const float> mono) : remaining_(mono) {}

    std::size_t read(std::span<float> destination) {
        const auto count = std::min(destination.size(), remaining_.size());
        std::copy_n(remaining_.begin(), count, destination.begin());
        remaining_ = remaining_.subspan(count);
        return count;
    }

private:
    std::span<const float> remaining_;
};

struct Pitch {
    int midi{};
    double cents{};
    bool uncertain{};
};

class PitchTracker {
public:
    explicit PitchTracker(const Settings& settings)
        : settings_(settings),
          min_lag_(std::max(2U, unsigned(std::floor(analysis_rate / settings.max_hz)))),
          max_lag_(unsigned(std::ceil(analysis_rate / settings.min_hz))) {}

    std::optional<Pitch> detect(const Frame& input) {
        const float mean = std::accumulate(input.begin(), input.end(), 0.0F) / frame_samples;
        energy_[0] = 0.0F;
        for (unsigned index = 0; index < frame_samples; ++index) {
            centered_[index] = input[index] - mean;
            energy_[index + 1] = energy_[index] + centered_[index] * centered_[index];
        }
        const auto lag = settings_.detector == Detector::yin ? yin() : mpm();
        if (lag == 0) {
            return std::nullopt;
        }

        const double left = scores_[lag - 1];
        const double middle = scores_[lag];
        const double right = scores_[lag + 1];
        const double curvature = left - 2.0 * middle + right;
        const double adjustment = std::abs(curvature) > 1e-6
            ? std::clamp(0.5 * (left - right) / curvature, -0.5, 0.5) : 0.0;
        const double hz = analysis_rate / (lag + adjustment);
        if (hz < settings_.min_hz || hz > settings_.max_hz) {
            return std::nullopt;
        }
        const double midi_value = 69.0 + 12.0 * std::log2(hz / settings_.tuning);
        const int midi = int(std::lround(midi_value));
        if (midi < 0 || midi > 127) {
            return std::nullopt;
        }
        const double cents = 100.0 * (midi_value - midi);
        const bool weak = settings_.detector == Detector::yin ? middle > 0.10 : middle < 0.83;
        return Pitch{midi, cents, weak || std::abs(cents) > 35.0};
    }

private:
    float correlate(unsigned lag, unsigned span) const {
#if defined(_M_X64) || defined(__SSE__)
        // Keep the same four accumulation lanes and reduction order as the scalar path.
        __m128 sums = _mm_setzero_ps();
        const float* first = centered_.data();
        const float* second = first + lag;
        unsigned index = 0;
        for (; index + 3 < span; index += 4) {
            const auto products = _mm_mul_ps(_mm_loadu_ps(first + index),
                                             _mm_loadu_ps(second + index));
            sums = _mm_add_ps(sums, products);
        }
        std::array<float, 4> lanes;
        _mm_storeu_ps(lanes.data(), sums);
        float& sum0 = lanes[0];
        const float sum1 = lanes[1], sum2 = lanes[2], sum3 = lanes[3];
#else
        float sum0 = 0, sum1 = 0, sum2 = 0, sum3 = 0;
        unsigned index = 0;
        for (; index + 3 < span; index += 4) {
            sum0 += centered_[index] * centered_[index + lag];
            sum1 += centered_[index + 1] * centered_[index + lag + 1];
            sum2 += centered_[index + 2] * centered_[index + lag + 2];
            sum3 += centered_[index + 3] * centered_[index + lag + 3];
        }
#endif
        for (; index < span; ++index) {
            sum0 += centered_[index] * centered_[index + lag];
        }
        return (sum0 + sum1) + (sum2 + sum3);
    }

    unsigned yin() {
        // Use a fixed comparison span and the cumulative mean normalized difference.
        const unsigned span = frame_samples - max_lag_ - 1;
        float cumulative = 0;
        scores_[0] = 1;
        for (unsigned lag = 1; lag <= max_lag_ + 1; ++lag) {
            const float power = energy_[span] + energy_[lag + span] - energy_[lag];
            const float difference = std::max(0.0F, power - 2.0F * correlate(lag, span));
            cumulative += difference;
            scores_[lag] = cumulative > 1e-9F ? difference * float(lag) / cumulative : 1.0F;
        }
        const double threshold = 0.10 + 0.10 * settings_.sensitivity;
        for (unsigned lag = min_lag_; lag <= max_lag_; ++lag) {
            if (scores_[lag] < threshold && scores_[lag] <= scores_[lag - 1] &&
                scores_[lag] <= scores_[lag + 1]) {
                return lag;
            }
        }
        return 0;
    }

    unsigned mpm() {
        // Find positive peaks of the normalized square difference after the zero-lag lobe.
        scores_[0] = 1;
        for (unsigned lag = 1; lag <= max_lag_ + 1; ++lag) {
            const unsigned span = frame_samples - lag;
            const float power = energy_[span] + energy_[frame_samples] - energy_[lag];
            scores_[lag] = power > 1e-9F ? 2.0F * correlate(lag, span) / power : 0.0F;
        }
        unsigned zero = 1;
        while (zero <= max_lag_ && scores_[zero] > 0) {
            ++zero;
        }
        zero = std::max(zero, min_lag_);
        float highest = 0;
        for (unsigned lag = zero; lag <= max_lag_; ++lag) {
            if (scores_[lag] >= scores_[lag - 1] && scores_[lag] >= scores_[lag + 1]) {
                highest = std::max(highest, scores_[lag]);
            }
        }
        const double minimum = std::max(0.85 * highest, 0.82 - 0.14 * settings_.sensitivity);
        for (unsigned lag = zero; lag <= max_lag_; ++lag) {
            if (scores_[lag] >= minimum && scores_[lag] >= scores_[lag - 1] &&
                scores_[lag] >= scores_[lag + 1]) {
                return lag;
            }
        }
        return 0;
    }

    const Settings& settings_;
    const unsigned min_lag_;
    const unsigned max_lag_;
    Frame centered_{};
    std::array<float, frame_samples + 1> energy_{};
    std::array<float, frame_samples> scores_{};
};

struct Segment {
    int midi{};
    Sample first{};
    unsigned frames{};
    unsigned uncertain{};
    double cents_sum{};

    void add(Pitch pitch) {
        ++frames;
        uncertain += unsigned(pitch.uncertain);
        cents_sum += pitch.cents;
    }
};

class NoteSegmenter {
public:
    NoteSegmenter(AudioInfo input, const Settings& settings)
        : input_(input), minimum_(std::llround(settings.min_note_ms * analysis_rate / 1000.0)),
          attack_ratio_(4.5 - 2.0 * settings.sensitivity) {}

    void accept(Sample center, double power, bool audible, std::optional<Pitch> pitch) {
        if (audible) {
            last_audible_end_ = center + hop_samples;
        }
        if (pitch && power > previous_power_ * attack_ratio_ && power > 4e-6 &&
            (!attack_ || center - *attack_ >= attack_spacing_hops * hop_samples)) {
            attack_ = center;
        }
        previous_power_ = 0.6 * previous_power_ + 0.4 * power;

        if (!pitch) {
            pending_.reset();
            if (!gap_) {
                gap_ = center;
            }
            if (center - *gap_ >= gap_hops * hop_samples && active_) {
                close(*gap_);
            }
            return;
        }
        gap_.reset();
        if (!active_) {
            const auto onset = std::max(next_min_start_, recent_attack(center).value_or(center));
            active_ = Segment{pitch->midi, onset};
            active_->add(*pitch);
            return;
        }
        if (pitch->midi != active_->midi) {
            if (!pending_ || pending_->midi != pitch->midi) {
                pending_ = Segment{pitch->midi, center};
            }
            pending_->add(*pitch);
            if (pending_->frames >= pitch_change_hops) {
                const auto change = recent_attack(center);
                if (change && *change > active_->first &&
                    *change + attack_confirm_hops * hop_samples >= pending_->first) {
                    pending_->first = *change;
                }
                close(pending_->first);
                active_ = pending_;
                pending_.reset();
            }
            return;
        }
        // Delay the same-pitch split briefly so a coincident pitch change can settle first.
        if (!pending_ && attack_ && *attack_ > active_->first &&
            *attack_ - active_->first >= minimum_ &&
            center - *attack_ >= attack_confirm_hops * hop_samples &&
            center - *attack_ <= attack_spacing_hops * hop_samples) {
            close(*attack_);
            active_ = Segment{pitch->midi, *attack_};
        }
        pending_.reset();
        active_->add(*pitch);
    }

    std::vector<Note> finish(Sample end) {
        // The padded final pitch frame can lose periodicity before the audio actually ends.
        close(last_audible_end_ + hop_samples >= end ? end : gap_.value_or(end));
        return std::move(notes_);
    }

private:
    std::optional<Sample> recent_attack(Sample now) const {
        return attack_ && now - *attack_ <= attack_spacing_hops * hop_samples
            ? attack_ : std::nullopt;
    }

    Sample source_sample(Sample analyzed) const {
        return std::min(input_.samples,
                        (analyzed * input_.sample_rate + analysis_rate / 2) / analysis_rate);
    }

    void close(Sample end) {
        if (active_) {
            next_min_start_ = end;
        }
        if (active_ && end > active_->first && end - active_->first >= minimum_) {
            const auto start_sample = source_sample(active_->first);
            const auto end_sample = source_sample(end);
            if (end_sample > start_sample) {
                notes_.push_back({start_sample, end_sample, active_->midi,
                    active_->cents_sum / double(active_->frames),
                    active_->uncertain * 4 >= active_->frames
                        ? Review::unstable_pitch : Review::none});
            }
        }
        active_.reset();
    }

    const AudioInfo input_;
    const Sample minimum_;
    const double attack_ratio_;
    double previous_power_{};
    Sample next_min_start_{};
    Sample last_audible_end_{};
    std::optional<Sample> attack_;
    std::optional<Sample> gap_;
    std::optional<Segment> active_;
    std::optional<Segment> pending_;
    std::vector<Note> notes_;
};

void validate(const Settings& settings) {
    if (!(settings.min_hz >= 50 && settings.max_hz <= 3000 &&
          settings.min_hz < settings.max_hz && settings.tuning >= 400 && settings.tuning <= 480 &&
          settings.sensitivity >= 0 && settings.sensitivity <= 1 &&
          settings.min_note_ms >= 20 && settings.min_note_ms <= 1000)) {
        throw std::runtime_error("Analysis settings are outside the supported ranges; see --help");
    }
}

template<typename Source>
std::vector<Note> analyze(Source& audio, const AudioInfo& info, const Settings& settings) {
    validate(settings);
    const auto end =
        (info.samples * analysis_rate + info.sample_rate - 1) / info.sample_rate;
    Resampler source(audio, info.sample_rate);
    PitchTracker tracker(settings);
    NoteSegmenter notes(info, settings);
    Frame frame{};
    std::generate(frame.begin() + center_index, frame.end(), [&] { return source.next(); });
    const double gate = std::pow(10.0, (-49.0 - 15.0 * settings.sensitivity) / 10.0);
    for (Sample center = 0; center < end; center += hop_samples) {
        // A short RMS envelope keeps timing independent of the longer pitch frame.
        const float* hop = frame.data() + center_index;
        const double power = std::inner_product(hop, hop + hop_samples, hop, 0.0) / hop_samples;
        const bool audible = power >= gate;
        notes.accept(center, power, audible, audible ? tracker.detect(frame) : std::nullopt);
        std::shift_left(frame.begin(), frame.end(), hop_samples);
        std::generate(frame.end() - hop_samples, frame.end(), [&] { return source.next(); });
    }
    return notes.finish(end);
}

}  // namespace

std::vector<Note> transcribe(WavReader& audio, const Settings& settings) {
    return analyze(audio, audio.info(), settings);
}

std::vector<Note> transcribe(std::span<const float> mono, unsigned sample_rate,
                             const Settings& settings) {
    if (sample_rate != 44100 && sample_rate != 48000) {
        throw std::invalid_argument("Expected a 44.1 or 48 kHz audio stream");
    }
    SpanReader source(mono);
    return analyze(source, AudioInfo{sample_rate, 1, mono.size(), "mono"}, settings);
}

std::string_view detector_name(Detector detector) {
    return detector == Detector::yin ? "yin" : "mpm";
}

}  // namespace soundtaker
