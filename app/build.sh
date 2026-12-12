#!/usr/bin/env bash
# Compila o motor para WebAssembly (app/web/engine.wasm).
# Requer clang + lld com wasi-libc e libc++ para wasm32 (Ubuntu:
#   apt install wasi-libc libc++-18-dev-wasm32 libclang-rt-18-dev-wasm32 binaryen)
set -euo pipefail
cd "$(dirname "$0")/.."

CXX=${CXX:-clang++-18}
command -v "$CXX" >/dev/null || CXX=clang++

"$CXX" --target=wasm32-wasi -mexec-model=reactor -std=c++17 -O3 -DNDEBUG \
    -fno-exceptions -fno-rtti -flto \
    -Wl,--strip-all -Wl,--lto-O3 -Wl,-z,stack-size=1048576 \
    -o app/web/engine.wasm \
    app/api.cpp src/bitboard.cpp src/position.cpp src/eval.cpp src/nnue.cpp src/tt.cpp src/search.cpp -lc++abi

if command -v wasm-opt >/dev/null; then
    wasm-opt -O3 --enable-bulk-memory --enable-sign-ext --enable-nontrapping-float-to-int \
        app/web/engine.wasm -o app/web/engine.wasm
fi
ls -l app/web/engine.wasm
