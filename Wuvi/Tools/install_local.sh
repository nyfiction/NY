#!/bin/bash
# Installs the built Wuvi (after Tools/build.sh) into /Applications, replacing an older copy, signed ad-hoc.
# Quit a running Wuvi first.
set -euo pipefail
source "$(dirname "$0")/paths.sh"
. "$WUVI_ROOT/../.github/ny_docs.sh"   # the guide, for the "?"
DEST="${WUVI_INSTALL_DIR:-/Applications}"
[[ -d "$WUVI_APP" ]] || { echo "No built app in $WUVI_BUILD_DIR: run Tools/build.sh first" >&2; exit 1; }
if pgrep -x "Wuvi" >/dev/null; then echo "Wuvi is running: quit it first" >&2; exit 1; fi
rm -rf "$DEST/Wuvi.app"
ditto "$WUVI_APP" "$DEST/Wuvi.app"
wuvi_sign "$DEST/Wuvi.app"
# Finder / Launch Services see the new version (icon, the .wuvi document type)
touch "$DEST/Wuvi.app"
/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$DEST/Wuvi.app" || true
ny_docs_local "Wuvi" "$WUVI_ROOT/Tools/make_guide.sh"
echo "Installed: $DEST/Wuvi.app"
