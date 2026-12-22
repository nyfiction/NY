#!/bin/bash
# Copies the freshly built app into /Applications on the build Mac (user's request, 2026-11-27), so
# the installer isn't needed for local testing. Run automatically at the end of Tools/build.sh.
#
# A copy installed by the .pkg is owned by root and can't be replaced without a password: then
# this prints how to fix it once (move it to the Trash) and exits 0, so the build still succeeds.
set -euo pipefail
. "$(dirname "$0")/paths.sh"

APPS_DIR="${IR_APPS_DIR:-/Applications}"     # override for a test run only
DEST="$APPS_DIR/NirPic.app"

if [[ -e "$DEST" ]]; then
    # Replacing needs write access to the bundle and everything inside it.
    if [[ -n "$(find "$DEST" ! -user "$(id -un)" -print -quit 2>/dev/null)" ]]; then
        echo "note: NOT copied to /Applications: the copy there was installed by the .pkg (owned by root)."
        echo "      Move \"$DEST\" to the Trash once (Finder asks for your password);"
        echo "      after that every build replaces it automatically."
        exit 0
    fi
fi

if pgrep -x "NirPic" >/dev/null; then
    echo "note: NirPic is running; quit and reopen it to use the new version."
fi

# Copy next to the old one, then swap, so a failed copy never leaves you without the app.
TMP="$APPS_DIR/.NirPic.app.new"
rm -rf "$TMP"
ditto "$APP" "$TMP"
rm -rf "$DEST"
mv "$TMP" "$DEST"
codesign --verify --deep --strict "$DEST"

# Make Finder's "Open With" point at this copy, and forget the build-folder copy so "Open With"
# doesn't list NirPic twice.
LSREGISTER=/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
"$LSREGISTER" -f "$DEST"
"$LSREGISTER" -u "$APP" 2>/dev/null || true

# The app used to be called "Image Resizer" (renamed to NirPic 2026-12-04): forget the old copy
# for "Open With" and move it to the Trash, so only NirPic is listed. Also drop the old build
# folder. Nothing happens once they're gone.
OLD="$APPS_DIR/Image Resizer.app"
if [[ -e "$OLD" ]]; then
    "$LSREGISTER" -u "$OLD" 2>/dev/null || true
    if [[ -n "$(find "$OLD" ! -user "$(id -un)" -print -quit 2>/dev/null)" ]]; then
        echo "note: the old \"Image Resizer.app\" (installed by the .pkg) is still in $APPS_DIR; move it to the Trash."
    else
        T="$HOME/.Trash/Image Resizer.app"; [[ -e "$T" ]] && T="$HOME/.Trash/Image Resizer $(date +%s).app"
        mv "$OLD" "$T" && echo "Moved the old Image Resizer.app to the Trash"
    fi
fi
OLD_BUILD="$HOME/Library/Caches/NY Builds/Image Resizer"
if [[ -z "${IR_APPS_DIR:-}" && -d "$OLD_BUILD" ]]; then
    "$LSREGISTER" -u "$OLD_BUILD/Image Resizer.app" 2>/dev/null || true
    rm -rf "$OLD_BUILD"
fi

echo "Installed $DEST ($VERSION)"
