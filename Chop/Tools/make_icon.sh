#!/bin/bash
# Redraws Resources/AppIcon.png with the app's own drawing code (Main.cpp, drawIcon), then rebuild (Tools/build.sh).
# Needs a built app (Tools/build.sh) first.
set -euo pipefail
source "$(dirname "$0")/paths.sh"   # ROOT, BUILD (outside Google Drive), DIST, refuse_drive
"$APP/Contents/MacOS/Chop" --icon "$ROOT/Resources/AppIcon.png"
echo "Wrote $ROOT/Resources/AppIcon.png"
