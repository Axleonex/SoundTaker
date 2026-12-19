#include "soundtaker/exports.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <stdexcept>
#include <tuple>

namespace soundtaker {
namespace {

namespace fs = std::filesystem;

constexpr std::array export_files{"notes.mid", "notes.txt", "notes.csv", "notes.json",
                                  "audacity-labels.txt", "notes.mmp"};
constexpr std::uint64_t ticks_per_second = 1920;

void json_string(std::ostream& out, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    out.put('"');
    for (unsigned char character : value) {
        if (character == '"' || character == '\\') {
            out.put('\\');
            out.put(char(character));
        } else if (character < 32) {
            out << "\\u00" << hex[character >> 4] << hex[character & 15];
        } else {
            out.put(char(character));
        }
    }
    out.put('"');
}

std::ofstream output_file(const fs::path& path) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file.imbue(std::locale::classic());
    return file;
}

void write_notes(const std::array<fs::path, 5>& paths, const fs::path& input_path,
                 const AudioInfo& info, const Settings& settings,
                 std::span<const Note> notes, double label_offset) {
    const auto open = [&](std::size_t index) {
        return paths[index].empty() ? std::ofstream{} : output_file(paths[index]);
    };
    auto txt = open(1);
    auto csv = open(2);
    auto json = open(3);
    auto labels = open(4);
    if (txt.is_open()) txt << std::fixed << std::setprecision(6) << "Start (s)\tEnd (s)\tNote\n";
    if (csv.is_open()) csv << std::fixed << std::setprecision(6)
        << "start_sample,end_sample,sample_rate,start_s,end_s,midi,note,cents,review\n";
    if (labels.is_open()) labels << std::fixed << std::setprecision(6);
    if (json.is_open()) {
        json << std::setprecision(12) << "{\n  \"schema_version\": 1,\n  \"engine_version\": \""
             << engine_version << "\",\n  \"source\": {\"filename\": ";
        const auto filename = input_path.filename().u8string();
        json_string(json, {reinterpret_cast<const char*>(filename.data()), filename.size()});
        json << ", \"sample_rate\": " << info.sample_rate << ", \"sample_count\": " << info.samples
             << ", \"channels\": " << info.channels << ", \"selected_channel\": ";
        json_string(json, info.selection);
        json << "},\n  \"analysis\": {\"detector\": ";
        json_string(json, detector_name(settings.detector));
        json << ", \"sample_rate\": " << analysis_rate << ", \"frame_samples\": " << frame_samples
             << ", \"hop_samples\": " << hop_samples << ", \"tuning_hz\": " << settings.tuning
             << ", \"min_hz\": " << settings.min_hz << ", \"max_hz\": " << settings.max_hz
             << ", \"min_note_ms\": " << settings.min_note_ms
             << ", \"sensitivity\": " << settings.sensitivity
             << "},\n  \"label_offset_seconds\": " << label_offset << ",\n  \"notes\": [";
    }
    bool first = true;
    for (const auto& note : notes) {
        const double start = double(note.start_sample) / info.sample_rate;
        const double end = double(note.end_sample) / info.sample_rate;
        const auto name = note_name(note.midi);
        const auto review = note.review == Review::none ? "" : "unstable_pitch";
        if (txt.is_open()) txt << start << '\t' << end << '\t' << name << '\n';
        if (csv.is_open()) csv << note.start_sample << ',' << note.end_sample << ',' << info.sample_rate << ','
            << start << ',' << end << ',' << note.midi << ',' << name << ','
            << note.deviation_cents << ',' << review << '\n';
        if (labels.is_open()) labels << start + label_offset << '\t' << end + label_offset << '\t' << name << '\n';
        if (!json.is_open()) continue;
        json << (first ? "\n" : ",\n") << "    {\"start_sample\": " << note.start_sample
             << ", \"end_sample\": " << note.end_sample << ", \"midi\": " << note.midi
             << ", \"deviation_cents\": " << note.deviation_cents
             << ", \"origin\": ";
        json_string(json, note.origin == Origin::edited ? "edited" : "detector");
        json << ", \"review\": ";
        if (note.review == Review::none) {
            json << "null";
        } else {
            json_string(json, review);
        }
        json << '}';
        first = false;
    }
    if (json.is_open()) json << (first ? "]\n}\n" : "\n  ]\n}\n");
    for (auto* file : {&txt, &csv, &json, &labels}) {
        if (file->is_open()) file->close();
    }
}

void delta(std::vector<unsigned char>& bytes, std::uint64_t ticks) {
    if (ticks > 0x0fffffff) {
        throw std::runtime_error("MIDI event spacing exceeds Standard MIDI File limits");
    }
    std::array<unsigned char, 4> encoded{};
    unsigned position = unsigned(encoded.size()) - 1;
    encoded[position] = static_cast<unsigned char>(ticks & 0x7f);
    while ((ticks >>= 7) != 0) {
        encoded[--position] = static_cast<unsigned char>((ticks & 0x7f) | 0x80);
    }
    bytes.insert(bytes.end(), encoded.begin() + position, encoded.end());
}

struct MidiEvent {
    std::uint64_t tick;
    unsigned char pitch;
    bool starts;
};

// LMMS 1.2 uses 48 ticks per beat and 108 keys. Move extreme pitches
// onto octave-shifted tracks so edited MIDI notes 0..127 survive export.
void write_lmms(const fs::path& path, unsigned rate, std::span<const Note> notes) {
    auto file = output_file(path);
    file << R"xml(<?xml version="1.0"?>
<!DOCTYPE lmms-project>
<lmms-project type="song" creator="LMMS" version="1.0" creatorversion="1.2.2">
<head masterpitch="0" mastervol="100" bpm="120" timesig_numerator="4" timesig_denominator="4"/>
<song><trackcontainer type="song" width="800" height="350" visible="1">
)xml";
    const auto shift = [](int midi) { return midi < 12 ? 12 : midi > 119 ? -12 : 0; };
    const auto tick = [rate](std::uint64_t sample) { return (sample * 96 + rate / 2) / rate; };
    for (int octave : {0, 12, -12}) {
        const auto belongs = [&](const Note& note) { return shift(note.midi) == octave; };
        if (!(notes.empty() && octave == 0) && std::none_of(notes.begin(), notes.end(), belongs))
            continue;
        file << R"xml(<track type="0" name="SoundTaker" muted="0"><instrumenttrack pan="0" pitch="0" basenote=")xml"
             << 57 + octave << R"xml(" vol="100" fxch="0"><instrument name="tripleoscillator"><tripleoscillator vol0="50" vol1="0" vol2="0" coarse0="0" wavetype0="0"/></instrument></instrumenttrack>
<pattern type="1" steps="16" name="SoundTaker" muted="0" pos="0">
)xml";
        std::array<std::uint64_t, 128> ends{};
        for (const auto& note : notes) {
            if (!belongs(note)) continue;
            auto& previous = ends[std::size_t(note.midi)];
            const auto start = std::max(previous, tick(note.start_sample));
            previous = std::max(start + 1, tick(note.end_sample));
            file << "<note pan=\"0\" key=\"" << note.midi - 12 + octave
                 << "\" vol=\"100\" len=\"" << previous - start << "\" pos=\"" << start << "\"/>\n";
        }
        file << R"xml(</pattern></track>
)xml";
    }
    file << R"xml(</trackcontainer></song></lmms-project>
)xml";
    file.close();
}

void write_midi(const fs::path& path, unsigned rate, std::span<const Note> notes) {
    // SMF format 0, 960 ticks per beat, 500,000 microseconds per beat (120 BPM).
    constexpr unsigned char header[]{'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 3, 192,
                                     'M', 'T', 'r', 'k'};
    std::vector<unsigned char> track{0, 0xff, 0x51, 3, 0x07, 0xa1, 0x20};
    std::vector<MidiEvent> events;
    std::array<std::uint64_t, 128> pitch_ends{};
    const auto to_tick = [rate](std::uint64_t sample) {
        return (sample * ticks_per_second + rate / 2) / rate;
    };
    for (const auto& note : notes) {
        const auto pitch = static_cast<unsigned char>(note.midi);
        // A note shorter than a MIDI tick still needs a distinct end. Keep
        // consecutive strikes at this pitch disjoint even after quantization.
        const auto start = std::max(pitch_ends[pitch], to_tick(note.start_sample));
        const auto end = std::max(start + 1, to_tick(note.end_sample));
        events.push_back({start, pitch, true});
        events.push_back({end, pitch, false});
        pitch_ends[pitch] = end;
    }
    std::sort(events.begin(), events.end(), [](const auto& a, const auto& b) {
        // Note-offs precede note-ons at a shared tick to preserve reattacks.
        return std::tie(a.tick, a.starts, a.pitch) < std::tie(b.tick, b.starts, b.pitch);
    });
    std::uint64_t last = 0;
    for (const auto& event : events) {
        delta(track, event.tick - last);
        const auto status = static_cast<unsigned char>(event.starts ? 0x90 : 0x80);
        const auto velocity = static_cast<unsigned char>(event.starts ? 80 : 0);
        track.insert(track.end(), {status, event.pitch, velocity});
        last = event.tick;
    }
    track.insert(track.end(), {0, 0xff, 0x2f, 0});
    if (track.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw std::runtime_error("Export exceeds Standard MIDI File track size");
    }
    const auto length = std::uint32_t(track.size());
    const char size[]{char(length >> 24), char(length >> 16), char(length >> 8), char(length)};
    auto file = output_file(path);
    file.write(reinterpret_cast<const char*>(header), sizeof(header)).write(size, sizeof(size));
    file.write(reinterpret_cast<const char*>(track.data()), std::streamsize(track.size()));
    file.close();
}

void validate_export(const AudioInfo& info, const Settings& settings,
                     std::span<const Note> notes, double label_offset) {
    if (info.sample_rate == 0 || (info.channels != 1 && info.channels != 2) ||
        info.samples > (std::numeric_limits<std::uint64_t>::max() - info.sample_rate / 2) /
                           ticks_per_second) {
        throw std::invalid_argument("Invalid source audio metadata for export");
    }
    const std::array values{settings.tuning, settings.min_hz, settings.max_hz,
                            settings.min_note_ms, settings.sensitivity};
    if (!std::all_of(values.begin(), values.end(), [](double value) { return std::isfinite(value); })) {
        throw std::invalid_argument("Analysis settings must be finite for export");
    }
    if (!std::isfinite(label_offset) || label_offset < 0 || label_offset > 1e6) {
        throw std::invalid_argument("--label-offset must be between 0 and 1000000 seconds");
    }
    std::array<std::uint64_t, 128> pitch_ends{};
    for (const auto& note : notes) {
        if (note.midi < 0 || note.midi > 127 || !std::isfinite(note.deviation_cents) ||
            note.start_sample >= note.end_sample || note.end_sample > info.samples) {
            throw std::invalid_argument("Export contains an invalid pitch or note interval");
        }
        const auto pitch = std::size_t(note.midi);
        if (note.start_sample < pitch_ends[pitch]) {
            throw std::invalid_argument("Separate overlapping notes of the same pitch before export");
        }
        pitch_ends[pitch] = note.end_sample;
    }
}

}  // namespace

std::string note_name(int midi) {
    if (midi < 0 || midi > 127) {
        throw std::invalid_argument("Pitch must be a MIDI note number between 0 and 127");
    }
    constexpr std::array names{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return names[std::size_t(midi % 12)] + std::to_string(midi / 12 - 1);
}

static std::span<const Note> prepare_export(const AudioInfo& info, const Settings& settings,
                                            std::span<const Note> notes, double label_offset,
                                            std::vector<Note>& sorted) {
    const auto ordered = [](const Note& a, const Note& b) {
        return std::tie(a.start_sample, a.end_sample, a.midi) <
               std::tie(b.start_sample, b.end_sample, b.midi);
    };
    if (!std::is_sorted(notes.begin(), notes.end(), ordered)) {
        sorted.assign(notes.begin(), notes.end());
        std::stable_sort(sorted.begin(), sorted.end(), ordered);
        notes = sorted;
    }
    validate_export(info, settings, notes, label_offset);
    return notes;
}

void write_note_export(const fs::path& path, NoteExport format, const fs::path& input_path,
                       const AudioInfo& info, const Settings& settings,
                       std::span<const Note> notes) {
    std::vector<Note> sorted;
    notes = prepare_export(info, settings, notes, 0, sorted);
    if (format == NoteExport::lmms) {
        write_lmms(path, info.sample_rate, notes);
        return;
    }
    if (format == NoteExport::midi) {
        write_midi(path, info.sample_rate, notes);
        return;
    }
    std::array<fs::path, 5> paths;
    switch (format) {
    case NoteExport::labels: paths[4] = path; break;
    case NoteExport::csv: paths[2] = path; break;
    case NoteExport::json: paths[3] = path; break;
    default: throw std::invalid_argument("Unknown note export format");
    }
    write_notes(paths, input_path, info, settings, notes, 0);
}

void write_exports(const std::filesystem::path& new_directory,
                   const std::filesystem::path& input_path,
                   const AudioInfo& info, const Settings& settings,
                   std::span<const Note> notes, double label_offset) {
    std::vector<Note> sorted;
    notes = prepare_export(info, settings, notes, label_offset, sorted);
    if (!fs::create_directory(new_directory)) {
        throw std::runtime_error("Output directory already exists; choose a new directory");
    }
    try {
        write_midi(new_directory / export_files[0], info.sample_rate, notes);
        write_lmms(new_directory / export_files[5], info.sample_rate, notes);
        std::array<fs::path, 5> paths;
        for (std::size_t i = 1; i < paths.size(); ++i) paths[i] = new_directory / export_files[i];
        write_notes(paths, input_path, info, settings, notes, label_offset);
    } catch (...) {
        std::error_code ignored;
        for (const auto* name : export_files) {
            fs::remove(new_directory / name, ignored);
        }
        fs::remove(new_directory, ignored);
        throw;
    }
}

}  // namespace soundtaker
