#!/bin/bash
# Prints the Getting Started guide (docs/guide/getting-started.html) to PDF. (Modelled on Mug Synth's make_guide.sh.)
#
#   Tools/make_guide.sh [output.pdf]          (run after Tools/build.sh, which runs the tests)
#   Tools/make_guide.sh --lite [output.pdf]   OxLite's guide (docs/guide/oxlite-getting-started.html; pictures
#                                              panel-lite.png -> main, panel-lite-presets.png -> presets)
#
# The guide's pictures are the panel pictures the tests write on every run (<build>/test-output/panel.png,
# panel-quick.png, panel-presets.png), so they always match the current panel. The page and its pictures are copied
# to <build>/guide/page as images/main.png, quick.png, presets.png, @VERSION@ is replaced with the version from
# CMakeLists.txt, and the page is printed with headless Google Chrome.
# Default output: <build>/guide/Ox - Getting Started.pdf

set -euo pipefail
. "$(dirname "$0")/paths.sh"   # ROOT, BUILD_DIR
check_build_dir

SHOTS="$BUILD_DIR/test-output"
WORK="$BUILD_DIR/guide"
LITE=0
if [[ "${1:-}" == "--lite" ]]; then LITE=1; shift; fi
if (( LITE )); then
    PAGE="$ROOT/docs/guide/oxlite-getting-started.html"
    PICTURES=("panel-lite.png:main.png" "panel-lite-presets.png:presets.png" "panel-lite-polarity-dialog.png:polarity.png")
    OUT="${1:-$WORK/OxLite - Getting Started.pdf}"
else
    PAGE="$ROOT/docs/guide/getting-started.html"
    PICTURES=("panel.png:main.png" "panel-quick.png:quick.png" "panel-presets.png:presets.png" "panel-polarity-dialog.png:polarity.png")
    OUT="${1:-$WORK/Ox - Getting Started.pdf}"
fi
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
VERSION="$(sed -n 's/^project(Ox VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"

[[ -x "$CHROME" ]] || { echo "error: Google Chrome is needed to print the guide to PDF" >&2; exit 1; }
for pair in "${PICTURES[@]}"; do
    f="${pair%%:*}"
    [[ -f "$SHOTS/$f" ]] || { echo "error: $SHOTS/$f not found - run Tools/build.sh first" >&2; exit 1; }
done

rm -rf "$WORK/page"
mkdir -p "$WORK/page/images" "$(dirname "$OUT")"
sed -e "s/@VERSION@/$VERSION/g" -e 's#\(images/[a-z]*\)\.png#\1.jpg#g' "$PAGE" > "$WORK/page/index.html"
# (0.16.0: as JPEG, the panel's metal makes PNGs five times the size)
for pair in "${PICTURES[@]}"; do
    name="${pair##*:}"
    sips -s format jpeg -s formatOptions 88 "$SHOTS/${pair%%:*}" --out "$WORK/page/images/${name%.png}.jpg" > /dev/null
done

rm -f "$OUT"
"$CHROME" --headless=new --disable-gpu --no-first-run --no-default-browser-check \
    --user-data-dir="$WORK/chrome-profile" --allow-file-access-from-files \
    --no-pdf-header-footer --print-to-pdf-no-header --virtual-time-budget=5000 \
    --print-to-pdf="$OUT" "file://$WORK/page/index.html" >/dev/null 2>&1
rm -rf "$WORK/chrome-profile"

[[ -s "$OUT" ]] || { echo "error: Chrome did not write $OUT" >&2; exit 1; }
# At most 10 pages (as Mug's guide): a quick start, then the features; presets only as categories. Above that the
# build fails: tell the owner rather than squeeze.
MAX_PAGES=10
PAGES="$(/usr/bin/python3 -c 'import re,sys; d=open(sys.argv[1],"rb").read(); print(len(re.findall(rb"/Type\s*/Page[^s]", d)))' "$OUT")"
[[ "$PAGES" -ge 1 ]] || { echo "error: could not count the guide's pages" >&2; exit 1; }
[[ "$PAGES" -le "$MAX_PAGES" ]] || { echo "error: the guide is $PAGES pages; the limit is $MAX_PAGES" >&2; exit 1; }
echo "Guide: $OUT ($PAGES pages, $(du -h "$OUT" | cut -f1))"
