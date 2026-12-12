#!/bin/bash
# Writes "Credits and Licenses.txt" (2.0.1): docs/credits.txt (who made Chop, what it is built with), then the licence
# of every outside library built into it, taken from the source folders this build used (its CMakeCache).
# Usage: Tools/make_credits.sh <out.txt>      (make_installer.sh puts it in the zip)
set -euo pipefail
source "$(cd "$(dirname "$0")" && pwd)/paths.sh"
OUT="${1:?usage: make_credits.sh <out.txt>}"
CACHE="$BUILD/CMakeCache.txt"
[[ -f "$CACHE" ]] || { echo "make_credits: no build (run Tools/build.sh)" >&2; exit 1; }
dir_of () { grep -E "^($1):(STATIC|INTERNAL)=" "$CACHE" | head -1 | cut -d= -f2-; }
LIBS="$(cd "$ROOT/../Libs" && pwd)"

# name | source folder | licence file in it
ENTRIES=(
    "MakeASound (Eyal Amir)|$(dir_of MakeASound_SOURCE_DIR)|LICENSE"
    "eacp (Eyal Amir)|$(dir_of 'eacp_SOURCE_DIR|CPM_PACKAGE_eacp_SOURCE_DIR')|LICENSE"
    "EA Data Structures (Eyal Amir)|$(dir_of DataStructures_SOURCE_DIR)|LICENSE"
    "esimd (Eyal Amir)|$(dir_of ESIMD_SOURCE_DIR)|LICENSE"
    "miro (Eyal Amir)|$(dir_of Miro_SOURCE_DIR)|LICENSE.txt"
    "resembed (Eyal Amir)|$(dir_of ResEmbed_SOURCE_DIR)|LICENSE.txt"
    "miniaudio (David Reid)|$(dir_of CPM_PACKAGE_miniaudio_SOURCE_DIR)|LICENSE"
    "Signalsmith Stretch (Signalsmith Audio)|$LIBS/signalsmith/stretch|LICENSE.txt"
    "Signalsmith Linear (Signalsmith Audio)|$LIBS/signalsmith/linear|LICENSE.txt"
    "AudioUnitSDK (Apple)|$(dir_of CPM_PACKAGE_AudioUnitSDK_SOURCE_DIR)|LICENSE.txt"
)

{
    echo "Chop $(sed -n 's/^project(Chop VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
    echo "=========="
    echo
    cat "$ROOT/docs/credits.txt"
    echo
    echo "The licences of the libraries built into Chop follow."
    for e in "${ENTRIES[@]}"; do
        IFS='|' read -r name dir file <<< "$e"
        [[ -n "$dir" && -f "$dir/$file" ]] || { echo "make_credits: no licence for $name ($dir/$file)" >&2; exit 1; }
        echo
        echo
        echo "--- $name ---"
        echo
        cat "$dir/$file"
    done
} > "$OUT"
echo "make_credits: $OUT"
