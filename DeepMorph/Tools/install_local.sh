#!/bin/bash
# Installs the freshly built DeepMorph into your own Audio Units folder (~/Library, this user only), makes macOS re-scan
# Audio Units and confirms it is listed. Restart Logic afterwards: it picks up a new build when it launches.
set -euo pipefail
. "$(dirname "$0")/paths.sh"
. "$ROOT/../.github/ny_docs.sh"   # the guide, for the "?"
DEST="$HOME/Library/Audio/Plug-Ins/Components"
[[ -d "$COMPONENT" ]] || { echo "error: $COMPONENT not found - run Tools/build.sh first" >&2; exit 1; }
mkdir -p "$DEST"
rm -rf "$DEST/DeepMorph.component"
cp -R "$COMPONENT" "$DEST/"
ny_docs_local "DeepMorph" "$ROOT/Tools/make_guide.sh"
killall -9 AudioComponentRegistrar 2>/dev/null || true
sleep 2
auval -l | grep "DpMo NYsy" || { echo "warning: macOS does not list DeepMorph yet" >&2; exit 1; }
echo "Installed. Restart Logic to load this build."
