#!/bin/bash
# Builds Mug Synth (Release) into the build folder outside Google Drive (see Tools/paths.sh).
#
#   Tools/build.sh            build (fast: only what changed is recompiled)
#   Tools/build.sh --test     build, then run the test tool (screenshots in <build>/test-output)
#
# Keeps the build folder from growing: it starts from scratch when
#   - the folder is over 1 GB (old leftovers have accumulated), or
#   - the makeasound version changed since the last build (stale library files), or
#   - the folder was configured for a different project location (the project moved).
# A fresh build takes ~85 s instead of ~30 s, and nothing else is lost.

set -euo pipefail
. "$(dirname "$0")/paths.sh"
check_build_dir

MAX_KB=$((1024 * 1024))   # 1 GB
makeasound_version="$(/usr/bin/git -C "$ROOT/../Libs/makeasound" rev-parse --short HEAD 2>/dev/null || echo unknown)"
stamp="$BUILD_DIR/.mugsynth-build-stamp"
wanted="makeasound=$makeasound_version source=$ROOT"

fresh_reason=""
if [[ -d "$BUILD_DIR" ]]; then
    size_kb=$(du -sk "$BUILD_DIR" | cut -f1)
    if (( size_kb > MAX_KB )); then
        fresh_reason="it has grown to $((size_kb / 1024)) MB (limit 1 GB)"
    elif [[ ! -f "$stamp" || "$(cat "$stamp")" != "$wanted" ]]; then
        fresh_reason="makeasound or the project location changed since the last build"
    fi
fi
if [[ -n "$fresh_reason" ]]; then
    echo "Starting the build folder fresh: $fresh_reason."
    rm -rf "$BUILD_DIR"
fi

mkdir -p "$BUILD_DIR"
if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    "$CMAKE" -S "$ROOT" -B "$BUILD_DIR" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)" \
        -DCMAKE_OBJC_COMPILER="$(xcrun -f clang)" -DCMAKE_OBJCXX_COMPILER="$(xcrun -f clang++)" > /dev/null
fi
"$CMAKE" --build "$BUILD_DIR" -j"$(sysctl -n hw.ncpu)"
echo "$wanted" > "$stamp"

echo "Built: $COMPONENT"
echo "Build folder: $BUILD_DIR ($(du -sh "$BUILD_DIR" | cut -f1))"

if [[ "${1:-}" == "--test" ]]; then
    rm -f "$BUILD_DIR/.mugsynth-tests-passed"
    "$TOOL" "$BUILD_DIR/test-output"
    # Every check passed (the tool exits non-zero otherwise, and set -e stops here). Record which
    # build passed: Tools/publish_release.sh (run only when the user chooses Publish) publishes only that exact plug-in.
    version="$(sed -n 's/^project(MugSynth VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
    echo "$version $(shasum -a 256 "$COMPONENT/Contents/MacOS/Mug Synth" | cut -d' ' -f1)" > "$BUILD_DIR/.mugsynth-tests-passed"
fi
