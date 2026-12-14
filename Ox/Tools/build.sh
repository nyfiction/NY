#!/bin/bash
# Builds Ox (Release) into the build folder outside Google Drive (see Tools/paths.sh), then runs the offline tests.
#
#   Tools/build.sh            build, test, then make the installer in DEV/INSTALLERS
#   Tools/build.sh --no-test  build only (no tests, no installer)
#
# The owner's rule (2026-12-14): after every build DEV/INSTALLERS holds the installer of what was just built
# (Tools/make_installer.sh, which also trashes the earlier Ox zip). Only after the tests pass; not on CI, whose
# workflow makes its own.
#
# Starts the build folder fresh when makeasound or the project location changed, or it grew over 1 GB.

set -euo pipefail
. "$(dirname "$0")/paths.sh"
check_build_dir

makeasound_version="$(/usr/bin/git -C "$ROOT/../Libs/makeasound" rev-parse --short HEAD 2>/dev/null || echo unknown)"
stamp="$BUILD_DIR/.ox-build-stamp"
wanted="makeasound=$makeasound_version source=$ROOT"
if [[ -d "$BUILD_DIR" ]]; then
    size_kb=$(du -sk "$BUILD_DIR" | cut -f1)
    if (( size_kb > 1024 * 1024 )) || [[ ! -f "$stamp" || "$(cat "$stamp")" != "$wanted" ]]; then
        echo "Starting the build folder fresh."
        rm -rf "$BUILD_DIR"
    fi
fi

mkdir -p "$BUILD_DIR"
if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    "$CMAKE" -S "$ROOT" -B "$BUILD_DIR" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)" \
        -DCMAKE_OBJC_COMPILER="$(xcrun -f clang)" -DCMAKE_OBJCXX_COMPILER="$(xcrun -f clang++)" > /dev/null
fi
"$CMAKE" --build "$BUILD_DIR" -j"$(sysctl -n hw.ncpu)"   # (the Audio Unit is the Ox-AU target)
echo "$wanted" > "$stamp"
echo "Built: $COMPONENT"
echo "Built: $LITE_COMPONENT"

if [[ "${1:-}" != "--no-test" ]]; then
    "$TESTS"
    if [[ -z "${CI:-}" ]]; then
        "$(dirname "$0")/make_installer.sh"
    fi
fi
