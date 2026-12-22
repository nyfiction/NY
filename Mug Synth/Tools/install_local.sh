#!/bin/bash
# Installs the freshly built Mug Synth into your own Audio Units folder (~/Library, this user
# only), makes macOS re-scan Audio Units, and confirms it is visible.
#
#   Tools/install_local.sh        (run from anywhere; finds the project from its own location)
#
# Restart Logic afterwards: it only picks up a new build when it launches.

set -euo pipefail

. "$(dirname "$0")/paths.sh"          # ROOT, BUILD_DIR, COMPONENT (build folder outside Google Drive)
. "$ROOT/../.github/ny_docs.sh"   # the guide, for the "?"
DEST="$HOME/Library/Audio/Plug-Ins/Components"

if [[ ! -d "$COMPONENT" ]]; then
    echo "error: $COMPONENT not found - run Tools/build.sh first" >&2
    exit 1
fi

mkdir -p "$DEST"
rm -rf "$DEST/Mug Synth.component"
cp -R "$COMPONENT" "$DEST/"
ny_docs_local "Mug Synth" "$ROOT/Tools/make_guide.sh"
killall -9 AudioComponentRegistrar 2>/dev/null || true
sleep 2
auval -l | grep "Mug1 NYsy" || { echo "warning: macOS does not list Mug Synth yet" >&2; exit 1; }
echo "Installed. Restart Logic to load this build."

# A second copy installed system-wide by the installer .pkg (all users) has the same ID, so
# Logic may load either one. Warn: removing it needs the admin password, so the user does it.
SYS="/Library/Audio/Plug-Ins/Components/Mug Synth.component"
if [[ -d "$SYS" ]]; then
    sysver="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$SYS/Contents/Info.plist" 2>/dev/null || echo '?')"
    echo ""
    echo "WARNING: another Mug Synth ($sysver) is installed for all users in /Library/Audio/Plug-Ins/Components"
    echo "(by the installer .pkg). Logic may load that one instead of this build. To remove it:"
    echo "    sudo rm -rf \"$SYS\""
    echo "    sudo pkgutil --forget com.ny.mugsynth.component"
    echo "    killall -9 AudioComponentRegistrar"
fi
