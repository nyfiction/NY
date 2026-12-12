#!/bin/bash
# Installs the freshly built Ox into your own Audio Units folder (~/Library, this user only), makes macOS re-scan
# Audio Units and confirms it is listed. Restart Logic afterwards: it picks up a new build when it launches.
set -euo pipefail
. "$(dirname "$0")/paths.sh"
DEST="$HOME/Library/Audio/Plug-Ins/Components"
for c in "$COMPONENT" "$LITE_COMPONENT"; do
    if [[ ! -d "$c" ]]; then
        echo "error: $c not found - run Tools/build.sh first" >&2
        exit 1
    fi
done
mkdir -p "$DEST"
rm -rf "$DEST/Ox.component" "$DEST/OxLite.component"
cp -R "$COMPONENT" "$DEST/"
cp -R "$LITE_COMPONENT" "$DEST/"   # OxLite (0.9.0)
killall -9 AudioComponentRegistrar 2>/dev/null || true
sleep 2
auval -l | grep "Oxst NYsy" || { echo "warning: macOS does not list Ox yet" >&2; exit 1; }
auval -l | grep "OxLt NYsy" || { echo "warning: macOS does not list OxLite yet" >&2; exit 1; }
echo "Installed. Restart Logic to load this build."
