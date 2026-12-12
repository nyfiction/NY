#!/bin/bash
# Builds and runs SamplePlay's own tests (outside Google Drive: ~/Builds/SamplePlay, or $SAMPLEPLAY_BUILD_DIR).
# JUCE 9.0.6: $SAMPLEPLAY_JUCE_DIR, else a dependent's copy (Chop's, then Jung's). SampleCore: next to it in
# DEV/Libs. Must end with "ALL TESTS PASSED".
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
dev="$(cd "$here/../.." && pwd)"
juce="${SAMPLEPLAY_JUCE_DIR:-}"
for j in "$dev/Chop/JUCE" "$dev/Sample Cutter/JUCE" "$dev/Jung/JUCE"; do
    if [ -z "$juce" ] && [ -f "$j/CMakeLists.txt" ]; then juce="$j"; fi
done
if [ -z "$juce" ]; then echo "No JUCE found: set SAMPLEPLAY_JUCE_DIR" >&2; exit 1; fi
core="$dev/Libs/SampleCore"
build="${SAMPLEPLAY_BUILD_DIR:-$HOME/Builds/SamplePlay}"
CMAKE=/Applications/CMake.app/Contents/bin/cmake
"$CMAKE" -S "$here" -B "$build" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DSAMPLEPLAY_JUCE_DIR="$juce" \
  -DSAMPLEPLAY_SAMPLECORE_DIR="$core" -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)" > /dev/null
"$CMAKE" --build "$build" -j"$(sysctl -n hw.ncpu)" --target SamplePlayTests
"$build/SamplePlayTests_artefacts/Release/SamplePlayTests" "$build/test-output"
