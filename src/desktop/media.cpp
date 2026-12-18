#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>

#include "media.hpp"
#include "windows_audio.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace soundtaker::desktop {
namespace {

class Handle {
public:
    explicit Handle(HANDLE handle) : handle_(handle) {}
    ~Handle() { if (valid()) CloseHandle(handle_); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    bool valid() const { return handle_ && handle_ != INVALID_HANDLE_VALUE; }
    HANDLE get() const { return handle_; }
private:
    HANDLE handle_;
};

class InheritedHandles {
public:
    explicit InheritedHandles(std::array<HANDLE, 2>& handles) {
        SIZE_T bytes{};
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        list_ = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(), 0, bytes));
        if (list_ && InitializeProcThreadAttributeList(list_, 1, 0, &bytes)) {
            if (UpdateProcThreadAttribute(list_, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                          handles.data(), sizeof(handles), nullptr, nullptr)) return;
            DeleteProcThreadAttributeList(list_);
        }
        if (list_) HeapFree(GetProcessHeap(), 0, list_);
        throw std::runtime_error("Windows could not configure the media converter.");
    }
    ~InheritedHandles() {
        DeleteProcThreadAttributeList(list_);
        HeapFree(GetProcessHeap(), 0, list_);
    }
    LPPROC_THREAD_ATTRIBUTE_LIST get() const { return list_; }
    InheritedHandles(const InheritedHandles&) = delete;
    InheritedHandles& operator=(const InheritedHandles&) = delete;
private:
    LPPROC_THREAD_ATTRIBUTE_LIST list_{};
};

fs::path bundled_tool(const wchar_t* name) {
    std::wstring executable(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, executable.data(),
                                           static_cast<DWORD>(executable.size()));
    if (!length || length >= executable.size())
        throw std::runtime_error("SoundTaker could not locate its application folder.");
    executable.resize(length);
    const auto tool = fs::path(executable).parent_path() / L"ffmpeg" / name;
    if (!fs::is_regular_file(tool))
        throw std::runtime_error("The bundled converter is missing. Extract the entire SoundTaker ZIP.");
    return tool;
}

// CreateProcess takes one command line. Quote arguments according to the
// Windows C runtime rules, including backslashes before closing quotes.
std::wstring quote(std::wstring_view argument) {
    std::wstring result = L"\"";
    std::size_t backslashes = 0;
    for (const auto character : argument) {
        if (character == L'\\') {
            ++backslashes;
            continue;
        }
        result.append(character == L'"' ? 2 * backslashes + 1 : backslashes, L'\\');
        result += character;
        backslashes = 0;
    }
    result.append(2 * backslashes, L'\\');
    result += L'"';
    return result;
}

void run(const wchar_t* executable, const std::vector<std::wstring>& arguments,
         const fs::path& transcript, DWORD timeout, const char* failure) {
    const auto program = bundled_tool(executable);
    auto command = quote(program.native());
    for (const auto& argument : arguments) command += L" " + quote(argument);

    SECURITY_ATTRIBUTES sharing{sizeof(sharing), nullptr, TRUE};
    const Handle output(CreateFileW(transcript.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                                    &sharing, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    const Handle input(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   &sharing, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!input.valid() || !output.valid())
        throw std::runtime_error("Could not prepare a temporary file for audio import.");

    std::array handles{input.get(), output.get()};
    const InheritedHandles inherited(handles);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = input.get();
    startup.StartupInfo.hStdOutput = output.get();
    startup.StartupInfo.hStdError = output.get();
    startup.lpAttributeList = inherited.get();
    PROCESS_INFORMATION process{};
    const auto folder = program.parent_path();
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                        folder.c_str(), &startup.StartupInfo, &process))
        throw std::runtime_error("Could not start the bundled converter. Extract the entire SoundTaker ZIP.");
    const Handle child(process.hProcess);
    const Handle thread(process.hThread);
    const auto wait = WaitForSingleObject(child.get(), timeout);
    if (wait != WAIT_OBJECT_0) {
        TerminateProcess(child.get(), 1);
        WaitForSingleObject(child.get(), 5000);
        throw std::runtime_error("Audio import timed out. Try a shorter recording or a local copy.");
    }
    DWORD code{};
    if (!GetExitCodeProcess(child.get(), &code) || code != 0) throw std::runtime_error(failure);
}

unsigned number(std::string_view value, int base = 10) {
    unsigned parsed{};
    const auto end = value.data() + value.size();
    const auto result = std::from_chars(value.data(), end, parsed, base);
    if (result.ec != std::errc{} || result.ptr != end)
        throw std::runtime_error("The converter returned an unreadable audio track.");
    return parsed;
}

std::wstring local_file(const fs::path& path) {
    // Force FFmpeg's file protocol even when the filename contains ':'.
    return L"file:" + fs::absolute(path).native();
}

std::optional<std::int64_t> stream_start(const std::string& value) {
    if (value == "N/A") return {};
    double seconds{};
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, seconds, std::chars_format::fixed);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(seconds) || std::abs(seconds) > 86400)
        throw std::runtime_error("The MP4 track has an invalid starting time.");
    return std::llround(seconds * 10000000.0);
}

std::vector<AudioTrack> mp4_tracks(const fs::path& source) {
    const ScratchDirectory scratch;
    const auto transcript = scratch.path() / "timeline.txt";
    // Read MP4 track IDs and edit-list timing without instantiating a decoder.
    run(L"ffprobe.exe", {L"-v", L"quiet", L"-nofind_stream_info", L"-max_alloc", L"134217728",
        L"-protocol_whitelist", L"file", L"-f", L"mov", L"-show_entries",
        L"stream=index,codec_name,codec_type,channels,start_time:stream_tags=language", L"-of", L"csv=p=0", L"-i", local_file(source)},
        transcript, 30000, "Could not read the MP4 timeline.");
    if (fs::file_size(transcript) > 65536) throw std::runtime_error("The MP4 has too many tracks.");
    std::ifstream report(transcript);
    if (!report) throw std::runtime_error("Could not read the MP4 timeline.");
    std::optional<std::int64_t> origin;
    std::vector<AudioTrack> tracks;
    for (std::string line; std::getline(report, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream fields(line);
        std::string index, codec, type, channels, timing, language;
        if (!std::getline(fields, index, ',') || !std::getline(fields, codec, ',') ||
            !std::getline(fields, type, ',')) continue;
        if (type != "audio" && type != "video") continue;
        if (type == "audio" && !std::getline(fields, channels, ','))
            throw std::runtime_error("Could not read the MP4 audio track.");
        if (!std::getline(fields, timing, ','))
            throw std::runtime_error("Could not read the MP4 timeline.");
        const auto start = stream_start(timing);
        if (start && (!origin || *start < *origin)) origin = start;
        if (type != "audio") continue;
        std::getline(fields, language);
        if (language.size() != 3 || !std::all_of(language.begin(), language.end(),
             [](char c) { return c >= 'a' && c <= 'z'; })) language.clear();
        tracks.push_back({number(index), number(channels), std::move(codec), std::move(language),
                          start.value_or(std::numeric_limits<std::int64_t>::min())});
    }
    if (tracks.empty()) throw std::runtime_error("This file contains no audio tracks.");
    if (tracks.size() > 128) throw std::runtime_error("This file contains too many audio tracks to list.");
    const auto baseline = origin.value_or(0);
    for (auto& track : tracks) {
        if (track.start_time == std::numeric_limits<std::int64_t>::min()) track.start_time = baseline;
        track.start_time -= baseline;
    }
    return tracks;
}

} // namespace

ScratchDirectory::ScratchDirectory(const fs::path& parent) {
    GUID id{};
    std::array<wchar_t, 40> name{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, name.data(), static_cast<int>(name.size())))
        throw std::runtime_error("Could not create temporary storage.");
    path_ = fs::absolute(parent) / (L"SoundTaker-" + std::wstring(name.data() + 1, 36));
    if (!fs::create_directory(path_)) throw std::runtime_error("Could not create temporary storage.");
}

ScratchDirectory::~ScratchDirectory() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
}

bool extension_is(const fs::path& path, const wchar_t* extension) {
    return CompareStringOrdinal(path.extension().c_str(), -1, extension, -1, TRUE) == CSTR_EQUAL;
}

std::vector<AudioTrack> inspect_media(const fs::path& source) {
    if (!fs::is_regular_file(source)) throw std::runtime_error("Choose a local recording file.");
    if (extension_is(source, L".mp4")) return mp4_tracks(source);
    if (!extension_is(source, L".mp3")) throw std::runtime_error("Choose a WAV, MP3, or MP4 recording.");
    const ScratchDirectory scratch;
    const auto transcript = scratch.path() / "tracks.txt";
    run(L"ffprobe.exe", {L"-v", L"error", L"-max_alloc", L"134217728", L"-protocol_whitelist",
        L"file", L"-f", L"mp3", L"-select_streams", L"a", L"-show_entries",
        L"stream=index,codec_name,channels:stream_tags=language", L"-of", L"csv=p=0",
        L"-i", local_file(source)}, transcript, 30000,
        "Could not read this MP3. The file may be damaged or use unsupported audio.");
    if (fs::file_size(transcript) > 65536)
        throw std::runtime_error("This file contains too many audio tracks to list.");
    std::ifstream report(transcript);
    if (!report) throw std::runtime_error("Could not read the audio track list.");
    std::vector<AudioTrack> tracks;
    for (std::string line; std::getline(report, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::istringstream fields(line);
        std::string index, codec, channels, language;
        if (!std::getline(fields, index, ',') || !std::getline(fields, codec, ',') ||
            !std::getline(fields, channels, ','))
            throw std::runtime_error("Could not read the audio track list.");
        std::getline(fields, language);
        if (language.size() != 3 || !std::all_of(language.begin(), language.end(),
             [](char c) { return c >= 'a' && c <= 'z'; })) language.clear();
        tracks.push_back({number(index), number(channels), std::move(codec), std::move(language)});
    }
    if (tracks.empty()) throw std::runtime_error("This file contains no audio tracks.");
    if (tracks.size() > 128) throw std::runtime_error("This file contains too many audio tracks to list.");
    return tracks;
}

fs::path decode_media(const fs::path& source, const AudioTrack& track,
                      const ScratchDirectory& scratch) {
    const auto output = scratch.path() / "recording.wav";
    const bool video = extension_is(source, L".mp4");
    auto input = source;
    auto stream = track.index;
    auto channels = track.channels;
    if (video) {
        const auto selected = scratch.path() / "selected-track.mp4";
        input = scratch.path() / "windows-decoded.wav";
        // Copy the selected compressed packets into a single-track file.
        // Windows then decodes exactly that track, regardless of its native
        // enumeration order. The original edit-list offset is restored in PCM.
        run(L"ffmpeg.exe", {L"-nostdin", L"-hide_banner", L"-loglevel", L"error", L"-xerror", L"-nofind_stream_info",
            L"-n", L"-max_alloc", L"134217728", L"-protocol_whitelist", L"file", L"-f", L"mov",
            L"-i", local_file(source), L"-map", L"0:" + std::to_wstring(track.index),
            L"-vn", L"-sn", L"-dn", L"-map_metadata", L"-1", L"-c:a", L"copy", L"-t", L"1200.2",
            L"-f", L"mp4", local_file(selected)}, scratch.path() / "select.txt", 60000,
            "Could not isolate the selected MP4 audio track.");
        channels = decode_mp4_to_pcm(selected, track.start_time, input);
        stream = 0;
    }
    std::vector<std::wstring> args{L"-nostdin", L"-hide_banner", L"-loglevel", L"error", L"-xerror",
        L"-n", L"-max_alloc", L"134217728", L"-protocol_whitelist", L"file"};
    args.insert(args.end(), {L"-f", video ? L"wav" : L"mp3", L"-i", local_file(input), L"-map",
        L"0:" + std::to_wstring(stream), L"-vn", L"-sn", L"-dn", L"-map_metadata", L"-1",
        L"-ac", channels == 1 ? L"1" : L"2", L"-ar", L"48000"});
    // Decode just past the supported limit. The WAV reader then rejects an
    // overlong track instead of silently accepting a truncated recording.
    args.insert(args.end(), {L"-t", L"1200.1", L"-c:a", L"pcm_s24le", L"-f", L"wav", local_file(output)});
    run(L"ffmpeg.exe", args, scratch.path() / "decode.txt", 180000,
        "Could not decode the selected audio track. Its codec may be unsupported, or the file may be damaged.");
    return output;
}

} // namespace soundtaker::desktop
