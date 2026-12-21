#!/bin/bash
# Prints the Getting Started guide (docs/guide/getting-started.html) to PDF, as Wuv's, Chop's and Mug Synth's.
#
#   Tools/make_guide.sh [output.pdf]        (after Tools/build.sh; make_installer.sh runs this)
#
# The pictures are real snapshots of the built Wuvi (its --snapshot mode: a demo project of test patterns and test
# tones, no device names, no permissions needed), taken now, so they always match the app:
#   main.png (the window, a title on the shot), layer.png (a layer's dialog), text.png (writing a title),
#   look.png (the Look panel), gallery.png (the Gallery), newshot.png (the New shot dialog), mixer.png (the big
#   mixer), stream.png (the Live stream dialog).
# main.png is also the release screenshot (screenshot.png next to the guide's page). The page and pictures go to
# <build>/guide/page, @VERSION@ is replaced, and headless Google Chrome prints it. Nothing temporary goes into Drive.
# Default output: <build>/guide/Wuvi - Getting Started.pdf
set -euo pipefail
source "$(dirname "$0")/paths.sh"

WORK="$WUVI_GUIDE_WORK"
OUT="${1:-$WORK/Wuvi - Getting Started.pdf}"
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
wuvi_refuse_drive "$WORK"
[[ -x "$CHROME" ]] || { echo "error: Google Chrome is needed to print the guide to PDF" >&2; exit 1; }
[[ -d "$WUVI_APP" ]] || { echo "error: no built app: run Tools/build.sh first" >&2; exit 1; }

rm -rf "$WORK/page"
mkdir -p "$WORK/page/images" "$(dirname "$OUT")"
snap()   # name, flags...
{
    local name="$1"; shift
    # the demo shows the sample pictures in docs/samples (not the test bars)
    "$WUVI_APP/Contents/MacOS/Wuvi" --snapshot "$WORK/page/images/$name.png" --size 1440x900 \
        --samples "$WUVI_ROOT/docs/samples" "$@" >/dev/null 2>&1 || true
    [[ -s "$WORK/page/images/$name.png" ]] || { echo "error: the $name snapshot was not written" >&2; exit 1; }
}
snap main --text --look natural
snap layer --layer
snap text --edit-text --text-bg
snap look --look orangeTeal
# (the Look panel alone: the bottom bar's right end, at 2x - LookPanel::width 440 pt, the bottom bar 210 pt)
/usr/bin/sips -c 448 906 --cropOffset 1340 1946 "$WORK/page/images/look.png" --out "$WORK/page/images/look.png" >/dev/null || exit 1
snap gallery --gallery
snap mixer --big-mixer
snap newshot --shot-dialog
snap stream --stream-dialog
cp "$WORK/page/images/main.png" "$WORK/screenshot.png"

# the snapshots are photographs now (the sample pictures): JPEG copies keep the PDF small (PNG made it 21 MB)
for png in "$WORK/page/images/"*.png; do
    /usr/bin/sips -s format jpeg -s formatOptions 82 "$png" --out "${png%.png}.jpg" >/dev/null || exit 1
done
sed -e "s/@VERSION@/$WUVI_VERSION/g" -e 's|\(src="images/[a-z]*\)\.png"|\1.jpg"|g' \
    "$WUVI_ROOT/docs/guide/getting-started.html" > "$WORK/page/index.html"
rm -f "$OUT"
"$CHROME" --headless=new --disable-gpu --no-first-run --no-default-browser-check \
    --user-data-dir="$WORK/chrome-profile" --allow-file-access-from-files \
    --no-pdf-header-footer --print-to-pdf-no-header --virtual-time-budget=5000 \
    --print-to-pdf="$OUT" "file://$WORK/page/index.html" >/dev/null 2>&1
rm -rf "$WORK/chrome-profile"
[[ -s "$OUT" ]] || { echo "error: Chrome did not write $OUT" >&2; exit 1; }
# At most 10 pages (as the other NY guides): a quick start, then the features
PAGES="$(/usr/bin/python3 -c 'import re,sys; d=open(sys.argv[1],"rb").read(); print(len(re.findall(rb"/Type\s*/Page[^s]", d)))' "$OUT")"
[[ "$PAGES" -ge 1 && "$PAGES" -le 10 ]] || { echo "error: the guide is $PAGES pages (1 to 10)" >&2; exit 1; }
echo "Guide: $OUT ($PAGES pages, $(du -h "$OUT" | cut -f1))"
