#!/bin/bash
# Builds DeepFuzz (Release; the AU, and the VST3 for Stressor) outside Google Drive, then runs the offline tests.
#   Tools/build.sh            build and test
#   Tools/build.sh --no-test  build only
set -euo pipefail
. "$(dirname "$0")/paths.sh"
check_build_dir
mkdir -p "$BUILD_DIR"
if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]] || ! grep -q "FUZ_VST3:BOOL=ON" "$BUILD_DIR/CMakeCache.txt"; then
    "$CMAKE" -S "$ROOT" -B "$BUILD_DIR" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DFUZ_VST3=ON \
        -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)" \
        -DCMAKE_OBJC_COMPILER="$(xcrun -f clang)" -DCMAKE_OBJCXX_COMPILER="$(xcrun -f clang++)" > /dev/null
fi
"$CMAKE" --build "$BUILD_DIR" -j"${JOBS:-$(sysctl -n hw.ncpu)}"
echo "Built: $COMPONENT"
if [[ "${1:-}" != "--no-test" ]]; then "$TESTS"; fi
