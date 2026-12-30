#!/bin/bash
# Bakes the window's metal (Skin/drums.jpg, bass.jpg, groove.jpg) with NY's WornMetal tool, look "steel". Run it when a
# section, a strip or a label of the window moves, then build again. Builds need only the .jpg files, never this script.
# Needs Libs/WornMetal and a Python with numpy, scipy and pillow (JUNG_SKIN_PYTHON, default ~/.venvs/audio/bin/python).
set -euo pipefail
source "$(dirname "$0")/../Tools/paths.sh"
PY="${JUNG_SKIN_PYTHON:-$HOME/.venvs/audio/bin/python}"
TOOL="$JUNG_ROOT/../Libs/WornMetal/make_face.py"
WORK="$JUNG_BUILD/skin"; mkdir -p "$WORK"
"$JUNG_BUILD/JungShot_artefacts/Release/JungShot" "$WORK" 0 --mattes
"$PY" -I "$JUNG_ROOT/Skin/panels.py" "$WORK"
for layout in ${1:-drums bass groove jungbass}; do   # (one layout: name it)
    "$PY" -I "$TOOL" face "$WORK/$layout.json" steel "$WORK/out"
    cp "$WORK/out/$layout-background.jpg" "$JUNG_ROOT/Skin/$layout.jpg"
done
ls -l "$JUNG_ROOT"/Skin/*.jpg
