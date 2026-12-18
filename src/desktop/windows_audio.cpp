#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include "windows_audio.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <fstream>
#include <optional>
#include <stdexcept>

namespace soundtaker::desktop {
namespace {

using Microsoft::WRL::ComPtr;

void check(HRESULT result, const char* message) {
    if (FAILED(result)) throw std::runtime_error(message);
}

class ComApartment {
public:
    ComApartment() {
        check(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "Could not initialize Windows audio.");
    }
    ~ComApartment() { CoUninitialize(); }
    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;
};

class SystemLibrary {
public:
    explicit SystemLibrary(const wchar_t* name)
        : module_(LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        if (!module_)
            throw std::runtime_error("Windows Media Foundation is required for MP4 import.");
    }
    ~SystemLibrary() { FreeLibrary(module_); }
    SystemLibrary(const SystemLibrary&) = delete;
    SystemLibrary& operator=(const SystemLibrary&) = delete;

    template<typename Function>
    Function get(const char* name) const {
        const auto address = GetProcAddress(module_, name);
        if (!address) throw std::runtime_error("Windows Media Foundation is required for MP4 import.");
        return std::bit_cast<Function>(address);
    }
private:
    HMODULE module_;
};

class Mp4Reader {
public:
    explicit Mp4Reader(const fs::path& path) {
        auto startup = platform_.get<decltype(&MFStartup)>("MFStartup");
        auto create = readwrite_.get<decltype(&MFCreateSourceReaderFromURL)>("MFCreateSourceReaderFromURL");
        check(startup(MF_VERSION, MFSTARTUP_LITE), "Could not start Windows Media Foundation.");
        if (FAILED(create(fs::absolute(path).c_str(), nullptr, reader_.GetAddressOf()))) {
            shutdown_();
            throw std::runtime_error("Could not read this MP4. The file may be damaged or use unsupported audio.");
        }
    }
    ~Mp4Reader() {
        reader_.Reset();
        shutdown_();
    }
    IMFSourceReader* operator->() const { return reader_.Get(); }
private:
    ComApartment apartment_;
    SystemLibrary platform_{L"mfplat.dll"};
    SystemLibrary readwrite_{L"mfreadwrite.dll"};
    decltype(&MFShutdown) shutdown_ = platform_.get<decltype(&MFShutdown)>("MFShutdown");
    ComPtr<IMFSourceReader> reader_;
};

struct PcmFormat {
    UINT32 rate{};
    UINT32 channels{};
    UINT32 bits{};
    UINT32 alignment() const { return channels * (bits / 8); }
    bool operator==(const PcmFormat&) const = default;
};

PcmFormat pcm_format(IMFSourceReader* source, DWORD track) {
    ComPtr<IMFMediaType> format;
    check(source->GetCurrentMediaType(track, format.GetAddressOf()), "Could not read the Windows audio format.");
    PcmFormat result;
    format->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &result.rate);
    format->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &result.channels);
    format->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &result.bits);
    if (result.rate == 0 || result.rate > 192000 || result.channels == 0 || result.channels > 8 ||
        (result.bits != 16 && result.bits != 24 && result.bits != 32))
        throw std::runtime_error("The selected MP4 track uses an unsupported audio format.");
    return result;
}

class PcmFile {
public:
    PcmFile(const fs::path& path, PcmFormat format, std::int64_t start_time)
        : file_(path, std::ios::binary), format_(format), start_time_(start_time) {
        file_.exceptions(std::ios::failbit | std::ios::badbit);
        write_header(0);
    }

    void append(LONGLONG timestamp, const BYTE* bytes, DWORD size) {
        if (!size) return;
        if (size % format_.alignment())
            throw std::runtime_error("Windows returned an incomplete audio frame.");
        constexpr LONGLONG max_clock=86400LL * 10000000;
        if (timestamp < -max_clock || timestamp > max_clock)
            throw std::runtime_error("The MP4 track has an invalid starting time.");
        if (!first_timestamp_) first_timestamp_ = timestamp;
        timestamp = timestamp - *first_timestamp_ + start_time_;
        if (timestamp > 1200LL * 10000000)
            throw std::runtime_error("Open a recording up to 20 minutes long.");
        if (timestamp < -1200LL * 10000000)
            throw std::runtime_error("The MP4 track has an invalid starting time.");
        const auto start = (timestamp * format_.rate + 5000000) / 10000000;
        const auto frames = size / format_.alignment();
        if (start < static_cast<std::int64_t>(written_) - 1) {
            const auto overlapping = static_cast<std::int64_t>(written_) - start;
            const auto skip = static_cast<DWORD>(std::min<std::int64_t>(overlapping, frames));
            bytes += skip * format_.alignment();
            size -= skip * format_.alignment();
        } else if (start > static_cast<std::int64_t>(written_) + (written_ == 0 ? 0 : 1)) {
            auto gap = static_cast<std::uint64_t>(start) - written_;
            while (gap) {
                const std::array<char, 16384> silence{};
                const auto count = std::min<std::uint64_t>(gap, silence.size() / format_.alignment());
                write(silence.data(), count * format_.alignment());
                gap -= count;
            }
        }
        write(reinterpret_cast<const char*>(bytes), size);
    }

    void close() {
        if (!written_) throw std::runtime_error("The selected audio track is empty.");
        const auto data_size = static_cast<std::uint32_t>(written_ * format_.alignment());
        if (data_size % 2) file_.put('\0');
        file_.seekp(0);
        write_header(data_size);
        file_.close();
    }
private:
    void write(const char* data, std::uint64_t bytes) {
        if (bytes == 0) return;
        const auto frames = bytes / format_.alignment();
        if (written_ + frames > 1200ULL * format_.rate ||
            (written_ + frames) * format_.alignment() > UINT32_MAX - 37ULL)
            throw std::runtime_error("Open a recording up to 20 minutes long.");
        file_.write(data, static_cast<std::streamsize>(bytes));
        written_ += frames;
    }

    void write_header(std::uint32_t data_size) {
        // Windows PCM is little-endian. Write each RIFF field separately.
        const auto dword = [&](std::uint32_t value) {
            file_.write(reinterpret_cast<const char*>(&value), sizeof(value));
        };
        const auto word = [&](std::uint16_t value) {
            file_.write(reinterpret_cast<const char*>(&value), sizeof(value));
        };
        file_.write("RIFF", 4);
        dword(36 + data_size + data_size % 2);
        file_.write("WAVEfmt ", 8);
        dword(16);
        word(1);
        word(static_cast<std::uint16_t>(format_.channels));
        dword(format_.rate);
        dword(format_.rate * format_.alignment());
        word(static_cast<std::uint16_t>(format_.alignment()));
        word(static_cast<std::uint16_t>(format_.bits));
        file_.write("data", 4);
        dword(data_size);
    }

    std::ofstream file_;
    const PcmFormat format_;
    const std::int64_t start_time_;
    std::optional<LONGLONG> first_timestamp_;
    std::uint64_t written_{};
};

} // namespace

unsigned decode_mp4_to_pcm(const fs::path& path, std::int64_t start_time, const fs::path& output) {
    const Mp4Reader reader(path);
    constexpr auto track = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    check(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE),
          "Could not select the MP4 audio.");
    check(reader->SetStreamSelection(track, TRUE), "Could not select the MP4 audio track.");
    const SystemLibrary platform(L"mfplat.dll");
    const auto make_type = platform.get<decltype(&MFCreateMediaType)>("MFCreateMediaType");
    ComPtr<IMFMediaType> request;
    check(make_type(request.GetAddressOf()), "Could not start Windows audio conversion.");
    check(request->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio), "Could not request Windows audio conversion.");
    check(request->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM), "Could not request PCM output.");
    check(reader->SetCurrentMediaType(track, nullptr, request.Get()),
          "Windows could not decode this MP4 audio codec. Open a compatible PCM WAV or try another track.");
    const auto format = pcm_format(reader.operator->(), track);
    PcmFile wav(output, format, start_time);
    for (;;) {
        DWORD flags{};
        LONGLONG timestamp{};
        ComPtr<IMFSample> sample;
        check(reader->ReadSample(track, 0, nullptr, &flags, &timestamp, sample.GetAddressOf()),
              "Windows could not decode this MP4 audio track.");
        if (flags & MF_SOURCE_READERF_ERROR)
            throw std::runtime_error("This MP4 audio track could not be decoded.");
        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && pcm_format(reader.operator->(), track) != format)
            throw std::runtime_error("This MP4 audio track changes format during playback.");
        if (sample) {
            ComPtr<IMFMediaBuffer> buffer;
            check(sample->ConvertToContiguousBuffer(buffer.GetAddressOf()), "Could not read decoded MP4 audio.");
            BYTE* data{};
            DWORD size{};
            check(buffer->Lock(&data, nullptr, &size), "Could not read decoded MP4 samples.");
            try {
                wav.append(timestamp, data, size);
            } catch (...) {
                buffer->Unlock();
                throw;
            }
            buffer->Unlock();
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    wav.close();
    return format.channels;
}

} // namespace soundtaker::desktop
