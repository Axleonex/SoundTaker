#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string_view>
#include <vector>

namespace soundtaker {

inline constexpr unsigned analysis_rate = 48000;
inline constexpr unsigned frame_samples = 2048;
inline constexpr unsigned hop_samples = 240;

enum class Channel { automatic, left, right };
enum class Detector { yin, mpm };
enum class Review { none, unstable_pitch };
enum class Origin { detector, edited };

struct AudioInfo {
    unsigned sample_rate{};
    unsigned channels{};
    std::uint64_t samples{};
    std::string_view selection;
};

struct Settings {
    Detector detector = Detector::yin;
    double tuning = 440.0;
    double min_hz = 75.0;
    double max_hz = 1400.0;
    double min_note_ms = 60.0;
    double sensitivity = 0.5;
};

struct Note {
    std::uint64_t start_sample{};
    std::uint64_t end_sample{};
    int midi{};
    double deviation_cents{};
    Review review = Review::none;
    Origin origin = Origin::detector;
};

class WavReader {
public:
    explicit WavReader(const std::filesystem::path& path, Channel channel = Channel::automatic);
    [[nodiscard]] const AudioInfo& info() const { return info_; }
    std::size_t read(std::span<float> destination);

private:
    void rewind_data();
    void choose_channel(Channel channel);
    void read_bytes(std::size_t frames);
    [[nodiscard]] float decode(const unsigned char* sample) const;

    std::ifstream file_;
    AudioInfo info_;
    std::uint64_t data_start_{};
    std::uint64_t remaining_{};
    unsigned bytes_per_sample_{};
    unsigned bytes_per_frame_{};
    std::array<unsigned char, 4096 * 2 * 3> buffer_{};
};

[[nodiscard]] std::vector<Note> transcribe(WavReader& audio, const Settings& settings);
[[nodiscard]] std::vector<Note> transcribe(std::span<const float> mono, unsigned sample_rate,
                                           const Settings& settings);
[[nodiscard]] std::string_view detector_name(Detector detector);

}  // namespace soundtaker
