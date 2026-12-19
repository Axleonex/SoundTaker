#pragma once

#include "soundtaker/transcription.hpp"

#include <string>

namespace soundtaker {

inline constexpr std::string_view engine_version = "0.1.0";

[[nodiscard]] std::string note_name(int midi);

enum class NoteExport { midi, lmms, labels, csv, json };

// Write one interchange file. The caller manages destination replacement.
void write_note_export(const std::filesystem::path& path, NoteExport format,
                       const std::filesystem::path& input_path,
                       const AudioInfo& info, const Settings& settings,
                       std::span<const Note> notes);

// Create an output directory containing the interchange files. An existing
// directory is never replaced. Notes use the original WAV sample timeline.
void write_exports(const std::filesystem::path& new_directory,
                   const std::filesystem::path& input_path,
                   const AudioInfo& info, const Settings& settings,
                   std::span<const Note> notes, double label_offset = 0.0);

}  // namespace soundtaker
