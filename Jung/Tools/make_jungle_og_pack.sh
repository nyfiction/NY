#!/bin/bash
# Builds the Jungle OG pack installer (0.107.0): the six classic breaks of the Jung presets in the "Jungle OG" group,
# downloaded from junglebreaks.co.uk (the web archive's copy) and pitched up to jungle tempo by JungTool.
#
#   Tools/make_jungle_og_pack.sh [output folder]      (after Tools/build.sh)
#
# The breaks are COMMERCIAL RECORDINGS (Amen, Think, Apache, Hot Pants, Sesame Street; 1.0 also had
# Funky Mule, removed in 1.1): the owner's
# decision is local use and friends only, so they are not in git, not in Jung's own installer, and this pack is never
# published. The pack needs Jung itself (0.107.0 or later) to be installed: it adds
#   /Library/Application Support/NY/Jung/Samples/JungleOG/*.wav  and  .../Samples/library-jungle-og.json
# (Jung reads every library-*.json beside its library.json). Without the pack the Jungle OG presets play Jung's own
# amen-style break. Not signed with a Developer ID (same as Jung's installer).
set -euo pipefail

source "$(dirname "$0")/paths.sh"   # JUNG_ROOT, JUNG_BUILD (~/Library/Caches/NY Builds/Jung, never in Drive), jung_guard_temp
ROOT="$JUNG_ROOT"
BUILD="$JUNG_BUILD"
TOOL="$BUILD/JungTool_artefacts/Release/JungTool"
ORIGINALS="$ROOT/Content/JungleOG/originals"
WORK="$BUILD/jungle-og-pack"
PACK_VERSION="1.1"   # 1.1 (Jung 0.108.0): each break also as kick / snare / cymbal stems; the Amen re-cut; no Funky Mule
IDENTIFIER="com.ny.jung.pack.jungleog"
if [[ $# -ge 1 ]]; then
    DIST="$(cd "$1" && pwd)"
elif [[ -d "$JUNG_DELIVERY" ]]; then
    DIST="$JUNG_DELIVERY"
else
    DIST="$BUILD/dist"
fi
# The zip is a deliverable: DEV/INSTALLERS is the one place in Google Drive a build writes to; anywhere else in Drive is refused.
[[ "$DIST" == "$JUNG_DELIVERY" ]] || jung_guard_temp "$DIST" "the installer output"
jung_guard_temp "$WORK" "the installer staging"
[[ -x "$TOOL" ]] || { echo "error: $TOOL not found - run Tools/build.sh first" >&2; exit 1; }
[[ -d "$ORIGINALS" ]] || { echo "error: $ORIGINALS not found (the downloaded breaks)" >&2; exit 1; }

NAME="Jung Jungle OG Pack $PACK_VERSION"
ZIP_NAME="Jung-Jungle-OG-Pack-$PACK_VERSION-macOS.zip"
rm -rf "$WORK"
mkdir -p "$WORK/root" "$WORK/resources" "$WORK/zip/$NAME" "$DIST"

"$TOOL" jungle-og-pack "$ORIGINALS" "$WORK/root"
chmod -R a+rX "$WORK/root"
COUNT="$(find "$WORK/root/JungleOG" -name '*.wav' | wc -l | tr -d ' ')"
[[ "$COUNT" == "20" && -f "$WORK/root/library-jungle-og.json" ]] || { echo "error: the pack has $COUNT files (5 breaks x 4)" >&2; exit 1; }

# 1.0 had a Funky Mule break: removed on install, so it doesn't linger in the sample menus
mkdir -p "$WORK/scripts"
cat > "$WORK/scripts/postinstall" <<'PIEOF'
#!/bin/bash
rm -f "/Library/Application Support/NY/Jung/Samples/JungleOG/Drum Break Funky Mule OG.wav"
exit 0
PIEOF
chmod 755 "$WORK/scripts/postinstall"

pkgbuild --root "$WORK/root" --identifier "$IDENTIFIER" --version "$PACK_VERSION" --ownership recommended --scripts "$WORK/scripts" \
         --install-location "/Library/Application Support/NY/Jung/Samples" "$WORK/JungleOG.pkg"

cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Jung - Jungle OG Pack $PACK_VERSION</h2>
<p>Five classic breakbeats for the <b>Jungle OG</b> presets of Jung (0.108.0 or later): Amen, Think, Apache, Hot Pants and
Sesame Street, cut to whole bars and pitched up to jungle tempo, each also split into kick, snare and cymbals.</p>
<p>Install Jung first. This adds the breaks to <code>/Library/Application Support/NY/Jung/Samples</code>.</p>
<p>These breaks are excerpts of commercial recordings, shared privately between friends: please don't redistribute them
or use them in released music without clearing them.</p>
</body></html>
EOF
cat > "$WORK/resources/conclusion.html" <<'EOF'
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>The Jungle OG pack is installed</h2>
<p>Quit Logic Pro or GarageBand completely (Cmd-Q) and open it again, then choose a preset from <b>Jungle OG</b> in Jung's preset menu.</p>
</body></html>
EOF
cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Jung Jungle OG Pack $PACK_VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <choices-outline><line choice="default"/></choices-outline>
    <choice id="default" title="Jungle OG Pack"><pkg-ref id="$IDENTIFIER"/></choice>
    <pkg-ref id="$IDENTIFIER" version="$PACK_VERSION">JungleOG.pkg</pkg-ref>
</installer-gui-script>
EOF
productbuild --distribution "$WORK/distribution.xml" --resources "$WORK/resources" --package-path "$WORK" "$WORK/zip/$NAME/$NAME.pkg"

cat > "$WORK/zip/$NAME/READ ME FIRST.txt" <<EOF
Jung - Jungle OG Pack $PACK_VERSION
===================================

Five classic breaks for Jung's "Jungle OG" presets (Jung 0.108.0 or later must be installed first), each also as
kick, snare and cymbal stems for Multi-Output.

INSTALL
1. Double-click "$NAME.pkg". If macOS says it can't be opened (it is not signed by an identified
   developer): open System Settings > Privacy & Security, scroll down, click "Open Anyway", and run it again.
2. Quit Logic / GarageBand completely and open it again.
3. In Jung's preset menu choose Jungle OG > OG Amen (or Think, Apache, Hot Pants, Sesame Street).

WHAT IT ADDS
  /Library/Application Support/NY/Jung/Samples/JungleOG/   (5 breaks, each + 3 stems)
  /Library/Application Support/NY/Jung/Samples/library-jungle-og.json
Without the pack the Jungle OG presets still play, with Jung's own amen-style break.

UNINSTALL
Delete the JungleOG folder and library-jungle-og.json from /Library/Application Support/NY/Jung/Samples.

PLEASE NOTE
The breaks are excerpts of commercial recordings, shared privately between friends. Don't redistribute them or
use them in released music without clearing the samples.
EOF

rm -f "$DIST/$ZIP_NAME"
ditto -c -k --norsrc --noextattr --noacl --keepParent "$WORK/zip/$NAME" "$DIST/$ZIP_NAME"

CHECK="$WORK/check"; rm -rf "$CHECK"
pkgutil --expand-full "$WORK/zip/$NAME/$NAME.pkg" "$CHECK"
grep -q 'install-location="/Library/Application Support/NY/Jung/Samples"' "$CHECK/JungleOG.pkg/PackageInfo"
[[ "$(find "$CHECK/JungleOG.pkg/Payload/JungleOG" -name '*.wav' | wc -l | tr -d ' ')" == "20" ]]
[[ -x "$CHECK/JungleOG.pkg/Scripts/postinstall" ]]
[[ -f "$CHECK/JungleOG.pkg/Payload/library-jungle-og.json" ]]
echo "Checked: install location, 20 files (5 breaks + stems) + library-jungle-og.json, postinstall"
echo "Built $DIST/$ZIP_NAME ($(du -h "$DIST/$ZIP_NAME" | cut -f1))"
# The owner's rule (2026-12-10): older pack zips are deleted (to the Trash) once the new one is built and checked.
jung_trash_old_zips "$DIST" "Jung-Jungle-OG-Pack-*-macOS.zip" "$ZIP_NAME"
