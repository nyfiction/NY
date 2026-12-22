#!/bin/bash
# Installs the built Wuv (after Tools/build.sh) into /Applications, replacing an older copy, signed as below.
# Quit a running Wuv first.
set -euo pipefail
source "$(dirname "$0")/paths.sh"
. "$WUV_ROOT/../.github/ny_docs.sh"   # the guide, for the "?"
# Signed with the "NY Local Signing" certificate in the login keychain when this Mac has it (self-made, this Mac only):
# macOS then keeps the microphone permission across new builds. Without it: ad-hoc ("-"), asked again after each build.
SIGN_ID="$(security find-identity -p codesigning 2>/dev/null | awk -F'"' '/"NY Local Signing"/ { split($0, a, " "); print a[2]; exit }')"
SIGN_ID="${SIGN_ID:--}"
BUILD="$WUV_BUILD_DIR"
APP="$WUV_APP"
DEST="${WUV_INSTALL_DIR:-/Applications}"
[[ -d "$APP" ]] || { echo "No built app in $BUILD: run Tools/build.sh first" >&2; exit 1; }
if pgrep -x "Wuv" >/dev/null; then echo "Wuv is running: quit it first" >&2; exit 1; fi
rm -rf "$DEST/Wuv.app"
ditto "$APP" "$DEST/Wuv.app"
codesign --force --deep --sign "$SIGN_ID" "$DEST/Wuv.app"
# make Finder / Launch Services see the new version (document types, icon): a new date on the bundle, then register it
# again (0.25.1: the icon changed and Finder kept showing the old one). The Dock keeps its own copy until it restarts.
touch "$DEST/Wuv.app"
/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$DEST/Wuv.app" || true
ny_docs_local "Wuv" "$WUV_ROOT/Tools/make_guide.sh"
echo "Installed: $DEST/Wuv.app"
