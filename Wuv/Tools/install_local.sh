#!/bin/bash
# Installs the built Wuv (after Tools/build.sh) into /Applications, replacing an older copy, signed ad-hoc.
# Quit a running Wuv first.
set -euo pipefail
source "$(dirname "$0")/paths.sh"
BUILD="$WUV_BUILD_DIR"
APP="$WUV_APP"
DEST="${WUV_INSTALL_DIR:-/Applications}"
[[ -d "$APP" ]] || { echo "No built app in $BUILD: run Tools/build.sh first" >&2; exit 1; }
if pgrep -x "Wuv" >/dev/null; then echo "Wuv is running: quit it first" >&2; exit 1; fi
rm -rf "$DEST/Wuv.app"
ditto "$APP" "$DEST/Wuv.app"
codesign --force --deep --sign - "$DEST/Wuv.app"
# make Finder / Launch Services see the new version (document types, icon): a new date on the bundle, then register it
# again (0.25.1: the icon changed and Finder kept showing the old one). The Dock keeps its own copy until it restarts.
touch "$DEST/Wuv.app"
/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$DEST/Wuv.app" || true
echo "Installed: $DEST/Wuv.app"
