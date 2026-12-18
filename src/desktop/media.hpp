#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace soundtaker::desktop {

namespace fs = std::filesystem;

class ScratchDirectory {
public:
    explicit ScratchDirectory(const fs::path& parent = fs::temp_directory_path());
    ~ScratchDirectory();
    ScratchDirectory(const ScratchDirectory&) = delete;
    ScratchDirectory& operator=(const ScratchDirectory&) = delete;
    const fs::path& path() const { return path_; }
private:
    fs::path path_;
};

struct AudioTrack {
    unsigned index;
    unsigned channels;
    std::string codec;
    std::string language;
    std::int64_t start_time{};
};

bool extension_is(const fs::path& path, const wchar_t* extension);
std::vector<AudioTrack> inspect_media(const fs::path& source);
fs::path decode_media(const fs::path& source, const AudioTrack& track,
                      const ScratchDirectory& scratch);

} // namespace soundtaker::desktop
