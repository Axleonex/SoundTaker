# SoundTaker developer guide

For the Windows app and plugin installation instructions, see the [illustrated manual](MANUAL.md). Run the examples below in PowerShell from the repository root.

## Run the browser editor

Serve the checked-in site from the repository root with `python -m http.server 8000 --bind 127.0.0.1 --directory docs`. Open [localhost](http://127.0.0.1:8000/). Use HTTPS or localhost for offline support. No JavaScript build or media server is needed.

The site uses relative URLs. GitHub Pages serves `main` from `/docs` with `.nojekyll`. Change the cache version in `docs/sw.js` whenever you update cached files. Close existing tabs and reopen to activate an updated worker.

### Rebuild the pitch engine

The browser worker runs the mono MPM detector from `src/transcription.cpp`. After changing the detector, rebuild the checked-in WebAssembly module on Linux or WSL with the [WASI SDK 35 x86-64 Linux archive](https://github.com/WebAssembly/wasi-sdk/releases/download/wasi-sdk-35/wasi-sdk-35.0-x86_64-linux.tar.gz) (SHA-256 `92848e3c1e3ba924d88489232ab916af7e7ff143ae9dd5f0e437ee0ba4e88d72`). Set `WASI_SDK_PATH` to its extracted directory and run `bash tools/build-web.sh` from the repository root. Use LF line endings for the shell script. Run `python tools/web-licenses.py` to regenerate browser notices from pinned upstream revisions.

### Check the editor

Install Playwright in a development environment with `python -m pip install playwright` and `python -m playwright install chromium`. Run `python tests/verify_browser.py` to serve a temporary project site, test editing and downloads, reopen projects offline, and transcribe generated recordings at 44.1 and 48 kHz. Add `--channel msedge` and optional local recording paths for system codec tests. Use `--output build/web-test` to keep the test downloads and screenshots. Use synthetic fixtures for these checks.

## Build from source

The portable x64 release uses [LLVM-MinGW 20261215](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) with CMake, Ninja, and Python 3.11 or later. Extract the Windows x64 UCRT toolchain and set `$llvmMingw` to the extracted toolchain folder. The release option links the LLVM-MinGW runtime statically and installs its license notices with the application.

```powershell
$compiler = Join-Path $llvmMingw 'bin\x86_64-w64-mingw32-clang++.exe'
cmake -S . -B build-llvm -G Ninja "-DCMAKE_CXX_COMPILER=$compiler" -DCMAKE_BUILD_TYPE=Release -DSOUNDTAKER_OPEN_WINDOWS_RUNTIME=ON
cmake --build build-llvm
ctest --test-dir build-llvm --output-on-failure
cmake --install build-llvm --prefix .\build-llvm\package
```

To check the first run and toolbar layout on Windows, install the test dependencies with `python -m pip install pywin32 Pillow`. Run `python tests/verify_editor.py build-llvm/SoundTakerDesktop.exe --output build-llvm/editor-check`. This opens a separate offscreen window, checks control positions at minimum and default sizes and exercises the demo, transcription, pitch edits and undo. Add `--wav path/to/solo.wav` to capture a second workflow with a short recording containing at least two notes.

For a CLI-only build, configure with `-DSOUNDTAKER_BUILD_DESKTOP=OFF -DBUILD_TESTING=OFF`. The following commands run the desktop and command-line tools from the LLVM-MinGW build.

```powershell
.\build-llvm\SoundTakerDesktop.exe
.\build-llvm\soundtaker.exe '.\solo.wav' --detector mpm --out '.\solo-notes'
```

To enable the media regression test, set the CMake option `SOUNDTAKER_MEDIA_FIXTURE_FFMPEG` to an FFmpeg executable with MP3, AAC, and MPEG-4 encoders and a neighboring `ffprobe.exe`. The test generates fixtures externally and checks import with the bundled tools when present. [FFmpeg project and license](https://ffmpeg.org/legal.html)

## Package the illustrated manual

The Markdown guide and screenshots install with every build. To include the offline HTML guide in a release, install [Python-Markdown](https://python-markdown.github.io/) in your build environment, then run the commands below. Replace `build-llvm` with your build directory for a plugin package. Regenerate the HTML after changing the guide or its screenshots.

```powershell
python -m pip install Markdown
python -B .\tools\render_manual.py .\build-llvm
cmake --install build-llvm --prefix .\build-llvm\package
```

The offline guide embeds the screenshots. Readers can open it with a browser without installing Python.

### Desktop media behavior

SoundTaker decodes MP3 and MP4 audio to 48 kHz, 24-bit PCM WAV. It keeps mono or stereo and downmixes tracks with more channels to stereo. For MP4, the decoded WAV and note timestamps share the same origin, including leading silence for a delayed track.

## Optional Vamp plugin

To build the adapter, use the compiler variable from the Windows build above. The first configuration downloads the pinned open-source Vamp SDK. Install into a separate folder to keep the standalone package independent. [Vamp SDK](https://www.vamp-plugins.org/code-doc/main.html)

```powershell
cmake -S . -B build-vamp -G Ninja "-DCMAKE_CXX_COMPILER=$compiler" -DCMAKE_BUILD_TYPE=Release -DSOUNDTAKER_OPEN_WINDOWS_RUNTIME=ON -DSOUNDTAKER_BUILD_DESKTOP=OFF -DSOUNDTAKER_BUILD_VAMP=ON
cmake --build build-vamp
ctest --test-dir build-vamp --output-on-failure
cmake --install build-vamp --prefix .\build-vamp\package
```

Point your host at the installed `vamp` folder or copy the plugin into a Windows Vamp plugin directory and restart the host. In Sonic Visualiser, open a WAV and choose the **SoundTaker Notes** transform. The adapter emits a Notes layer with a start, duration, and MIDI pitch for each event. Analysis runs offline on up to 30 minutes of mono audio at 44.1 or 48 kHz. McLeod is the default, and YIN is available as a transform parameter.

For one Sonic Visualiser launch, use PowerShell in the repository root and substitute the path to your Sonic Visualiser executable.

```powershell
$env:VAMP_PATH = (Resolve-Path .\build-vamp\package\vamp).Path
& 'C:\Program Files\Sonic Visualiser\Sonic Visualiser.exe'
```

## Optional live plugins

SoundTaker Live passes audio through unchanged and sends note events to the host. It shares the McLeod pitch tracker with the editor and uses a streaming note detector. See [installation and MIDI routing](MANUAL.md#use-soundtaker-live) for host requirements and timing limitations.

The Windows x64 build below uses the same `$compiler` variable as the standalone build. Enabling this option downloads hash-checked LV2, CLAP and VST3 interface sources into the build directory. The resulting plugins are self-contained. Keep the installed license files with redistributed packages. The Vamp option works independently.

```powershell
cmake -S . -B build-live -G Ninja "-DCMAKE_CXX_COMPILER=$compiler" -DCMAKE_BUILD_TYPE=Release -DSOUNDTAKER_OPEN_WINDOWS_RUNTIME=ON -DSOUNDTAKER_BUILD_DESKTOP=OFF -DSOUNDTAKER_BUILD_LIVE=ON
cmake --build build-live
ctest --test-dir build-live --output-on-failure
cmake --install build-live --prefix .\build-live\package
```

The `live-plugins` test loads all three modules and compares note-on and note-off events, repeat detection, audio passthrough and recovery from a full event buffer at 44.1, 48 and 96 kHz. CLAP is tested with both MIDI and native note events.

## Package a Windows release

Use a clean x64 build with the desktop, live plugins, Vamp and open Windows runtime enabled. Update the release tag in the README and browser download links together. Increment the cache version in `docs/sw.js`. Use the compiler variable from the standalone instructions and install Python Markdown for the illustrated manual.

For Complete and Standalone, build the shared LGPL helpers from the [FFmpeg 9.1 source archive](https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz). In WSL or Linux, use a native C compiler, Make and the LLVM-MinGW x64 cross tools on PATH. From the repository root, run the following once with a new output directory. The script verifies the archive hash and includes the source, license and build instructions.

```bash
mkdir -p build-full
bash tools/build-ffmpeg-windows.sh /path/to/ffmpeg-9.1.tar.xz build-full/ffmpeg
```

Return to PowerShell for the Windows build.

```powershell
cmake -S . -B build-full -G Ninja "-DCMAKE_CXX_COMPILER=$compiler" -DCMAKE_BUILD_TYPE=Release -DSOUNDTAKER_OPEN_WINDOWS_RUNTIME=ON -DSOUNDTAKER_BUILD_DESKTOP=ON -DSOUNDTAKER_BUILD_LIVE=ON -DSOUNDTAKER_BUILD_VAMP=ON
cmake --build build-full
ctest --test-dir build-full --output-on-failure
python tools/package_windows.py build-full v0.1.0-beta.9 build-full/packages
```

Use `--ffmpeg-dir PATH` to select another trusted output of the same script. Packaging runs both helpers to check their versions and licenses. Use `--external-only` for a build that requires users to supply FFmpeg. Test each extracted editor using `python tests/verify_media.py path/to/SoundTakerDesktop.exe path/to/full/ffmpeg.exe` with a separate encoder-capable FFmpeg for fixture generation.

The packager checks the four download URLs in both locations, renders the manual, stages the build and writes **Complete**, **Standalone**, **Live** and **Vamp** ZIPs plus `SHA256SUMS.txt`. Complete contains the editor, both plugin sets and the Audacity analyzer. The analyzer is also copied to the output directory for separate download. The narrower packages keep only their respective binaries, documentation and notices. Test the extracted files before publication.

## Package a Linux release

Use a Linux x86-64 environment with CMake, Ninja, a C++20 compiler and Python 3.11 or later. The Ubuntu 24.04 build uses GCC 13 and dynamically links the system C++ runtime. It includes the CLI and native plugins. The piano roll runs in the browser.

```bash
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DSOUNDTAKER_BUILD_LIVE=ON -DSOUNDTAKER_BUILD_VAMP=ON
cmake --build build-linux
ctest --test-dir build-linux --output-on-failure
python3 tools/package_linux.py build-linux v0.1.0-beta.9 build-linux/packages
```

The archive includes the illustrated Markdown manual, licenses and `Audacity/SoundTaker.ny`. Compare `SHA256SUMS-linux.txt` with the Windows checksums. For a combined release include the Linux archive hash in `SHA256SUMS.txt` and list the identical analyzer only once. Use the same checkout for both builds to preserve line endings.

With Nyquist 3.22 installed, run `python3 tests/verify_audacity.py` to check label pitches, repeated notes, silence, duration and stereo channel selection. To test the host, install the plugin in Audacity, select a region beginning inside the track, run **SoundTaker Notes** and compare label times to the original audio. For LMMS, open `notes.mmp` and render it with the built-in instrument. Check that an A4 region plays at 440 Hz and begins within one grid tick of the original.

## Command-line tool

For command-line use, choose a new output directory on each run. Input is mono or stereo PCM WAV at 44.1 or 48 kHz and 16 or 24 bits. `--help` lists controls for tuning, pitch range, sensitivity, minimum note duration and stereo channel. YIN is the CLI default. Use `--detector mpm` for the McLeod Pitch Method.

| File | Use |
|---|---|
| `notes.mmp` | Open an editable LMMS song at 120 BPM with a built-in instrument. |
| `notes.mid` | Edit pitches and timing in a sequencer. Time is encoded at 120 BPM for interchange. |
| `notes.txt` | Read note names and their start/end times in seconds. |
| `notes.csv` | Inspect note timing, pitch and review flags in a spreadsheet. |
| `notes.json` | Keep the detector output with source rate, unquantized sample ranges and analysis settings. |
| `audacity-labels.txt` | View a draft over the recording. If the selection started at 12.3 seconds on its project timeline, pass `--label-offset 12.3`. |

To use a transcription in Ardour, import the source WAV and `notes.mid` onto separate tracks. Set the session to 120 BPM and align both regions to the same starting point. Loop the recording and audition the MIDI to check pitches, starts, and lengths.

## Reproduce the checks

```powershell
python -B .\tests\verify.py --write-host-fixture .\build-llvm\host-fixture
python -B .\tests\verify.py --write-performance-wav .\build-llvm\performance.wav
```

To score a separate labeled corpus or a corrected MIDI file, substitute your own data paths.

```powershell
python -B .\tools\evaluate.py .\build-llvm\soundtaker.exe .\corpus\manifest.json .\build-llvm\test-results --split test
python -B .\tools\evaluate.py score-midi .\corpus\excerpt-truth.csv .\corrected.mid
```

A corpus manifest is a JSON object with `schema_version: 1`, `kind: "recorded"` or `"synthetic"`, and a `clips` array. For each clip give an `id`, `performer`, `excerpt`, `split` (`dev` or `test`), `wav`, `truth`, `wav_sha256` and `truth_sha256`. Paths are relative to the manifest. Truth CSV uses `start_s,end_s,midi,reattack` where `reattack` is 1 for an annotated repeated attack and 0 otherwise. Use standard A440 MIDI pitch units, allowing fractional semitones. A `synthetic` corpus reports metrics for engineering checks without entering the recorded release gate. `--detector both` is the evaluator default. The independent host fixture includes a reference MIDI and a label file for a WAV placed at 2.5 seconds in Audacity.
