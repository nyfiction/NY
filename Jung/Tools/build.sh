#!/bin/bash
# Configures and builds Jung (Release) OUTSIDE Google Drive, then runs the unit tests.
#
#   Tools/build.sh            (run from anywhere; finds the project from its own location)
#
# Build directory: ~/Library/Caches/NY Builds/Jung (Tools/paths.sh; $JUNG_BUILD_DIR overrides it, never inside
# Google Drive). Google Drive can't exclude a subfolder from syncing, so nothing temporary goes into the project:
# build, test output (screenshots, WAVs), logs and staging all live there.
#
# Toolchain quirks on this Mac (same as Mug Synth): /usr/local/bin/cmake is Intel-only and
# xcodebuild is broken, so we use CMake.app with Unix Makefiles and Xcode's clang.

set -euo pipefail

source "$(dirname "$0")/paths.sh"   # JUNG_ROOT, JUNG_BUILD (~/Library/Caches/NY Builds/Jung, never in Drive), jung_guard_temp
ROOT="$JUNG_ROOT"
BUILD="$JUNG_BUILD"
CMAKE=/Applications/CMake.app/Contents/bin/cmake
[[ -x "$CMAKE" ]] || CMAKE="$(command -v cmake)"   # (the GitHub build machines: cmake on PATH)

# A marker that this build's tests passed (publishing is offered only then): removed now and written only at the end,
# after every test passed.
rm -f "$BUILD/.tests-passed"

# JUNG_PUBLIC=1: Jung as the downloads have it, without the presets kept in Content/Private (1.5.4; use another build
# folder for it: JUNG_BUILD_DIR). Without it, the owner's own Jung, with them.
PUBLIC=OFF; [[ "${JUNG_PUBLIC:-0}" == 1 ]] && PUBLIC=ON
"$CMAKE" -S "$ROOT" -B "$BUILD" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DJUNG_PUBLIC="$PUBLIC" \
  -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)"
"$CMAKE" --build "$BUILD" -j"$(sysctl -n hw.ncpu)"

echo "== Unit tests =="
"$BUILD/JungTests_artefacts/Release/JungTests" "$BUILD/test-output"
echo "== The downloads' catalog (1.7.0) =="
JUNG_TEST_CATALOG=public JUNG_TEST_CATEGORY=Catalog "$BUILD/JungTests_artefacts/Release/JungTests" "$BUILD/test-output"
# 1.7.1: the downloads' catalog with add-on packs installed (a test pack; the Jungle OG pack where it can be built), then
# a Jung opened on the same folder after the packs were removed (the Catalog suite again: nothing of them left)
PACKS="$BUILD/test-output/addon-packs"
echo "== Add-on packs (1.7.1) =="
JUNG_TEST_CATALOG=public JUNG_ADDON_DIR="$PACKS" JUNG_TEST_CATEGORY=AddOnsSetup "$BUILD/JungTests_artefacts/Release/JungTests" "$BUILD/test-output"
JUNG_TEST_CATALOG=public JUNG_TEST_ADDONS=1 JUNG_ADDON_DIR="$PACKS" JUNG_TEST_CATEGORY=AddOns "$BUILD/JungTests_artefacts/Release/JungTests" "$BUILD/test-output"
echo "== After removing them =="
JUNG_TEST_CATALOG=public JUNG_TEST_ADDONS=1 JUNG_ADDON_DIR="$PACKS" JUNG_TEST_CATEGORY=Catalog "$BUILD/JungTests_artefacts/Release/JungTests" "$BUILD/test-output"

/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$BUILD/AU/Jung.component/Contents/Info.plist" > "$BUILD/.tests-passed"
echo "Built: $BUILD/AU/Jung.component"
