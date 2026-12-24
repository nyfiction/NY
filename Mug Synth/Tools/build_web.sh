#!/bin/bash
# Mug Synth for the web: builds the page (Web/CMakeLists.txt, Emscripten) into ~/Library/Caches/NY Builds/MugWeb and lays
# out the site in its "site" folder: index.html, coi.js, MugWeb.js / .wasm and the icons. Nothing goes into Google Drive.
# Needs Emscripten (Homebrew, /opt/homebrew). Then: Tools/serve_web.sh (a local server with the headers the sound needs).
set -euo pipefail
source "$(cd "$(dirname "$0")" && pwd)/paths.sh"
WEB="${MUG_WEB_BUILD_DIR:-$HOME/Library/Caches/NY Builds/MugWeb}"
case "$WEB/" in *"/Library/CloudStorage/"*|*"/Google Drive/"*) echo "build_web: $WEB is in Google Drive" >&2; exit 1 ;; esac
export PATH="/opt/homebrew/bin:$PATH"
command -v emcmake > /dev/null || { echo "build_web: Emscripten not found (brew install emscripten)" >&2; exit 1; }
mkdir -p "$WEB"
echo "== configure"
emcmake "$CMAKE" -S "$ROOT/Web" -B "$WEB/build" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
    > "$WEB/configure.log" 2>&1 || { tail -30 "$WEB/configure.log"; exit 1; }
echo "== build"
"$CMAKE" --build "$WEB/build" --target MugWeb -j "$(sysctl -n hw.ncpu)" > "$WEB/build.log" 2>&1 \
    || { grep -E "error" "$WEB/build.log" | head -30; exit 1; }
echo "== site"
mkdir -p "$WEB/site"
find "$WEB/site" -mindepth 1 -delete   # its contents, not the folder: a running serve_web.sh keeps serving
cp "$ROOT/Web/page/index.html" "$ROOT/Web/page/coi.js" "$ROOT/Web/page/share.png" "$ROOT/Web/page/licenses.txt" \
   "$ROOT/Web/page/touch.js" "$ROOT/Web/page/touch.css" "$ROOT/Web/page/steel.jpg" "$WEB/site/"   # the phone / iPad page
for px in 32 180 512; do
    sips -z $px $px "$ROOT/docs/icon/mug-icon.png" --out "$WEB/site/icon-$px.png" > /dev/null
done
cp "$WEB/build/MugWeb.js" "$WEB/build/MugWeb.wasm" "$WEB/site/"
# the engine's size, for the phone / iPad page's loading bar (the server sends it compressed, without a length)
sed -i '' "s/const MUG_WASM_BYTES = 0;/const MUG_WASM_BYTES = $(stat -f %z "$WEB/site/MugWeb.wasm");/" "$WEB/site/index.html"
grep -q "const MUG_WASM_BYTES = [1-9]" "$WEB/site/index.html" || { echo "build_web: wasm size not written into the page" >&2; exit 1; }
# the version, for the credits on an iPad and a phone (Mug's panel knows its own)
VER="$(sed -nE 's/.*project\(MugSynth VERSION ([0-9.]+).*/\1/p' "$ROOT/CMakeLists.txt")"
sed -i '' "s/__MUG_VERSION__/$VER/" "$WEB/site/index.html"
grep -q "VERSION [0-9][0-9.]*</p>" "$WEB/site/index.html" || { echo "build_web: version not written into the page" >&2; exit 1; }
du -sh "$WEB/site"/* | sed 's|'"$WEB/site/"'||'
echo "Built: $WEB/site"
