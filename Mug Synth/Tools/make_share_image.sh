#!/bin/bash
# The picture social media show with a link to the web version (og:image): Web/page/share.png, 1200 x 630.
# Renders Web/page/share-card.html in headless Google Chrome with this build's release screenshot (Tools/build.sh --test
# makes it) and the title's CSS from Web/page/index.html. Run it after a GUI change, then rebuild and deploy the web page.
set -euo pipefail
source "$(cd "$(dirname "$0")" && pwd)/paths.sh"
SHOT="$BUILD_DIR/test-output/release/screenshot.png"
[[ -f "$SHOT" ]] || { echo "make_share_image: no $SHOT (run Tools/build.sh --test)" >&2; exit 1; }
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
W="$BUILD_DIR/share-image"; rm -rf "$W"; mkdir -p "$W"
cp "$SHOT" "$W/panel.png"
sed -n '/^  \/\* ttl:/,/^  \/\* \/ttl \*\//p' "$ROOT/Web/page/index.html" > "$W/ttl.css"
[[ -s "$W/ttl.css" ]] || { echo "make_share_image: the title CSS was not found in index.html" >&2; exit 1; }
awk -v f="$W/ttl.css" '/\/\*TTL\*\// { while ((getline l < f) > 0) print l; next } { print }' \
    "$ROOT/Web/page/share-card.html" > "$W/card.html"
"$CHROME" --headless --disable-gpu --hide-scrollbars --force-device-scale-factor=1 --window-size=1200,630 \
    --screenshot="$W/share.png" "file://$W/card.html" 2> /dev/null
[[ "$(sips -g pixelWidth -g pixelHeight "$W/share.png" | awk '/pixel/ {printf $2 " "}')" == "1200 630 " ]] \
    || { echo "make_share_image: the picture is not 1200 x 630" >&2; exit 1; }
cp "$W/share.png" "$ROOT/Web/page/share.png"
rm -rf "$W"
echo "Made $ROOT/Web/page/share.png ($(stat -f %z "$ROOT/Web/page/share.png") bytes)"
