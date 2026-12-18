# Third-party notices

The [SoundTaker license](LICENSE) covers SoundTaker's original code and documentation. The portable Windows executables include open-source runtime code. FFmpeg and the Vamp SDK are documented here for optional workflows.

## LLVM-MinGW runtime

Portable Windows builds configured with `SOUNDTAKER_OPEN_WINDOWS_RUNTIME` link the LLVM and MinGW-w64 runtime code statically. The package includes LLVM's Apache 2.0 license with LLVM exceptions, the MinGW-w64 runtime notices, and the winpthreads notice in `licenses`. Windows supplies the Universal C Runtime and operating system APIs. [LLVM license](https://llvm.org/LICENSE.txt) [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw)

## External FFmpeg

For optional MP3 and MP4 import, SoundTaker runs the user's FFmpeg and ffprobe executables as separate programs. The user's FFmpeg installation carries its own license terms. [FFmpeg license](https://ffmpeg.org/legal.html)

## Vamp Plugin SDK 2.10

When explicitly enabled, the optional SoundTaker Vamp build retrieves the pinned upstream SDK and compiles SDK code under its MIT-style license. Its install includes the complete SDK notices in `vamp/VAMP-SDK-LICENSE.txt`. [SDK source release](https://github.com/vamp-plugins/vamp-plugin-sdk/releases/tag/vamp-plugin-sdk-v2.10)
