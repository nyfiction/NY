#!/bin/bash
# Builds and runs ToneCore's own tests (outside Google Drive: ~/Builds/ToneCore, or $TONECORE_BUILD_DIR).
# JUCE 9.0.6: $TONECORE_JUCE_DIR, else a dependent's copy next to DEV/Libs (Jung's, then Chop's). SampleCore: ../SampleCore.
# Must end with "ALL TESTS PASSED".
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
dev="$(cd "$here/../.." && pwd)"
juce="${TONECORE_JUCE_DIR:-}"
for j in "$dev/Jung/JUCE" "$dev/Chop/JUCE" "$dev/ToneDoctor/JUCE"; do
    if [ -z "$juce" ] && [ -f "$j/CMakeLists.txt" ]; then juce="$j"; fi
done
if [ -z "$juce" ]; then echo "No JUCE found: set TONECORE_JUCE_DIR" >&2; exit 1; fi
build="${TONECORE_BUILD_DIR:-$HOME/Builds/ToneCore}"
CMAKE=/Applications/CMake.app/Contents/bin/cmake
"$CMAKE" -S "$here" -B "$build" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DTONECORE_JUCE_DIR="$juce" \
  -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)" > /dev/null
"$CMAKE" --build "$build" -j"$(sysctl -n hw.ncpu)" --target ToneCoreTests
"$build/ToneCoreTests_artefacts/Release/ToneCoreTests" "$build/test-output"
