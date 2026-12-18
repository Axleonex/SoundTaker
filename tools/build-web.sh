#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
: "${WASI_SDK_PATH:?Set WASI_SDK_PATH to the extracted WASI SDK 35 directory}"
mkdir -p docs/app
"$WASI_SDK_PATH/bin/clang++" -std=c++20 -O3 -msimd128 -ffp-contract=off \
  -mexec-model=reactor -flto -fwasm-exceptions -mllvm -wasm-use-legacy-eh=false -Iinclude \
  -Wl,--strip-all,--gc-sections,--max-memory=335544320 \
  src/web/engine.cpp src/transcription.cpp -lunwind -o docs/app/engine.wasm
