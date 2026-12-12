#!/bin/bash
# Prints the Getting Started guide (docs/guide/getting-started.html) to PDF (as Jung's and Mug Synth's).
#
#   Tools/make_guide.sh [output.pdf]        (after Tools/build.sh; make_installer.sh runs it for every installer)
#
# The pictures are real snapshots of the built app's window, taken now: the factory presets (built from
# Content/Factory Presets into a scratch data folder, CHOP_DATA_DIR, so your own presets and settings are never
# touched) opened with keys held, the Write sheet and the Record panel. So they always match the current GUI.
# The Record panel listens to the default audio input for a moment; if that isn't possible (no input, no permission)
# within 30 s, the guide is made without its picture. @VERSION@ becomes the version from CMakeLists.txt; the page is
# printed with headless Google Chrome. It fails if the PDF is over 15 pages (the owner's rule).
# Default output: <build>/guide/Chop - Getting Started.pdf

set -euo pipefail

source "$(dirname "$0")/paths.sh"   # ROOT, BUILD (outside Google Drive), DIST, refuse_drive
WORK="$BUILD/guide"
OUT="${1:-$WORK/Chop - Getting Started.pdf}"
APP="$APP/Contents/MacOS/Chop"
TOOL="$TOOL"
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
VERSION="$(grep -m1 -E '^project\(Chop VERSION' "$ROOT/CMakeLists.txt" | sed -E 's/.*VERSION ([0-9.]+).*/\1/')"

[[ -x "$CHROME" ]] || { echo "error: Google Chrome is needed to print the guide to PDF" >&2; exit 1; }
[[ -x "$APP" && -x "$TOOL" ]] || { echo "error: build Chop first (Tools/build.sh)" >&2; exit 1; }

rm -rf "$WORK/page" "$WORK/data"
refuse_drive "$OUT" "the guide PDF" || exit 1
mkdir -p "$WORK/page/images" "$WORK/data" "$(dirname "$OUT")"
export CHOP_DATA_DIR="$WORK/data"
F="$WORK/data/Factory Presets"
"$TOOL" factory-presets "$ROOT/Content/Factory Presets" "$F" >/dev/null
VOICE="$F/Nir Voice/Nir Voice Multi.wav"
BASS="$F/Spector/Spector Multi.wav"
[[ -f "$VOICE" && -f "$BASS" ]] || { echo "error: the factory presets Nir Voice / Spector were not built" >&2; exit 1; }

I="$WORK/page/images"
shot() { perl -e 'alarm 60; exec @ARGV' "$APP" "$@" >/dev/null 2>&1; }
shot --snapshot - "$I/empty.png"
shot --snapshot "$VOICE" "$I/main.png" 3 --fx "0.35,0,0.2,0" --play "60:0.05,64:0.45,67:0.8"
shot --snapshot "$BASS" "$I/bass.png" 2 --instrument bass --play "40:0.7"
shot --snapshot "$VOICE" "$I/env.png" 2 --envelope --fx "0.4,0.3,0.3,0.25,0.35" --play "60:0.3" --sheet
mv "$I/env-sheet.png" "$I/sheet.png"
for f in empty main bass env sheet; do
    [[ -s "$I/$f.png" ]] || { echo "error: the snapshot $f.png was not made" >&2; exit 1; }
done
# The Record panel: listening to the default input (nothing is recorded). Its "Saves as" shows this folder.
REC="/Users/Shared/Recordings"
MADE_REC=0; [[ -d "$REC" ]] || { mkdir -p "$REC" 2>/dev/null && MADE_REC=1 || REC="$WORK/Recordings"; mkdir -p "$REC"; }
perl -e 'alarm 30; exec @ARGV' "$APP" --record-panel "$I/record.png" --folder "$REC" --listen 1.5 >/dev/null 2>&1 || true
[[ "$MADE_REC" == 1 ]] && rmdir "$REC" 2>/dev/null || true

if [[ -s "$I/record.png" ]]; then
    sed "s/@VERSION@/$VERSION/g" "$ROOT/docs/guide/getting-started.html" > "$WORK/page/index.html"
else
    echo "note: no Record panel picture (no audio input?); the guide is made without it" >&2
    sed "s/@VERSION@/$VERSION/g" "$ROOT/docs/guide/getting-started.html" \
        | perl -0pe 's/<!--RECORD-SHOT-->.*?<!--\/RECORD-SHOT-->\n//s; s/<!--NO-RECORD-SHOT (.*?) NO-RECORD-SHOT-->/$1/s' \
        > "$WORK/page/index.html"
fi

rm -f "$OUT"
"$CHROME" --headless=new --disable-gpu --no-first-run --no-default-browser-check \
    --user-data-dir="$WORK/chrome-profile" --allow-file-access-from-files \
    --no-pdf-header-footer --print-to-pdf-no-header --virtual-time-budget=5000 \
    --print-to-pdf="$OUT" "file://$WORK/page/index.html" >/dev/null 2>&1
rm -rf "$WORK/chrome-profile"

[[ -s "$OUT" ]] || { echo "error: Chrome did not write $OUT" >&2; exit 1; }
# The owner's rule (2026-12-05, as Jung's): the guide is at most 15 pages.
MAX_PAGES=15
PAGES="$(/usr/bin/python3 -c 'import re,sys; d=open(sys.argv[1],"rb").read(); print(len(re.findall(rb"/Type\s*/Page[^s]", d)))' "$OUT")"
[[ "$PAGES" -ge 1 ]] || { echo "error: could not count the guide's pages" >&2; exit 1; }
[[ "$PAGES" -le "$MAX_PAGES" ]] || { echo "error: the guide is $PAGES pages; the limit is $MAX_PAGES" >&2; exit 1; }
echo "Guide: $OUT ($PAGES pages, $(du -h "$OUT" | cut -f1))"
