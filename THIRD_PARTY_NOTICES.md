# Third-party notices

The [SoundTaker license](LICENSE) covers SoundTaker's original code and documentation. Bundled projects retain their own licenses.

## LLVM-MinGW runtime

Portable Windows builds configured with `SOUNDTAKER_OPEN_WINDOWS_RUNTIME` link the LLVM and MinGW-w64 runtime code statically. The package includes LLVM's Apache 2.0 license with LLVM exceptions, the MinGW-w64 runtime notices, and the winpthreads notice in `licenses`. Windows supplies the Universal C Runtime and media services. [LLVM license](https://llvm.org/LICENSE.txt) [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw)

## FFmpeg 9.1

SoundTaker uses FFmpeg for MP3 decoding, MP4 container handling, and PCM conversion. The Windows ZIP includes the converter, shared libraries, LGPL 2.1 license text, exact unmodified source archive, and build instructions in its `ffmpeg` folder. The packaged FFmpeg build disables AAC and Dolby audio decoders, GPL and nonfree components, and network protocols. [FFmpeg license](https://ffmpeg.org/legal.html)

SoundTaker opens MP4 audio through the Media Foundation APIs provided by Windows. The Windows ZIP contains SoundTaker's API integration code as compiled into the app. Windows media components are provided by the installed operating system.

## Vamp Plugin SDK 2.10

The SoundTaker Vamp adapter includes code from the Vamp Plugin SDK under its MIT-style license. The Windows ZIP contains the complete SDK notices in `vamp/VAMP-SDK-LICENSE.txt`. The build retrieves the pinned upstream SDK archive. [SDK source release](https://github.com/vamp-plugins/vamp-plugin-sdk/releases/tag/vamp-plugin-sdk-v2.10)
