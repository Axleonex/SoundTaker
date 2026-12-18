#include "soundtaker/transcription.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace soundtaker {
namespace {

unsigned word(const unsigned char* bytes) {
    return unsigned(bytes[0]) | (unsigned(bytes[1]) << 8);
}

std::uint64_t dword(const unsigned char* bytes) {
    return word(bytes) | (std::uint64_t(word(bytes + 2)) << 16);
}

void read_exact(std::istream& file, std::span<unsigned char> bytes) {
    if (!file.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()))) {
        throw std::runtime_error("Truncated WAV file");
    }
}

bool chunk_is(const unsigned char* bytes, const char* name) {
    return std::memcmp(bytes, name, 4) == 0;
}

}  // namespace

WavReader::WavReader(const std::filesystem::path& path, Channel channel)
    : file_(path, std::ios::binary) {
    if (!file_) {
        throw std::runtime_error("Could not open input WAV");
    }
    file_.seekg(0, std::ios::end);
    const auto file_size = static_cast<std::streamoff>(file_.tellg());
    file_.seekg(0);
    std::array<unsigned char, 12> header{};
    read_exact(file_, header);
    if (!chunk_is(header.data(), "RIFF") || !chunk_is(header.data() + 8, "WAVE")) {
        throw std::runtime_error("Expected a little-endian RIFF/WAVE file");
    }
    const std::uint64_t riff_end = 8 + dword(header.data() + 4);
    if (file_size < 12 || riff_end < 12 || riff_end > std::uint64_t(file_size)) {
        throw std::runtime_error("Invalid WAV container length");
    }

    bool format_found = false;
    std::uint64_t data_size = 0;
    for (std::uint64_t position = 12; position + 8 <= riff_end;) {
        file_.seekg(std::streamoff(position));
        std::array<unsigned char, 8> chunk{};
        read_exact(file_, chunk);
        const auto size = dword(chunk.data() + 4);
        const auto payload = position + 8;
        const auto next = payload + size + size % 2;
        // Some writers omit the pad byte after the last odd-sized PCM chunk.
        // The entire declared payload must still fit inside the RIFF container.
        if (payload + size > riff_end) {
            throw std::runtime_error("WAV chunk extends beyond the container");
        }
        if (chunk_is(chunk.data(), "fmt ") && !format_found) {
            if (size < 16) {
                throw std::runtime_error("Invalid WAV format chunk");
            }
            std::array<unsigned char, 40> format{};
            read_exact(file_, std::span(format).first(std::size_t(std::min<std::uint64_t>(size, 40))));
            const unsigned tag = word(format.data());
            const unsigned bits = word(format.data() + 14);
            constexpr std::array<unsigned char, 16> pcm_guid{
                1, 0, 0, 0, 0, 0, 16, 0, 128, 0, 0, 170, 0, 56, 155, 113
            };
            const bool extensible_pcm = tag == 0xfffe && size >= 40 &&
                word(format.data() + 16) >= 22 && 18U + word(format.data() + 16) <= size &&
                word(format.data() + 18) > 0 && word(format.data() + 18) <= bits &&
                std::equal(pcm_guid.begin(), pcm_guid.end(), format.begin() + 24);
            if ((tag != 1 && !extensible_pcm) || (bits != 16 && bits != 24)) {
                throw std::runtime_error("Expected 16-bit or 24-bit integer PCM WAV");
            }
            info_.channels = word(format.data() + 2);
            info_.sample_rate = unsigned(dword(format.data() + 4));
            bytes_per_sample_ = bits / 8;
            bytes_per_frame_ = word(format.data() + 12);
            if ((info_.channels != 1 && info_.channels != 2) ||
                (info_.sample_rate != 44100 && info_.sample_rate != 48000) ||
                bytes_per_frame_ != bytes_per_sample_ * info_.channels) {
                throw std::runtime_error("Expected mono or stereo PCM at 44.1 or 48 kHz");
            }
            format_found = true;
        }
        if (chunk_is(chunk.data(), "data") && data_start_ == 0) {
            data_start_ = payload;
            data_size = size;
        }
        if (format_found && data_start_ != 0) {
            break;
        }
        position = next;
    }
    if (!format_found || data_start_ == 0 || data_size == 0 || data_size % bytes_per_frame_ != 0) {
        throw std::runtime_error("WAV has no complete PCM data chunk");
    }
    info_.samples = data_size / bytes_per_frame_;
    choose_channel(channel);
    rewind_data();
}

void WavReader::rewind_data() {
    file_.seekg(std::streamoff(data_start_));
    remaining_ = info_.samples;
}

void WavReader::read_bytes(std::size_t frames) {
    read_exact(file_, std::span(buffer_).first(frames * bytes_per_frame_));
    remaining_ -= frames;
}

float WavReader::decode(const unsigned char* sample) const {
    int value = int(word(sample));
    if (bytes_per_sample_ == 2) {
        return float(value < 32768 ? value : value - 65536) / 32768.0F;
    }
    value |= (int(sample[2]) << 16);
    return float(value < 8388608 ? value : value - 16777216) / 8388608.0F;
}

void WavReader::choose_channel(Channel channel) {
    if (info_.channels == 1) {
        if (channel == Channel::right) {
            throw std::runtime_error("The input WAV has no right channel");
        }
        info_.selection = "mono";
        return;
    }
    if (channel != Channel::automatic) {
        info_.selection = channel == Channel::left ? "left" : "right";
        return;
    }

    // Examine the entire file in bounded chunks, so a silent intro cannot hide cancellation.
    rewind_data();
    double left_power = 0;
    double right_power = 0;
    double mix_power = 0;
    while (remaining_ != 0) {
        const auto count = std::size_t(std::min<std::uint64_t>(4096, remaining_));
        read_bytes(count);
        for (std::size_t index = 0; index < count; ++index) {
            const auto* frame = buffer_.data() + index * bytes_per_frame_;
            const double left = decode(frame);
            const double right = decode(frame + bytes_per_sample_);
            const double mix = (left + right) * 0.5;
            left_power += left * left;
            right_power += right * right;
            mix_power += mix * mix;
        }
    }
    if (mix_power < 0.10 * std::max(left_power, right_power)) {
        info_.selection = left_power >= right_power ? "left" : "right";
    } else {
        info_.selection = "average";
    }
}

std::size_t WavReader::read(std::span<float> destination) {
    const auto count = std::size_t(std::min({std::uint64_t(destination.size()), remaining_,
                                             std::uint64_t{4096}}));
    read_bytes(count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto* frame = buffer_.data() + index * bytes_per_frame_;
        if (info_.selection == "average") {
            destination[index] = (decode(frame) + decode(frame + bytes_per_sample_)) * 0.5F;
        } else {
            destination[index] = decode(frame + (info_.selection == "right" ? bytes_per_sample_ : 0));
        }
    }
    return count;
}

}  // namespace soundtaker
