#!/bin/bash
# Installs the built Chop (after Tools/build.sh), replacing older copies (the app signed as below, the AU ad-hoc):
#   the Standalone app -> /Applications/Chop.app
#   the AU (0.16.0)    -> ~/Library/Audio/Plug-Ins/Components/Chop.component (this user only), then macOS
#                         re-scans Audio Units. Restart Logic to load a new build.
# The owner's rule (2026-11-29): run this after every change to the app. Quit a running copy first.
set -euo pipefail
source "$(dirname "$0")/paths.sh"   # ROOT, BUILD (outside Google Drive), DIST, refuse_drive
. "$ROOT/../.github/ny_docs.sh"   # the guide, for the "?"
# Signed with the "NY Local Signing" certificate in the login keychain when this Mac has it (self-made, this Mac only):
# macOS then keeps the microphone permission across new builds. Without it: ad-hoc ("-"), asked again after each build.
SIGN_ID="$(security find-identity -p codesigning 2>/dev/null | awk -F'"' '/"NY Local Signing"/ { split($0, a, " "); print a[2]; exit }')"
SIGN_ID="${SIGN_ID:--}"
DEST="${CHOP_INSTALL_DIR:-/Applications}"
AUDEST="$HOME/Library/Audio/Plug-Ins/Components"
[[ -d "$APP" && -d "$AU" ]] || { echo "No built app / AU in $BUILD: run Tools/build.sh first" >&2; exit 1; }
if pgrep -x "Chop" >/dev/null || pgrep -x "Sample Cutter" >/dev/null; then echo "Chop (or Sample Cutter) is running: quit it first" >&2; exit 1; fi
# 0.35.0: Sample Cutter was renamed Chop. Its AU has the same codes (aumu Scut NYsy, so songs that used it open with
# Chop), so an old copy must go: moved to the Trash (not deleted), this user's only.
for old in "$DEST/Sample Cutter.app" "$HOME/Library/Audio/Plug-Ins/Components/Sample Cutter.component"; do
    if [[ -e "$old" ]]; then
        target="$HOME/.Trash/$(basename "$old")"
        [[ -e "$target" ]] && target="$HOME/.Trash/$(basename "$old" | sed 's/\(\.[a-z]*\)$/ '"$(date +%H.%M.%S)"'\1/')"
        mv "$old" "$target" && echo "Moved the old $(basename "$old") to the Trash"
    fi
done
if [[ -e "/Library/Audio/Plug-Ins/Components/Sample Cutter.component" ]]; then
    echo "warning: /Library/Audio/Plug-Ins/Components/Sample Cutter.component (from an older installer) is still there:" >&2
    echo "         move it to the Trash yourself (it needs your password), or two AUs share one code" >&2
fi
mkdir -p "$DEST" "$AUDEST"
rm -rf "$DEST/Chop.app"
ditto "$APP" "$DEST/Chop.app"
codesign --force --deep --sign "$SIGN_ID" "$DEST/Chop.app"
echo "Installed: $DEST/Chop.app"
rm -rf "$AUDEST/Chop.component"
ditto "$AU" "$AUDEST/Chop.component"
codesign --force --deep --sign - --timestamp=none "$AUDEST/Chop.component"
echo "Installed: $AUDEST/Chop.component"
# 0.36.0: the factory presets (built from Content/Factory Presets) for this user
FACTORY="$HOME/Library/Application Support/NY/Chop/Factory Presets"
rm -rf "$FACTORY.new"
"$TOOL" factory-presets "$ROOT/Content/Factory Presets" "$FACTORY.new" >/dev/null
rm -rf "$FACTORY" && mv "$FACTORY.new" "$FACTORY"
echo "Installed: the factory presets -> $FACTORY"
ny_docs_local "Chop" "$ROOT/Tools/make_guide.sh"
killall -9 AudioComponentRegistrar 2>/dev/null || true   # makes macOS re-scan Audio Units
sleep 2
auval -l | grep "Scut NYsy" || { echo "warning: macOS does not list the Chop AU yet" >&2; exit 1; }
