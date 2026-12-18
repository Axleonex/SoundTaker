#!/usr/bin/env bash
# Run on Linux/WSL with x86_64-w64-mingw32 tools on PATH and a native C compiler.
set -euo pipefail

if [ "$#" -ne 2 ]; then
    echo "Usage: bash $0 /path/to/ffmpeg-9.1.tar.xz /path/to/new-ffmpeg-package" >&2
    exit 2
fi
source_archive=$(realpath "$1")
package=$(realpath -m "$2")
script=$(realpath "$0")
expected=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
printf '%s  %s\n' "$expected" "$source_archive" | sha256sum --check

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
tar -xf "$source_archive" -C "$work"
cd "$work/ffmpeg-9.1"
./configure \
    --arch=x86_64 --target-os=mingw32 --cross-prefix=x86_64-w64-mingw32- \
    --host-cc="${HOST_CC:-cc}" --disable-autodetect \
    --disable-doc --disable-debug --disable-network --disable-x86asm --disable-ffplay \
    --disable-avdevice --disable-everything --disable-static --enable-shared \
    --enable-protocol=file --enable-demuxer=mov,mp3 --enable-muxer=wav \
    --enable-decoder=mp3,mp3float,aac,aac_latm,alac,ac3,eac3,opus,flac,pcm_s16le,pcm_s24le,pcm_s32le,pcm_f32le \
    --enable-parser=mpegaudio,aac,aac_latm,ac3,opus,flac \
    --enable-encoder=pcm_s24le --enable-filter=aresample,aformat,anull --enable-swresample \
    --prefix="$work/install"
make -j"${JOBS:-8}"
make install

mkdir -- "$package"
cp "$work/install/bin/"*.dll "$work/install/bin/ffmpeg.exe" "$work/install/bin/ffprobe.exe" "$package"
cp COPYING.LGPLv2.1 "$package"
cp "$source_archive" "$package/ffmpeg-9.1.tar.xz"
cp "$script" "$package/build-ffmpeg-windows.sh"
{
    printf 'SoundTaker bundles FFmpeg 9.1 under GNU LGPL 2.1 or later.\n'
    printf 'Upstream source https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz\n'
    printf 'Source SHA-256 %s\n\n' "$expected"
    printf 'The source archive is unmodified. This folder includes source and build script.\n'
    printf 'The Windows tools load the FFmpeg DLLs in this directory.\n\n'
    x86_64-w64-mingw32-gcc --version
} > "$package/BUILD.txt"
