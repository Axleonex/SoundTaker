#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>

#include "media.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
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

fs::path converter_tool(const wchar_t* name) {
    constexpr wchar_t setting[] = L"SOUNDTAKER_FFMPEG_DIR";
    const auto required = GetEnvironmentVariableW(setting, nullptr, 0);
    if (required) {
        std::wstring configured(required, L'\0');
        const auto written = GetEnvironmentVariableW(setting, configured.data(), required);
        if (!written || written >= required)
            throw std::runtime_error("Could not read SOUNDTAKER_FFMPEG_DIR.");
        configured.resize(written);
        const fs::path directory(configured);
        const auto tool = directory / name;
        if (!directory.is_absolute() || !fs::is_regular_file(tool))
            throw std::runtime_error("Set SOUNDTAKER_FFMPEG_DIR to the full path of the FFmpeg bin folder.");
        return tool;
    }

    std::wstring executable(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, executable.data(),
                                           static_cast<DWORD>(executable.size()));
    if (!length || length >= executable.size())
        throw std::runtime_error("SoundTaker could not locate its application folder.");
    executable.resize(length);
    const auto tool = fs::path(executable).parent_path() / L"ffmpeg" / name;
    if (!fs::is_regular_file(tool))
        throw std::runtime_error("MP3 and MP4 import requires FFmpeg. Copy the contents of its bin folder "
                                 "into the ffmpeg folder beside SoundTakerDesktop.exe, or set "
                                 "SOUNDTAKER_FFMPEG_DIR to the folder containing ffmpeg.exe and ffprobe.exe. "
                                 "You can also open a PCM WAV directly.");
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
    const auto program = converter_tool(executable);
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
        throw std::runtime_error("Could not start FFmpeg. Check that the converter runs from its own folder.");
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

unsigned number(std::string_view value) {
    unsigned parsed{};
    const auto end = value.data() + value.size();
    const auto result = std::from_chars(value.data(), end, parsed);
    if (result.ec != std::errc{} || result.ptr != end)
        throw std::runtime_error("The converter returned an unreadable audio track.");
    return parsed;
}

std::wstring local_file(const fs::path& path) {
    // Force FFmpeg's file protocol even when the filename contains ':'.
    return L"file:" + fs::absolute(path).native();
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
    const bool video = extension_is(source, L".mp4");
    if (!video && !extension_is(source, L".mp3"))
        throw std::runtime_error("Choose a WAV, MP3, or MP4 recording.");
    const ScratchDirectory scratch;
    const auto transcript = scratch.path() / "tracks.txt";
    std::vector<std::wstring> args{L"-v", L"error", L"-max_alloc", L"134217728",
                                   L"-protocol_whitelist", L"file"};
    // The probe can list MP4 tracks even when the configured converter
    // cannot decode their codec. The selected track is decoded later.
    if (video) args.push_back(L"-nofind_stream_info");
    args.insert(args.end(), {L"-f", video ? L"mov" : L"mp3", L"-select_streams", L"a",
        L"-show_entries", L"stream=index,codec_name,channels:stream_tags=language",
        L"-of", L"csv=p=0", L"-i", local_file(source)});
    run(L"ffprobe.exe", args, transcript, 30000,
        video ? "Could not read the MP4 timeline." : "Could not read this MP3 recording.");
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
    std::vector<std::wstring> args{L"-nostdin", L"-hide_banner", L"-loglevel", L"error", L"-xerror",
                                   L"-n", L"-max_alloc", L"134217728", L"-protocol_whitelist", L"file"};
    if (video) args.insert(args.end(), {L"-copyts", L"-start_at_zero"});
    args.insert(args.end(), {L"-f", video ? L"mov" : L"mp3", L"-i", local_file(source), L"-map",
        L"0:" + std::to_wstring(track.index), L"-vn", L"-sn", L"-dn", L"-map_metadata", L"-1"});
    if (track.channels) args.insert(args.end(), {L"-ac", track.channels == 1 ? L"1" : L"2"});
    args.insert(args.end(), {L"-ar", L"48000"});
    if (video) args.insert(args.end(), {L"-af", L"aresample=48000:async=1:first_pts=0"});
    // Stop just beyond the recording limit so the WAV reader can distinguish
    // a recording that is too long from a valid recording at the limit.
    args.insert(args.end(), {L"-t", L"1200.1", L"-c:a", L"pcm_s24le", L"-f", L"wav", local_file(output)});
    run(L"ffmpeg.exe", args, scratch.path() / "decode.txt", 180000,
        video ? "Could not decode the selected MP4 audio track. Check that your FFmpeg build "
                "supports the track's codec."
              : "Could not decode this MP3 recording.");
    return output;
}

} // namespace soundtaker::desktop
