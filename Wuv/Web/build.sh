#!/bin/bash
# Builds Wuv's browser engine (wuv.js + wuv.wasm) with Emscripten: see README.md.
#   Wuv/Web/build.sh               build folder: build/wuv-web at the top of this repository
#   WUVWEB_BUILD_DIR=/x build.sh   build folder /x (the engine goes into /x/engine)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
BUILD="${WUVWEB_BUILD_DIR:-$REPO/build/wuv-web}"
case "$BUILD" in
  *"/Library/CloudStorage/"*|*"/Google Drive/"*) echo "Refusing to build into a synced cloud folder: $BUILD (set WUVWEB_BUILD_DIR)" >&2; exit 1;;
esac
command -v emcmake >/dev/null || { echo "Emscripten not found: install it and put emcc / emcmake on PATH (README.md)" >&2; exit 1; }
command -v cmake >/dev/null || { echo "CMake not found: put cmake on PATH (README.md)" >&2; exit 1; }
B="$BUILD/engine"
mkdir -p "$B"
# (configured from another source folder before: start that build folder afresh)
if [ -f "$B/CMakeCache.txt" ] && ! grep -q "^CMAKE_HOME_DIRECTORY:INTERNAL=$HERE\$" "$B/CMakeCache.txt"; then rm -rf "$B"; mkdir -p "$B"; fi
[ -f "$B/Makefile" ] || emcmake cmake -S "$HERE" -B "$B" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$B" -j "$( (sysctl -n hw.ncpu || nproc) 2>/dev/null || echo 4)" "$@"
echo "Built: $B/wuv.js and $B/wuv.wasm"
