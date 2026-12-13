#!/bin/bash
# Configures and builds Chop (Release) OUTSIDE Google Drive, signs the app ad-hoc, then runs the unit tests.
#
#   Tools/build.sh            (run from anywhere; finds the project from its own location)
#
# Build directory: $CHOP_BUILD_DIR, default ~/Library/Caches/NY Builds/Chop (Tools/paths.sh). Nothing temporary goes
# into Google Drive (the owner's rule): only the installer zip lands in DEV/INSTALLERS.
#
# Toolchain quirks on this Mac (same as Jung and Mug Synth): /usr/local/bin/cmake is Intel-only and xcodebuild is
# broken, so we use CMake.app with Unix Makefiles and Xcode's clang.

set -euo pipefail

source "$(dirname "$0")/paths.sh"   # ROOT, BUILD (outside Google Drive), DIST, refuse_drive
CMAKE=/Applications/CMake.app/Contents/bin/cmake
[[ -x "$CMAKE" ]] || CMAKE="$(command -v cmake)"   # (the GitHub build machines: their own CMake)

"$CMAKE" -S "$ROOT" -B "$BUILD" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)"
"$CMAKE" --build "$BUILD" -j"$(sysctl -n hw.ncpu)"

# Ad-hoc signature ("-"): no Developer ID on this Mac. Enough to run it here.
codesign --force --deep --sign - "$APP"
codesign --force --deep --sign - "$AU"

echo "== Unit tests =="
"$TESTS" "$BUILD/test-output"

echo "Built: $APP"
echo "Built: $AU"

# The owner (2026-12-02): every build also makes the installer (.pkg: the AU + the app) in DEV/INSTALLERS.
echo "== Installer =="
"$ROOT/Tools/make_installer.sh"

# Publishing is NOT done here (the owner, 2026-12-06): after a successful build Claude asks "Publish Chop <version> to
# GitHub?" and only on "Publish" pushes the tag chop-v<version>: GitHub builds and publishes it (.github/workflows/chop.yml).
