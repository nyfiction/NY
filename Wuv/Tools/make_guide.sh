#!/bin/bash
# Prints the Getting Started guide (docs/guide/getting-started.html) to PDF (as Mug Synth's and Jung's, 2026-12-07).
#
#   Tools/make_guide.sh [output.pdf]        (Tools/build.sh makes the pictures first; make_installer.sh runs this)
#
# The guide's pictures are real screenshots of Wuv that every full build takes of the tests' demo music, with no
# device names (<build>/test-output/guide/main.png, chain.png, effect.png, loudness.png), so they always match the
# current app. The page and its pictures are copied to <build>/guide/page, @VERSION@ is replaced with the version from
# CMakeLists.txt, and the page is printed with headless Google Chrome. Everything temporary stays in the build folder.
# Default output: <build>/guide/Wuv - Getting Started.pdf
set -euo pipefail
. "$(dirname "$0")/paths.sh"

SHOTS="$WUV_TEST_OUTPUT/guide"
WORK="$WUV_BUILD_DIR/guide"
OUT="${1:-$WORK/Wuv - Getting Started.pdf}"
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
VERSION="$(sed -n 's/^project(Wuv VERSION \([0-9.]*\).*/\1/p' "$WUV_ROOT/CMakeLists.txt")"
wuv_refuse_drive "$WORK"

[[ -x "$CHROME" ]] || { echo "error: Google Chrome is needed to print the guide to PDF" >&2; exit 1; }
for f in main chain effect loudness; do
    [[ -f "$SHOTS/$f.png" ]] || { echo "error: $SHOTS/$f.png not found - run Tools/build.sh first" >&2; exit 1; }
done

rm -rf "$WORK/page"
mkdir -p "$WORK/page/images" "$(dirname "$OUT")"
sed "s/@VERSION@/$VERSION/g" "$WUV_ROOT/docs/guide/getting-started.html" > "$WORK/page/index.html"
for f in main chain effect loudness; do cp "$SHOTS/$f.png" "$WORK/page/images/"; done

rm -f "$OUT"
"$CHROME" --headless=new --disable-gpu --no-first-run --no-default-browser-check \
    --user-data-dir="$WORK/chrome-profile" --allow-file-access-from-files \
    --no-pdf-header-footer --print-to-pdf-no-header --virtual-time-budget=5000 \
    --print-to-pdf="$OUT" "file://$WORK/page/index.html" >/dev/null 2>&1
rm -rf "$WORK/chrome-profile"

[[ -s "$OUT" ]] || { echo "error: Chrome did not write $OUT" >&2; exit 1; }
# At most 10 pages, as Mug Synth's and Jung's: a quick start, then the features. Above that the build fails: tell
# the owner rather than squeeze.
MAX_PAGES=10
PAGES="$(/usr/bin/python3 -c 'import re,sys; d=open(sys.argv[1],"rb").read(); print(len(re.findall(rb"/Type\s*/Page[^s]", d)))' "$OUT")"
[[ "$PAGES" -ge 1 ]] || { echo "error: could not count the guide's pages" >&2; exit 1; }
[[ "$PAGES" -le "$MAX_PAGES" ]] || { echo "error: the guide is $PAGES pages; the limit is $MAX_PAGES" >&2; exit 1; }
echo "Guide: $OUT ($PAGES pages, $(du -h "$OUT" | cut -f1))"
