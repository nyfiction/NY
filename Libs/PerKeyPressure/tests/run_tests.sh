#!/bin/bash
# Builds and runs the library's tests. No dependencies beyond Xcode's clang.
# The binary goes to a temp folder (not into Google Drive).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/perkey-tests"
mkdir -p "$out"
xcrun clang++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror "$here/PerKeyPressureTests.cpp" -o "$out/PerKeyPressureTests"
"$out/PerKeyPressureTests"
