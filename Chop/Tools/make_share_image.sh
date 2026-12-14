#!/bin/bash
# The picture social media show with a link to Chop for the web (og:image): Web/page/share.png, 1200 x 630.
# Renders Web/page/share-card.html in headless Google Chrome with the release screenshot (Tools/make_screenshot.sh:
# demo content only, its text checked). Run it after a GUI change (after Tools/build.sh), then build and deploy the
# web page.
set -euo pipefail
source "$(cd "$(dirname "$0")" && pwd)/paths.sh"   # ROOT, BUILD, refuse_drive
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
[[ -x "$CHROME" ]] || { echo "make_share_image: needs Google Chrome" >&2; exit 1; }
W="$BUILD/share-image"
refuse_drive "$W" "the share picture's work folder"
rm -rf "$W"; mkdir -p "$W"
"$ROOT/Tools/make_screenshot.sh" "$W/window.png" > /dev/null
cp "$ROOT/Web/page/share-card.html" "$W/card.html"
"$CHROME" --headless --disable-gpu --hide-scrollbars --force-device-scale-factor=1 --window-size=1200,630 \
    --screenshot="$W/share.png" "file://$W/card.html" 2> /dev/null
[[ "$(sips -g pixelWidth -g pixelHeight "$W/share.png" | awk '/pixel/ {printf $2 " "}')" == "1200 630 " ]] \
    || { echo "make_share_image: the picture is not 1200 x 630" >&2; exit 1; }
cp "$W/share.png" "$ROOT/Web/page/share.png"
rm -rf "$W"
echo "Made $ROOT/Web/page/share.png ($(stat -f %z "$ROOT/Web/page/share.png") bytes)"
