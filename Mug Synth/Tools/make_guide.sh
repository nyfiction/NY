#!/bin/bash
# Prints the Getting Started guide (docs/guide/getting-started.html) to PDF.
#
#   Tools/make_guide.sh [output.pdf]        (run after Tools/build.sh --test)
#
# The guide's pictures are real screenshots of the window that the test tool writes on every
# test run (<build>/test-output/guide/main.png, help.png), so they always match the current GUI.
# The page and its pictures are copied to <build>/guide/page, @VERSION@ is replaced with the
# version from CMakeLists.txt, and the page is printed with headless Google Chrome.
# Default output: <build>/guide/Mug Synth - Getting Started.pdf
# (Modelled on Jung's Tools/make_guide.sh.)

set -euo pipefail
. "$(dirname "$0")/paths.sh"   # ROOT, BUILD_DIR

SHOTS="$BUILD_DIR/test-output/guide"
WORK="$BUILD_DIR/guide"
OUT="${1:-$WORK/Mug Synth - Getting Started.pdf}"
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
VERSION="$(grep -m1 -E '^project\(MugSynth VERSION' "$ROOT/CMakeLists.txt" | sed -E 's/.*VERSION ([0-9.]+).*/\1/')"

[[ -x "$CHROME" ]] || { echo "error: Google Chrome is needed to print the guide to PDF" >&2; exit 1; }
for f in main.png help.png mod.png presets.png; do
    [[ -f "$SHOTS/$f" ]] || { echo "error: $SHOTS/$f not found - run Tools/build.sh --test first" >&2; exit 1; }
done

rm -rf "$WORK/page"
mkdir -p "$WORK/page/images" "$(dirname "$OUT")"
sed "s/@VERSION@/$VERSION/g" "$ROOT/docs/guide/getting-started.html" > "$WORK/page/index.html"
cp "$SHOTS"/*.png "$WORK/page/images/"

rm -f "$OUT"
"$CHROME" --headless=new --disable-gpu --no-first-run --no-default-browser-check \
    --user-data-dir="$WORK/chrome-profile" --allow-file-access-from-files \
    --no-pdf-header-footer --print-to-pdf-no-header --virtual-time-budget=5000 \
    --print-to-pdf="$OUT" "file://$WORK/page/index.html" >/dev/null 2>&1
rm -rf "$WORK/chrome-profile"

[[ -s "$OUT" ]] || { echo "error: Chrome did not write $OUT" >&2; exit 1; }
# The owner's rule (2026-12-05): the guide is at most 10 pages (a quick start, then the features in
# detail; presets only as categories). Above that the build fails: tell the owner rather than squeeze.
MAX_PAGES=10
PAGES="$(/usr/bin/python3 -c 'import re,sys; d=open(sys.argv[1],"rb").read(); print(len(re.findall(rb"/Type\s*/Page[^s]", d)))' "$OUT")"
[[ "$PAGES" -ge 1 ]] || { echo "error: could not count the guide's pages" >&2; exit 1; }
[[ "$PAGES" -le "$MAX_PAGES" ]] || { echo "error: the guide is $PAGES pages; the limit is $MAX_PAGES" >&2; exit 1; }
echo "Guide: $OUT ($PAGES pages, $(du -h "$OUT" | cut -f1))"
