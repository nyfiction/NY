#!/bin/bash
# Checks that the installed Ox accepts every main / sidechain layout a host uses (mono and stereo; the sidechain off,
# mono or stereo). makeasound's AU adapter once got this wrong (a mono sidechain refused: Ox then showed no parameters
# in Logic; fixed in makeasound f9af0a8, before which Ox built a fixed copy). Run after Tools/install_local.sh; validate.sh
# runs it too. The checker is compiled into the build folder.
set -euo pipefail
. "$(dirname "$0")/paths.sh"
check_build_dir
mkdir -p "$BUILD_DIR"
CHECKER="$BUILD_DIR/check_au_buses"
if [[ ! -x "$CHECKER" || "$ROOT/Tools/check_au_buses.swift" -nt "$CHECKER" ]]; then
    swiftc -O "$ROOT/Tools/check_au_buses.swift" -o "$CHECKER" 2>/dev/null
fi
"$CHECKER" aufx "${1:-Oxst}" NYsy
