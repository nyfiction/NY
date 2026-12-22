#!/bin/bash
# Builds "NirPic.app" (Apple Silicon, Release) into the build folder (see paths.sh).
#   Tools/build.sh
set -euo pipefail
. "$(dirname "$0")/paths.sh"

case "$BUILD_DIR" in ""|"/"|"$HOME"|"$HOME/"|"$ROOT"|"$ROOT/"*)
    echo "error: refusing to use '$BUILD_DIR' as the build folder" >&2; exit 1 ;; esac

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"

# Icon (regenerated each build; it's quick)
ICONSET="$BUILD_DIR/AppIcon.iconset"
refuse_drive "$ICONSET" "the icon set"
rm -rf "$ICONSET"
swift "$ROOT/Tools/make_icon.swift" "$ICONSET"
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/AppIcon.icns"
rm -rf "$ICONSET"

sed "s/__VERSION__/$VERSION/g" "$ROOT/Resources/Info.plist" > "$APP/Contents/Info.plist"
printf 'APPL????' > "$APP/Contents/PkgInfo"

swiftc -O -swift-version 5 -parse-as-library \
       -target arm64-apple-macos13.0 \
       -module-name NirPic \
       -o "$APP/Contents/MacOS/NirPic" \
       "$ROOT"/Source/*.swift

# Apple Silicon only runs signed code: seal the whole bundle ad-hoc ("-" = no certificate).
codesign --force --sign - --timestamp=none "$APP"
codesign --verify --deep --strict "$APP"

echo "Built $APP ($VERSION)"

# Also put it in /Applications on the build Mac (user's request, 2026-11-27).
"$ROOT/Tools/install_local.sh"
