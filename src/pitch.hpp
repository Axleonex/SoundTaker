#pragma once

#include "soundtaker/transcription.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>
#if defined(_M_X64) || defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace soundtaker::detail {

using Frame = std::array<float, frame_samples>;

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

}  // namespace soundtaker::detail
