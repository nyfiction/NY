#!/bin/bash
# Chop for the web (2.10.0): builds the page (Web/CMakeLists.txt, Emscripten) into ~/Library/Caches/NY Builds/ChopWeb
# and lays out the site in its "site" folder: index.html, ChopWeb.js / .wasm / .data (the factory presets), coi.js.
# Needs the Mac build's ChopTool (Tools/build.sh first) for the factory presets, and Emscripten (Homebrew).
# Usage: Tools/build_web.sh            then: Tools/serve_web.sh (a local server with the headers threads need)
set -euo pipefail
source "$(cd "$(dirname "$0")" && pwd)/paths.sh"
WEB="${CHOP_WEB_BUILD_DIR:-$HOME/Library/Caches/NY Builds/ChopWeb}"
refuse_drive "$WEB" "the web build"
export PATH="/opt/homebrew/bin:$PATH"
command -v emcmake > /dev/null || { echo "build_web: Emscripten not found (brew install emscripten)" >&2; exit 1; }
[[ -x "$TOOL" ]] || { echo "build_web: no ChopTool: run Tools/build.sh first" >&2; exit 1; }
CMAKE=/Applications/CMake.app/Contents/bin/cmake
mkdir -p "$WEB"
echo "== factory presets"
rm -rf "$WEB/factory"
"$TOOL" factory-presets "$ROOT/Content/Factory Presets" "$WEB/factory" > /dev/null
echo "== configure"
emcmake "$CMAKE" -S "$ROOT/Web" -B "$WEB/build" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
    -DCHOP_FACTORY_DIR="$WEB/factory" > "$WEB/configure.log" 2>&1 || { tail -20 "$WEB/configure.log"; exit 1; }
echo "== build"
"$CMAKE" --build "$WEB/build" --target ChopWeb -j "$(sysctl -n hw.ncpu)" > "$WEB/build.log" 2>&1 \
    || { grep -E "error" "$WEB/build.log" | head -30; exit 1; }
echo "== site"
mkdir -p "$WEB/site"
find "$WEB/site" -mindepth 1 -delete   # its contents, not the folder: a running serve_web.sh keeps serving
cp "$ROOT/Web/page/index.html" "$ROOT/Web/page/coi.js" "$ROOT/Web/page/share.png" "$WEB/site/"
# About's licences line (the Legal Dept.): the libraries this build holds, beside the page
"$ROOT/Tools/make_credits.sh" "$WEB/site/credits-and-licenses.txt" web > /dev/null
# 2.13.1 (the owner): the app's icon for the browser tab, bookmarks and a phone's home screen (from Resources/AppIcon.png)
for px in 32 180 512; do
    sips -z $px $px "$ROOT/Resources/AppIcon.png" --out "$WEB/site/icon-$px.png" > /dev/null
done
cp "$WEB/build/ChopWeb.js" "$WEB/build/ChopWeb.wasm" "$WEB/build/ChopWeb.data" "$WEB/site/"
du -sh "$WEB/site"/* | sed 's|'"$WEB/site/"'||'
echo "Built: $WEB/site"
