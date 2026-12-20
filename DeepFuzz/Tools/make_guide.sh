#!/bin/bash
# Prints the Getting Started guide (docs/guide/getting-started.html) to PDF. (Modelled on Ox's make_guide.sh.)
#
#   Tools/make_guide.sh [output.pdf]          (run after Tools/build.sh, which runs the tests)
#
# The guide's pictures are the panel pictures the tests write on every run (<build>/test-output/panel-notes.png,
# panel-presets-guide.png, panel-bend.png, panel-two.png), so they always match the current panel. The page and its pictures are
# copied to <build>/guide/page as images/main.png, presets.png, bend.png, two.png, @VERSION@ is replaced with the version from
# CMakeLists.txt, and the page is printed with headless Google Chrome.
# Default output: <build>/guide/DeepFuzz - Getting Started.pdf

set -euo pipefail
. "$(dirname "$0")/paths.sh"   # ROOT, BUILD_DIR
check_build_dir

SHOTS="$BUILD_DIR/test-output"
WORK="$BUILD_DIR/guide"
PAGE="$ROOT/docs/guide/getting-started.html"
PICTURES=("panel-notes.png:main.png" "panel-presets-guide.png:presets.png" "panel-bend.png:bend.png" "panel-two.png:two.png")
OUT="${1:-$WORK/DeepFuzz - Getting Started.pdf}"
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
VERSION="$(sed -n 's/^project(DeepFuzz VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"

[[ -x "$CHROME" ]] || { echo "error: Google Chrome is needed to print the guide to PDF" >&2; exit 1; }
for pair in "${PICTURES[@]}"; do
    f="${pair%%:*}"
    [[ -f "$SHOTS/$f" ]] || { echo "error: $SHOTS/$f not found - run Tools/build.sh first" >&2; exit 1; }
done

rm -rf "$WORK/page"
mkdir -p "$WORK/page/images" "$(dirname "$OUT")"
sed "s/@VERSION@/$VERSION/g" "$PAGE" > "$WORK/page/index.html"
for pair in "${PICTURES[@]}"; do cp "$SHOTS/${pair%%:*}" "$WORK/page/images/${pair##*:}"; done
cp "$ROOT/docs/icon/deepfuzz-icon.png" "$WORK/page/images/icon.png"   # (the icon in the title)

rm -f "$OUT"
"$CHROME" --headless=new --disable-gpu --no-first-run --no-default-browser-check \
    --user-data-dir="$WORK/chrome-profile" --allow-file-access-from-files \
    --no-pdf-header-footer --print-to-pdf-no-header --virtual-time-budget=5000 \
    --print-to-pdf="$OUT" "file://$WORK/page/index.html" >/dev/null 2>&1
rm -rf "$WORK/chrome-profile"

[[ -s "$OUT" ]] || { echo "error: Chrome did not write $OUT" >&2; exit 1; }
# At most 10 pages (as Ox's and Mug's guides). Above that the build fails: tell the owner rather than squeeze.
MAX_PAGES=10
PAGES="$(/usr/bin/python3 -c 'import re,sys; d=open(sys.argv[1],"rb").read(); print(len(re.findall(rb"/Type\s*/Page[^s]", d)))' "$OUT")"
[[ "$PAGES" -ge 1 ]] || { echo "error: could not count the guide's pages" >&2; exit 1; }
[[ "$PAGES" -le "$MAX_PAGES" ]] || { echo "error: the guide is $PAGES pages; the limit is $MAX_PAGES" >&2; exit 1; }
echo "Guide: $OUT ($PAGES pages, $(du -h "$OUT" | cut -f1))"
