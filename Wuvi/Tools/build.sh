#!/bin/bash
# Configures and builds Wuvi (Release) OUTSIDE Google Drive, signs the app ad-hoc, then runs the tests.
#   Tools/build.sh             everything
#   Tools/build.sh WuviTests   only that target (and run the tests)
# CMake.app with Unix Makefiles and Xcode's clang (as Wuv: /usr/local/bin/cmake is Intel-only here).
set -euo pipefail
source "$(dirname "$0")/paths.sh"
mkdir -p "$WUVI_BUILD_DIR"
CMAKE=/Applications/CMake.app/Contents/bin/cmake
[[ -x "$CMAKE" ]] || CMAKE="$(command -v cmake)"
TARGET="${1:-}"
"$CMAKE" -S "$WUVI_ROOT" -B "$WUVI_BUILD_DIR" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)" >/dev/null
if [[ -n "$TARGET" ]]; then
    "$CMAKE" --build "$WUVI_BUILD_DIR" -j"$(sysctl -n hw.ncpu)" --target "$TARGET"
else
    "$CMAKE" --build "$WUVI_BUILD_DIR" -j"$(sysctl -n hw.ncpu)"
    wuvi_sign "$WUVI_APP"
    echo "Built: $WUVI_APP"
fi
if [[ -z "$TARGET" || "$TARGET" == "WuviTests" ]]; then
    echo "== Tests =="
    "$WUVI_TESTS" "$WUVI_TEST_OUTPUT"
fi
