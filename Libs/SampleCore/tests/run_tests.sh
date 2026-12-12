#!/bin/bash
# Builds and runs SampleCore's own tests (outside Google Drive: ~/Builds/SampleCore, or $SAMPLECORE_BUILD_DIR).
# JUCE 9.0.6: $SAMPLECORE_JUCE_DIR, else a dependent's copy next to DEV/Libs (Chop's, then Jung's).
# Must end with "ALL TESTS PASSED". Tests write their files (tones.wav, a zone file) to the build's test-output.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
dev="$(cd "$here/../.." && pwd)"
juce="${SAMPLECORE_JUCE_DIR:-}"
for j in "$dev/Chop/JUCE" "$dev/Sample Cutter/JUCE" "$dev/Jung/JUCE"; do
    if [ -z "$juce" ] && [ -f "$j/CMakeLists.txt" ]; then juce="$j"; fi
done
if [ -z "$juce" ]; then echo "No JUCE found: set SAMPLECORE_JUCE_DIR" >&2; exit 1; fi
build="${SAMPLECORE_BUILD_DIR:-$HOME/Builds/SampleCore}"
# 2.0.0: miniaudio's header (for comparing the plain FLAC reading with JUCE's): $SAMPLECORE_MINIAUDIO_DIR, else the
# copy makeasound's builds keep in ~/Library/Caches/NY Builds/makeasound/cpm. Without one, the FLAC comparison is skipped.
miniaudio="${SAMPLECORE_MINIAUDIO_DIR:-}"
if [ -z "$miniaudio" ]; then
    for m in "$HOME/Library/Caches/NY Builds/makeasound/cpm/miniaudio/"*/miniaudio.h; do
        [ -f "$m" ] && miniaudio="$(dirname "$m")" && break
    done
fi
CMAKE=/Applications/CMake.app/Contents/bin/cmake
"$CMAKE" -S "$here" -B "$build" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DSAMPLECORE_JUCE_DIR="$juce" -DSAMPLECORE_MINIAUDIO_DIR="$miniaudio" \
  -DCMAKE_C_COMPILER="$(xcrun -f clang)" -DCMAKE_CXX_COMPILER="$(xcrun -f clang++)" > /dev/null
"$CMAKE" --build "$build" -j"$(sysctl -n hw.ncpu)" --target SampleCoreTests SampleCoreNoJuce
"$build/SampleCoreNoJuce" "$build/test-output"
"$build/SampleCoreTests_artefacts/Release/SampleCoreTests" "$build/test-output"
