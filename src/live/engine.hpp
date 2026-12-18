#pragma once

#include "../pitch.hpp"

namespace soundtaker::live {

// Causal, per-instance note tracker. The audio thread owns all of this state.
// Never backdate events into a block that the host has already consumed.
class Engine {
    static constexpr unsigned step = 2 * hop_samples;
    static constexpr Settings settings{Detector::mpm};
    detail::PitchTracker tracker_{settings};
    detail::Frame frame_{};
    unsigned fill_{}, stable_{}, age_{}, attack_ttl_{};
    double rate_{analysis_rate}, phase_{}, power_{}, envelope_{}, left_{}, right_{};
    int candidate_{-1}, active_{-1}, releasing_{-1};
    bool use_right_{};
    float previous_{};

    template<class Emit>
    void analyze(unsigned offset, Emit& emit) noexcept {
        const double rms2 = power_ / step;
        power_ = 0;
        // An attack can temporarily obscure the pitch. Remember the level jump
        // for one pitch window while the new period becomes measurable.
        if (attack_ttl_) --attack_ttl_;
        if (active_ >= 0 && age_ >= 6 && rms2 > 4e-6 && rms2 > 4 * envelope_)
            attack_ttl_ = 1 + frame_samples / step;
        envelope_ += 0.4 * (rms2 - envelope_);
        const auto pitch = rms2 > 2.24e-6 ? tracker_.detect(frame_) : std::nullopt;
        const int key = pitch ? pitch->midi : -1;
        if (key != candidate_) {
            candidate_ = key;
            stable_ = 0;
        }
        if (stable_ < 3) ++stable_;
        if (age_ < 6) ++age_;
        if (stable_ < (key < 0 ? 3U : 2U)) return;
        if (key == active_ && !attack_ttl_) return;
        attack_ttl_ = 0;
        if (active_ >= 0) {
            releasing_ = active_;
            active_ = -1;
        }
        if (!flush(offset, emit)) return;
        if (key >= 0 && emit(offset, key, true)) {
            active_ = key;
            age_ = 0;
        }
    }

    // A full event buffer must never leave a note permanently held.
    template<class Emit>
    bool flush(unsigned offset, Emit& emit) noexcept {
        if (releasing_ < 0) return true;
        if (!emit(offset, releasing_, false)) return false;
        releasing_ = -1;
        return true;
    }

public:
    bool configure(double rate) noexcept {
        // Hosts may probe extreme or fractional rates during plugin validation.
        if (!(rate >= 1000 && rate <= 768000)) return false;
        rate_ = rate;
        reset();
        return true;
    }

    void reset() noexcept {
        if (active_ >= 0) releasing_ = active_;
        active_ = candidate_ = -1;
        stable_ = age_ = attack_ttl_ = 0;
        fill_ = frame_samples % step;
        phase_ = power_ = envelope_ = left_ = right_ = 0;
        previous_ = 0;
        use_right_ = false;
        frame_.fill(0);
    }

    template<class Emit>
    void process(const float* left, const float* right, float* out_l, float* out_r,
                 unsigned frames, Emit emit) noexcept {
        if (frames) flush(0, emit);
        for (unsigned i = 0; i < frames; ++i) {
            const float l = left ? left[i] : 0;
            const float r = right ? right[i] : 0;
            if (out_l) out_l[i] = l;
            if (out_r) out_r[i] = r;
            // Prefer one channel with hysteresis to avoid cancelling inverted stereo.
            const auto clean = [](float x) { return std::isfinite(x) ? std::clamp(x, -4.f, 4.f) : 0.f; };
            const float a = clean(l), b = clean(r);
            left_ = 0.998 * left_ + a*a;
            right_ = 0.998 * right_ + b*b;
            if (right_ > 4*left_) use_right_ = true;
            if (left_ > 4*right_) use_right_ = false;
            const float sample = use_right_ ? b : a;
            // Preserve fractional resampler position across arbitrary host blocks.
            while (phase_ < analysis_rate) {
                const float x = previous_ + (sample - previous_) * float(phase_ / analysis_rate);
                frame_[fill_++] = x;
                power_ += x*x;
                if (fill_ == frame_samples) {
                    analyze(i, emit);
                    std::shift_left(frame_.begin(), frame_.end(), step);
                    fill_ -= step;
                }
                phase_ += rate_;
            }
            phase_ -= analysis_rate;
            previous_ = sample;
        }
    }
};

}  // namespace soundtaker::live
