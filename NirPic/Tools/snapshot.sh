#!/bin/bash
# Takes the demo-only screenshot of the main window (the app's snapshot mode) and checks it,
# without publishing anything. Output defaults to the build folder, never Google Drive.
#   Tools/snapshot.sh [out.png]        default: ~/Library/Caches/NY Builds/NirPic/screenshot.png
# (Tools/publish_release.sh takes its own fresh one when publishing.) Needs a built app.
set -euo pipefail
. "$(dirname "$0")/paths.sh"

OUT="${1:-$BUILD_DIR/screenshot.png}"
case "$OUT" in /*) ;; *) OUT="$BUILD_DIR/$OUT" ;; esac       # relative → build folder, not cwd
refuse_drive "$OUT" "the screenshot"
[[ -x "$APP/Contents/MacOS/NirPic" ]] || { echo "error: build the app first (Tools/build.sh)" >&2; exit 1; }
mkdir -p "$(dirname "$OUT")"
rm -f "$OUT"
NIRPIC_SNAPSHOT="$OUT" "$APP/Contents/MacOS/NirPic" -ApplePersistenceIgnoreState YES >/dev/null 2>&1 || true
[[ -s "$OUT" ]] || { echo "error: the snapshot wasn't made" >&2; exit 1; }
swift "$ROOT/Tools/check_screenshot.swift" "$OUT"
echo "Screenshot: $OUT"
