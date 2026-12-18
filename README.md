# SoundTaker

SoundTaker is an offline Windows beta for clean, unaccompanied guitar with one sounding note at a time. The Windows desktop turns WAV, MP3, and MP4 audio into an editable piano roll, MIDI, and timestamped notes. The desktop app, command-line tool, and Sonic Visualiser adapter share a classical signal-processing engine. Python is used for verification and evaluation.

## Download and use

Download the Windows x64 ZIP from [GitHub Releases](https://github.com/axleonex/SoundTaker/releases). Extract the entire ZIP and launch `SoundTakerDesktop.exe`. WAV works directly. Keep the included `ffmpeg` folder beside the application to open MP3 and MP4 files with supported audio. For AAC audio in MP4, [configure an AAC-capable FFmpeg build](docs/MANUAL.md#open-mp4-files-with-aac-audio).

The [SoundTaker manual](docs/MANUAL.md) walks through installation, your first transcription, editing, project files, and exports.

## Build from source

The portable x64 release uses [LLVM-MinGW 20261215](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) with CMake, Ninja, and Python 3.11 or later. Extract the Windows x64 UCRT toolchain and set `$llvmMingw` to the extracted toolchain folder. The release option links the LLVM-MinGW runtime statically and installs its license notices with the application.

```powershell
$compiler = Join-Path $llvmMingw 'bin\x86_64-w64-mingw32-clang++.exe'
cmake -S . -B build-llvm -G Ninja "-DCMAKE_CXX_COMPILER=$compiler" -DCMAKE_BUILD_TYPE=Release -DSOUNDTAKER_OPEN_WINDOWS_RUNTIME=ON
cmake --build build-llvm
ctest --test-dir build-llvm --output-on-failure
cmake --install build-llvm --prefix .\build-llvm\package
```

Build in PowerShell with CMake and Visual Studio 2022 Desktop development with C++. The first build downloads the pinned Vamp SDK. Use Python 3.11+ for verification. For a CLI-only build, configure with `-DSOUNDTAKER_BUILD_DESKTOP=OFF -DSOUNDTAKER_BUILD_VAMP=OFF -DBUILD_TESTING=OFF`.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\SoundTakerDesktop.exe
.\build\Release\soundtaker.exe '.\solo.wav' --out '.\solo-notes'
```

To build a media-enabled Windows package, build FFmpeg with `tools/build-ffmpeg-windows.sh` and set the CMake option `SOUNDTAKER_FFMPEG_PACKAGE` to the generated folder. The folder includes the unmodified FFmpeg source archive, build recipe, and LGPL notice. Set `SOUNDTAKER_MEDIA_FIXTURE_FFMPEG` to an FFmpeg executable with MP3, AAC, and MPEG-4 encoders to enable the media regression test. [FFmpeg project and license](https://ffmpeg.org/legal.html)

## Desktop workflow

Choose **Open audio** and select a WAV, MP3, or MP4. If the MP4 has several audio tracks, choose the one you want to transcribe. SoundTaker decodes compressed audio to 48 kHz, 24-bit PCM WAV. It keeps mono or stereo and downmixes tracks with more channels to stereo. For MP4, the decoded WAV and note timestamps share the same origin, including leading silence for a delayed track.

Select **Transcribe** and review the draft against the waveform. Use playback, looping, and pitch audition to check notes, then correct their pitch or timing in the piano roll. **Save project** creates a .stk file. For MP3 and MP4 imports it also saves the decoded WAV beside the project. Keep that WAV with the .stk file when moving or sharing a project. For a project opened from a PCM WAV, SoundTaker links to the recording you opened. If a linked WAV moves, locate it when prompted. SoundTaker verifies the recording before opening the project.

Recordings must be nonempty and at most 20 minutes. Direct WAV input supports 16- and 24-bit mono or stereo PCM at 44.1 or 48 kHz. The MP4 audio codec must be supported by the bundled converter. AAC is supported.

### Export

| Option | Output |
| --- | --- |
| MIDI | Editable notes timed against the recording. MIDI uses a 120 BPM timeline and a fixed note velocity. |
| Audacity labels | A text file with start times, end times, and note names. |
| Note table | CSV with pitch, start and end times in samples and seconds, and pitch review data. |
| Source audio | A copy of the playable WAV. For MP3 and MP4 this is the decoded audio used in the project. |
| All note formats | A new folder with MIDI, a plain-text table, Audacity labels, CSV, and JSON. |
| Note data | JSON with source metadata, analysis settings, and notes. |

Choose **Open export folder** after the export to find its files.

Use **Previous note** and **Next note** to select existing notes and **Hear source** to play the selected portion of the recording. **Audition** plays the selected pitch as a reference tone. **Start (seconds)**, **End (seconds)** and **MIDI pitch** set the note's exact values for **Apply**.

| Keyboard shortcut | Action |
|---|---|
| Ctrl+O / Ctrl+Shift+O | Open audio or a project |
| Ctrl+S / Ctrl+Shift+S | Save or Save as |
| Ctrl+E | Export notes |
| Ctrl+Left / Ctrl+Right | Select the previous or next note |
| Ctrl+Up / Ctrl+Down | Raise or lower the selected note by a semitone without moving it in time |
| Ctrl+Page Up / Ctrl+Page Down | Seek backward or forward by a quarter second |
| Ctrl+[ / Ctrl+] | Set the loop start or end at the playhead |
| Ctrl+Z / Ctrl+Y | Undo or redo a note edit |

Use the arrow and undo keys within a note text field for editing that field. Tab moves between controls, and Space activates the focused button.

For Sonic Visualiser 5.2.3 x64, copy `soundtaker-vamp.dll` into a Windows Vamp plugin directory and restart the host. In Sonic Visualiser, open the WAV and choose the **SoundTaker Notes** transform. The adapter emits a Notes layer with a start, duration, and MIDI pitch for each event. Analysis runs offline on up to 30 minutes of mono audio at 44.1 or 48 kHz. McLeod is the default, and YIN is available as a transform parameter. [Vamp SDK](https://www.vamp-plugins.org/code-doc/main.html)

To try the bundled `vamp` folder for one Sonic Visualiser launch, use PowerShell in the extracted beta folder and substitute the path to your Sonic Visualiser executable.

```powershell
$env:VAMP_PATH = (Resolve-Path .\vamp).Path
& 'C:\Program Files\Sonic Visualiser\Sonic Visualiser.exe'
```

For command-line use, choose a new output directory on each run. Input is mono or stereo PCM WAV at 44.1 or 48 kHz and 16 or 24 bits. `--help` lists controls for tuning, pitch range, sensitivity, minimum note duration and stereo channel. YIN is the CLI default. Use `--detector mpm` for the McLeod Pitch Method.

| File | Use |
|---|---|
| `notes.mid` | Edit pitches and timing in a sequencer. Time is encoded at 120 BPM for interchange. |
| `notes.txt` | Read note names and their start/end times in seconds. |
| `notes.csv` | Inspect note timing, pitch and review flags in a spreadsheet. |
| `notes.json` | Keep the detector output with source rate, unquantized sample ranges and analysis settings. |
| `audacity-labels.txt` | View a draft over the recording. If the selection started at 12.3 seconds on its project timeline, pass `--label-offset 12.3`. |

To use a transcription in Ardour, import the source WAV and `notes.mid` onto separate tracks. Set the session to 120 BPM and align both regions to the same starting point. Loop the recording and audition the MIDI to check pitches, starts, and lengths.

## Reproduce the checks

```powershell
python -B .\tests\verify.py --write-host-fixture .\build\host-fixture
python -B .\tests\verify.py --write-performance-wav .\build\performance.wav
python -B .\tools\evaluate.py .\build\Release\soundtaker.exe .\corpus\manifest.json .\build\test-results --split test
python -B .\tools\evaluate.py score-midi .\corpus\excerpt-truth.csv .\corrected.mid
```

A corpus manifest is a JSON object with `schema_version: 1`, `kind: "recorded"` or `"synthetic"`, and a `clips` array. For each clip give an `id`, `performer`, `excerpt`, `split` (`dev` or `test`), `wav`, `truth`, `wav_sha256` and `truth_sha256`. Paths are relative to the manifest. Truth CSV uses `start_s,end_s,midi,reattack` where `reattack` is 1 for an annotated repeated attack and 0 otherwise. Use standard A440 MIDI pitch units, allowing fractional semitones. A `synthetic` corpus reports metrics for engineering checks without entering the recorded release gate. `--detector both` is the evaluator default. The independent host fixture includes a reference MIDI and a label file for a WAV placed at 2.5 seconds in Audacity.

## License

SoundTaker is available under the [BSD 3-Clause license](LICENSE). See the [third-party notices](THIRD_PARTY_NOTICES.md) for FFmpeg and the Vamp Plugin SDK.
