#!/bin/bash
# Configures and builds Wuv (Release) OUTSIDE Google Drive, signs the app ad-hoc, then runs the unit tests.
#
#   Tools/build.sh            (run from anywhere; finds the project from its own location)
#   Tools/build.sh WuvTests   (only that target, and run it)
#
# Build directory: $WUV_BUILD_DIR, default ~/Library/Caches/NY Builds/Wuv (Tools/paths.sh, the one place for paths).
# Nothing temporary goes into Google Drive: only the installer zip (DEV/INSTALLERS) is written there.
#
# Toolchain quirks on this Mac (as Chop, Jung, Mug Synth): /usr/local/bin/cmake is Intel-only and xcodebuild is
# broken, so we use CMake.app with Unix Makefiles and Xcode's clang.
set -euo pipefail

source "$(dirname "$0")/paths.sh"
ROOT="$WUV_ROOT"
BUILD="$WUV_BUILD_DIR"
mkdir -p "$BUILD"
CMAKE=/Applications/CMake.app/Contents/bin/cmake
[[ -x "$CMAKE" ]] || CMAKE="$(command -v cmake)"   # (the GitHub build machines: cmake on PATH)
TARGET="${1:-}"

"$CMAKE" -S "$ROOT" -B "$BUILD" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)" >/dev/null
if [[ -n "$TARGET" ]]; then
    "$CMAKE" --build "$BUILD" -j"$(sysctl -n hw.ncpu)" --target "$TARGET"
else
    "$CMAKE" --build "$BUILD" -j"$(sysctl -n hw.ncpu)"
    APP="$WUV_APP"
    # Ad-hoc signature ("-"): no Developer ID on this Mac. Enough to run it here.
    codesign --force --deep --sign - "$APP"
    echo "Built: $APP"
fi

echo "== Unit tests =="
"$BUILD/WuvTests_artefacts/Release/WuvTests" "$WUV_TEST_OUTPUT"
rm -f "$WUV_TESTS_PASSED"   # set again below, only after a full build whose tests passed

# A full build also makes the installer (.pkg in a zip) in DEV/INSTALLERS, as Chop's does.
if [[ -z "$TARGET" ]]; then
    # the GitHub screenshot: the app's own snapshot of the tests' demo music (never the owner's files or devices)
    echo "== Release screenshot =="
    rm -f "$WUV_RELEASE_SHOT"
    "$APP/Contents/MacOS/Wuv" --snapshot "$WUV_RELEASE_SHOT" --size 1440x900 --release-shot --do viewSplit \
        --select 4.2 7.0 --markers "0.4:Intro,4.2+2.8:Verse" "$WUV_TEST_OUTPUT/release/Wuv demo.wav" >/dev/null
    [[ -f "$WUV_RELEASE_SHOT" ]] || { echo "error: no release screenshot" >&2; exit 1; }
    # the Getting Started guide's pictures (Tools/make_guide.sh): the same demo music, no device names
    echo "== Guide pictures =="
    GUIDE_SHOTS="$WUV_TEST_OUTPUT/guide"
    DEMO="$WUV_TEST_OUTPUT/release/Wuv demo.wav"
    WUV_BIN="$APP/Contents/MacOS/Wuv"
    rm -rf "$GUIDE_SHOTS"; mkdir -p "$GUIDE_SHOTS"
    cp "$WUV_RELEASE_SHOT" "$GUIDE_SHOTS/main.png"
    "$WUV_BIN" --snapshot "$GUIDE_SHOTS/c.png" --size 1440x900 --release-shot --chain "Podcast (peaks -3)" "$DEMO" >/dev/null
    "$WUV_BIN" --snapshot "$GUIDE_SHOTS/e.png" --size 1440x900 --release-shot --select 4.2 7.0 --effect "Compressor" \
        --preset "Podcast: even and present" "$DEMO" >/dev/null
    "$WUV_BIN" --snapshot "$GUIDE_SHOTS/a.png" --size 1440x900 --release-shot --analysis "$DEMO" >/dev/null
    mv "$GUIDE_SHOTS/c-chain.png" "$GUIDE_SHOTS/chain.png"
    mv "$GUIDE_SHOTS/e-effect.png" "$GUIDE_SHOTS/effect.png"
    mv "$GUIDE_SHOTS/a-loudness.png" "$GUIDE_SHOTS/loudness.png"
    for f in main chain effect loudness; do [[ -f "$GUIDE_SHOTS/$f.png" ]] || { echo "error: no guide picture $f.png" >&2; exit 1; }; done
    echo "== Installer =="
    "$ROOT/Tools/make_installer.sh"
    VERSION="$(sed -n 's/^project(Wuv VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
    ZIP="$WUV_INSTALLERS/Wuv-$VERSION-$WUV_PLATFORM.zip"
    echo "$VERSION $(shasum -a 256 "$ZIP" | cut -d' ' -f1)" > "$WUV_TESTS_PASSED"   # tests passed for exactly this zip
fi
