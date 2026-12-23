#!/bin/bash
# Builds DeepMorph (Release; the AU, and the VST3 for Stressor) outside Google Drive, then runs the offline tests.
#   Tools/build.sh            build and test
#   Tools/build.sh --no-test  build only
set -euo pipefail
. "$(dirname "$0")/paths.sh"
check_build_dir
mkdir -p "$BUILD_DIR"
if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    "$CMAKE" -S "$ROOT" -B "$BUILD_DIR" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DDEEPMORPH_VST3=ON \
        -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)" \
        -DCMAKE_OBJC_COMPILER="$(xcrun -f clang)" -DCMAKE_OBJCXX_COMPILER="$(xcrun -f clang++)" > /dev/null
fi
"$CMAKE" --build "$BUILD_DIR" -j"${DEEPMORPH_JOBS:-$(sysctl -n hw.ncpu)}"
echo "Built: $COMPONENT"
if [[ "${1:-}" != "--no-test" ]]; then 
    # the sound's checks and the plug-in's side by side
    "$BUILD_DIR/SoundTests" > "$BUILD_DIR/sound-tests.txt" & sound=$!
    ok=0; "$TESTS" || ok=1
    wait $sound || ok=1
    grep FAIL "$BUILD_DIR/sound-tests.txt" || true
    echo "The sound: $(tail -1 "$BUILD_DIR/sound-tests.txt")"
    cp "$BUILD_DIR/test-output/panel-guide.png" "$BUILD_DIR/test-output/screenshot.png"   # (for the download page)
    exit $ok
fi
