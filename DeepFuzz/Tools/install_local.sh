#!/bin/bash
# Installs the freshly built DeepFuzz into your own Audio Units folder (~/Library, this user only), makes macOS re-scan
# Audio Units and validates it (auval). Restart Logic afterwards: it picks up a new build when it launches.
set -euo pipefail
. "$(dirname "$0")/paths.sh"
. "$ROOT/../.github/ny_docs.sh"   # the guide, for the "?"
DEST="$HOME/Library/Audio/Plug-Ins/Components"
[[ -d "$COMPONENT" ]] || { echo "error: $COMPONENT not found - run Tools/build.sh first" >&2; exit 1; }
mkdir -p "$DEST"
rm -rf "$DEST/DeepFuzz.component"
# (until 0.6.0 it was called Fuz, with the same codes: two of them would fight over a song)
if [[ -d "$DEST/Fuz.component" ]]; then mv "$DEST/Fuz.component" "$HOME/.Trash/Fuz.component $(date +%H%M%S)"; fi
cp -R "$COMPONENT" "$DEST/"
ny_docs_local "DeepFuzz" "$ROOT/Tools/make_guide.sh"
killall -9 AudioComponentRegistrar 2>/dev/null || true
sleep 2
# (asks for DeepFuzz alone: listing every installed Audio Unit can stall on this Mac)
"$(dirname "$0")/validate.sh" || { echo "warning: macOS does not accept DeepFuzz yet" >&2; exit 1; }
echo "Installed. Restart Logic to load this build."
