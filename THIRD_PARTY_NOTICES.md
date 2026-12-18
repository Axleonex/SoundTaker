# Third-party notices

The [SoundTaker license](LICENSE) covers SoundTaker's original code and documentation. The portable Windows executables include open-source runtime code. FFmpeg and the Vamp SDK are documented here for optional workflows.

## Browser runtime

The browser editor runs SoundTaker's C++ detector in WebAssembly. The [browser notices](docs/app/NOTICE.txt) include the SoundTaker license and the open-source runtime notices for WASI SDK 35, including LLVM and wasi-libc. The browser supplies media decoding and playback.

## LLVM-MinGW runtime

Portable Windows builds configured with `SOUNDTAKER_OPEN_WINDOWS_RUNTIME` link the LLVM and MinGW-w64 runtime code statically. The package includes LLVM's Apache 2.0 license with LLVM exceptions, the MinGW-w64 runtime notices, and the winpthreads notice in `licenses`. Windows supplies the Universal C Runtime and operating system APIs. [LLVM license](https://llvm.org/LICENSE.txt) [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw)

## External FFmpeg

For optional MP3 and MP4 import, SoundTaker runs the user's FFmpeg and ffprobe executables as separate programs. The user's FFmpeg installation carries its own license terms. [FFmpeg license](https://ffmpeg.org/legal.html)

## Optional live plugin interfaces

SoundTaker's original LV2, CLAP and VST3 adapters use BSD 3-Clause. The optional build uses the following public interface headers. The build installs their upstream license texts under `licenses`. Retain these files with binary distributions. The standalone build does not fetch these dependencies.

| Interface | License | Installed notices |
|---|---|---|
| [LV2 1.18.10](https://gitlab.com/lv2/lv2/-/blob/v1.18.10/COPYING) | ISC | `lv2-LICENSE.txt`, `lv2-authors.txt` |
| [CLAP 1.2.9](https://github.com/free-audio/clap/blob/1.2.9/LICENSE) | MIT | `clap-LICENSE.txt` |
| [Steinberg VST 3 pluginterfaces 3.8.1 build 84](https://github.com/steinbergmedia/vst3_pluginterfaces/blob/v3.8.1_build_84/LICENSE.txt) | MIT | `vst3-LICENSE.txt` |

VST is a trademark of Steinberg Media Technologies GmbH.

## Vamp Plugin SDK 2.10

When explicitly enabled, the optional SoundTaker Vamp build retrieves the pinned upstream SDK and compiles SDK code under its MIT-style license. Its install includes the complete SDK notices in `vamp/VAMP-SDK-LICENSE.txt`. [SDK source release](https://github.com/vamp-plugins/vamp-plugin-sdk/releases/tag/vamp-plugin-sdk-v2.10)
