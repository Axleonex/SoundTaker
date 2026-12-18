#pragma once

#include "media.hpp"

namespace soundtaker::desktop {

unsigned decode_mp4_to_pcm(const fs::path& source, std::int64_t start_time, const fs::path& output);

} // namespace soundtaker::desktop
