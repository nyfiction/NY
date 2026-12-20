#!/bin/bash
# The release screenshot (the owner, 2026-12-06): the main window (1280 x 800 points) drawn at 2x, 2560 x 1600 pixels (2026-12-20: sharp on Retina screens in the websites' galleries), made by the app's
# own snapshot mode on demo content only (the factory preset Specta, built into a scratch data folder: none of the
# owner's files, presets or settings), with a key held and some effects on. Its text is read back (macOS Vision,
# Tools/screenshot_text.swift) and the picture is refused if it shows a path, an address, a recording or folder name,
# or the owner's name, or if the demo preset isn't there.
#
#   Tools/make_screenshot.sh [out.png]      (after Tools/build.sh; default <build>/release-shot/screenshot.png)
#
# Prints the PNG's path; fails (exit 1, nothing printed) if no usable picture was made.
# Used by the GitHub build (.github/workflows/chop.yml, then Tools/ci_publish.sh); run it here to preview the picture.
set -euo pipefail

source "$(dirname "$0")/paths.sh"   # ROOT, BUILD (outside Google Drive), DIST, refuse_drive
SHOTDIR="$BUILD/release-shot"
PNG="${1:-$SHOTDIR/screenshot.png}"
app="$APP/Contents/MacOS/Chop"
reader="$BUILD/screenshot_text"

[[ -x "$app" && -x "$TOOL" ]] || { echo "screenshot: no built app (Tools/build.sh first)" >&2; exit 1; }
rm -rf "$SHOTDIR/data"
mkdir -p "$SHOTDIR/data" "$(dirname "$PNG")"
rm -f "$PNG"
CHOP_DATA_DIR="$SHOTDIR/data" "$TOOL" factory-presets "$ROOT/Content/Factory Presets" "$SHOTDIR/data/Factory Presets" >/dev/null
demo="$SHOTDIR/data/Factory Presets/Specta/Specta Multi.wav"
[[ -f "$demo" ]] || { echo "screenshot: the demo preset wasn't built" >&2; exit 1; }
CHOP_DATA_DIR="$SHOTDIR/data" perl -e 'alarm 90; exec @ARGV' "$app" --snapshot "$demo" "$PNG" 2 --instrument bass \
    --fx "0.25,0.2,0.3,0,0.5" --play "40:0.45" --scale 2 >/dev/null 2>&1 || true
[[ -s "$PNG" ]] || { echo "screenshot: not made" >&2; exit 1; }
[[ "$(sips -g pixelWidth -g pixelHeight "$PNG" | awk '/pixel/ {print $2}' | tr '\n' x)" == "2560x1600x" ]] \
    || { echo "screenshot: not 2560 x 1600" >&2; rm -f "$PNG"; exit 1; }
if [[ ! -x "$reader" || "$ROOT/Tools/screenshot_text.swift" -nt "$reader" ]]; then
    xcrun swiftc -O "$ROOT/Tools/screenshot_text.swift" -o "$reader" 2>/dev/null \
        || { echo "screenshot: can't build the text check" >&2; rm -f "$PNG"; exit 1; }
fi
text="$("$reader" "$PNG")" || { echo "screenshot: the text check failed" >&2; rm -f "$PNG"; exit 1; }
grep -q "Specta" <<< "$text" || { echo "screenshot: the demo preset isn't shown" >&2; rm -f "$PNG"; exit 1; }
# (2.8.0: "Recording" only with a number after it - a take's name; the window's RECORDING strip is not private)
if grep -Eiq '(/Users|~/|@|Downloads|Desktop|Documents|Library|Google ?Drive|My Drive|CloudStorage|Nir|niryaniv|Recording [0-9]|Original|Rec [0-9]|Chop [0-9]|Sample ?Cut [0-9])' <<< "$text" \
   || grep -Ei '\.(wav|aif|aiff|flac|png|jpg)' <<< "$text" | grep -vq '^Specta Multi\.wav'; then
    echo "screenshot: it shows something private: not used" >&2; rm -f "$PNG"; exit 1
fi
echo "$PNG"
