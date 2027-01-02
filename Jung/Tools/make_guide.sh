#!/bin/bash
# Prints the Getting Started guide (docs/guide/getting-started.html) to PDF.
#
#   Tools/make_guide.sh [output.pdf]        (run after Tools/build.sh)
#
# The guide's pictures are real screenshots of the window that the tests write on every build
# (GuideScreenshotTests -> <build>/test-output/guide/*.png), so they always match the current GUI.
# The page and its pictures are copied to <build>/guide/ and printed with headless Google Chrome.
# Default output: <build>/guide/Jung - Getting Started.pdf

set -euo pipefail

source "$(dirname "$0")/paths.sh"   # JUNG_ROOT, JUNG_BUILD (~/Library/Caches/NY Builds/Jung, never in Drive), jung_guard_temp
ROOT="$JUNG_ROOT"
BUILD="$JUNG_BUILD"
SHOTS="$BUILD/test-output/guide"
WORK="$BUILD/guide"
OUT="${1:-$WORK/Jung - Getting Started.pdf}"
jung_guard_temp "$OUT" "the guide PDF"   # the installer puts its copy in the zip; the PDF itself is regenerable
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"

[[ -x "$CHROME" ]] || { echo "error: Google Chrome is needed to print the guide to PDF" >&2; exit 1; }
for f in main.png groove_editor.png preset_keys.png bass.png sample_zones_bass.png sample_zones_drum.png sounds.png import_samples.png notes.png jungbass.png; do
    [[ -f "$SHOTS/$f" ]] || { echo "error: $SHOTS/$f not found - run Tools/build.sh first" >&2; exit 1; }
done

rm -rf "$WORK/page"
mkdir -p "$WORK/page/images" "$(dirname "$OUT")"
# The pictures go in as JPEG (1.4.0): the window's metal makes PNGs, and so the PDF, about four times larger.
sed 's#\(images/[a-z_]*\)\.png#\1.jpg#g' "$ROOT/docs/guide/getting-started.html" > "$WORK/page/index.html"
# 1.7.0: the guide describes the downloads' ten presets (the owner's own build has more; its guide says the same)
for f in "$SHOTS"/*.png; do
    sips -s format jpeg -s formatOptions 88 "$f" --out "$WORK/page/images/$(basename "${f%.png}").jpg" >/dev/null
done

rm -f "$OUT"
"$CHROME" --headless=new --disable-gpu --no-first-run --no-default-browser-check \
    --user-data-dir="$WORK/chrome-profile" --allow-file-access-from-files \
    --no-pdf-header-footer --print-to-pdf-no-header --virtual-time-budget=5000 \
    --print-to-pdf="$OUT" "file://$WORK/page/index.html" >/dev/null 2>&1
rm -rf "$WORK/chrome-profile"

[[ -s "$OUT" ]] || { echo "error: Chrome did not write $OUT" >&2; exit 1; }
# The owner's rule (2026-12-05): the guide is at most 15 pages.
MAX_PAGES=15
PAGES="$(/usr/bin/python3 -c 'import re,sys; d=open(sys.argv[1],"rb").read(); print(len(re.findall(rb"/Type\s*/Page[^s]", d)))' "$OUT")"
[[ "$PAGES" -ge 1 ]] || { echo "error: could not count the guide's pages" >&2; exit 1; }
[[ "$PAGES" -le "$MAX_PAGES" ]] || { echo "error: the guide is $PAGES pages; the limit is $MAX_PAGES" >&2; exit 1; }
echo "Guide: $OUT ($PAGES pages, $(du -h "$OUT" | cut -f1))"
