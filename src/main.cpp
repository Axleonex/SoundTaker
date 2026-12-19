#include "soundtaker/exports.hpp"

#include <charconv>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

namespace fs = std::filesystem;
using namespace soundtaker;

void help() {
    std::cout << "SoundTaker " << engine_version << " - offline solo guitar transcription\n"
        "Usage: soundtaker INPUT.wav --out NEW_DIRECTORY [options]\n"
        "  --detector yin|mpm            Default yin\n"
        "  --channel auto|left|right     Default auto\n"
        "  --tuning HZ                  A4, 400-480 (default 440)\n"
        "  --min-hz HZ --max-hz HZ       Range 50-3000 (default 75-1400)\n"
        "  --min-note-ms MS              20-1000 (default 60)\n"
        "  --sensitivity VALUE           0-1 (default 0.5)\n"
        "  --label-offset SECONDS        Original Audacity selection start (default 0)\n"
        "Creates MIDI, an LMMS project, timestamped TXT/CSV, versioned JSON, and Audacity labels.\n";
}

struct Command {
    fs::path input;
    fs::path output;
    Settings settings;
    Channel channel = Channel::automatic;
    double label_offset{};
};

double number(const fs::path& path) {
    const auto value = path.string();
    double result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
        !std::isfinite(result)) {
        throw std::runtime_error("Expected a finite number");
    }
    return result;
}

Command parse(std::span<const fs::path> args) {
    Command cmd;
    cmd.input = args.front();
    for (std::size_t index = 1; index < args.size(); ++index) {
        const auto option = args[index].string();
        if (++index == args.size()) {
            throw std::runtime_error("Missing value for " + option);
        }
        const auto& value = args[index];
        if (option == "--out") {
            cmd.output = value;
        } else if (option == "--detector") {
            if (value != "yin" && value != "mpm") {
                throw std::runtime_error("Detector must be yin or mpm");
            }
            cmd.settings.detector = value == "yin" ? Detector::yin : Detector::mpm;
        } else if (option == "--channel") {
            if (value != "auto" && value != "left" && value != "right") {
                throw std::runtime_error("Channel must be auto, left, or right");
            }
            cmd.channel = value == "auto" ? Channel::automatic
                : value == "left" ? Channel::left : Channel::right;
        } else if (option == "--tuning") {
            cmd.settings.tuning = number(value);
        } else if (option == "--min-hz") {
            cmd.settings.min_hz = number(value);
        } else if (option == "--max-hz") {
            cmd.settings.max_hz = number(value);
        } else if (option == "--min-note-ms") {
            cmd.settings.min_note_ms = number(value);
        } else if (option == "--sensitivity") {
            cmd.settings.sensitivity = number(value);
        } else if (option == "--label-offset") {
            cmd.label_offset = number(value);
        } else {
            throw std::runtime_error("Unknown option " + option);
        }
    }
    if (cmd.output.empty()) {
        throw std::runtime_error("--out must name a new directory");
    }
    if (cmd.label_offset < 0 || cmd.label_offset > 1e6) {
        throw std::runtime_error("--label-offset must be between 0 and 1000000 seconds");
    }
    return cmd;
}

int run(std::span<const fs::path> args) {
    if (args.empty() || (args.size() == 1 && args.front() == "--help")) {
        help();
        return 0;
    }
    if (args.size() == 1 && args.front() == "--version") {
        std::cout << "SoundTaker " << engine_version << '\n';
        return 0;
    }
    const auto cmd = parse(args);
    if (fs::exists(cmd.output)) {
        throw std::runtime_error("Output directory already exists; choose a new directory");
    }
    WavReader input(cmd.input, cmd.channel);
    const auto notes = transcribe(input, cmd.settings);
    write_exports(cmd.output, cmd.input, input.info(), cmd.settings, notes, cmd.label_offset);
    std::cout << "Exported " << notes.size() << (notes.size() == 1 ? " note" : " notes")
              << " using " << detector_name(cmd.settings.detector) << " ("
              << input.info().selection << " channel selection).\n";
    return 0;
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        const std::vector<fs::path> arguments(argv + 1, argv + argc);
        return run(arguments);
    } catch (const std::exception& error) {
        std::cerr << "SoundTaker: " << error.what() << '\n';
        return 1;
    }
}
