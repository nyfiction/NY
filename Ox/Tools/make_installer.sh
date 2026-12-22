#!/bin/bash
# Builds ONE macOS installer (.pkg) for both plug-ins, Ox and OxLite (0.10.1, the owner's choice: one download), and
# zips it with a read-me, the licences and both Getting Started guides, ready to send. (Modelled on Mug Synth's
# Tools/make_installer.sh.)
#
#   Tools/make_installer.sh [output-folder]          (run after Tools/build.sh)
#
# Output: <output-folder>/Ox-<version>-macOS-AppleSilicon.zip
#         The output folder defaults to DEV/INSTALLERS (shared with the other NY plug-ins: only Ox-*.zip and the
#         OxLite-*.zip of earlier versions are ever touched there), otherwise the project's dist/ folder. A given
#         folder must already exist. Once the new zip is built and checked, every earlier Ox-*.zip and OxLite-*.zip
#         in the output folder goes to the Trash (as Mug's); OX_TRASH_DIR overrides the Trash folder for one run.
#
# How it works:
#   1. pkgbuild     wraps each plug-in in a "component package" that installs it to
#                   /Library/Audio/Plug-Ins/Components (all users; asks for the Mac's password) and runs a
#                   postinstall script so macOS re-scans Audio Units. Their identifiers (com.ny.ox.component,
#                   com.ny.oxlite.component) are those of the separate installers before 0.10.1, so an install
#                   updates either.
#   2. productbuild wraps both in a "product archive": the installer the user double-clicks (title, welcome
#                   and closing pages, Apple Silicon only, macOS 12 or later). Both are ticked; its Customize
#                   button lets the user untick one.
#   3. make_guide   prints both Getting Started guides to PDF (Tools/make_guide.sh); the zip must contain them.
#   4. ditto        zips the .pkg, read-me, licences and guides the way Finder would.
#
# Signing (.github/apple_sign.sh): on a Mac with the Developer ID certificates, the plug-in and the package are signed and
# Apple checks the package. Elsewhere they are not, and the recipient approves the package once in System Settings >
# Privacy & Security (the read-me explains how).

set -euo pipefail

. "$(dirname "$0")/paths.sh"          # ROOT, BUILD_DIR, COMPONENT, LITE_COMPONENT
check_build_dir
. "$ROOT/../.github/apple_sign.sh"  # NY_SIGNED, ny_sign_bundle, NY_PKG_SIGN, ny_notarize
# NY_COMPONENT=<bundle>: pack that Ox (NY_LITE_COMPONENT: that OxLite) instead of the last build (signing an already released version again).
COMPONENT="${NY_COMPONENT:-$COMPONENT}"
LITE_COMPONENT="${NY_LITE_COMPONENT:-$LITE_COMPONENT}"
WORK="$BUILD_DIR/installer"
if [[ $# -ge 1 ]]; then
    [[ -d "$1" ]] || { echo "error: output folder '$1' does not exist" >&2; exit 1; }
    DIST="$(cd "$1" && pwd)"
elif [[ -d "$ROOT/../INSTALLERS" ]]; then
    DIST="$(cd "$ROOT/../INSTALLERS" && pwd)"
else
    DIST="$ROOT/dist"
fi
TRASH="${OX_TRASH_DIR:-$HOME/.Trash}"

for c in "$COMPONENT" "$LITE_COMPONENT"; do
    [[ -d "$c" ]] || { echo "error: $c not found - run Tools/build.sh first" >&2; exit 1; }
done

VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"
LITE_VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$LITE_COMPONENT/Contents/Info.plist")"
# The build must match CMakeLists.txt: otherwise (version bumped, not rebuilt) the zip would carry the old
# version's name and replace that release's real installer.
SOURCE_VERSION="$(sed -n 's/^project(Ox VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
if [[ "$VERSION" != "$SOURCE_VERSION" || "$LITE_VERSION" != "$SOURCE_VERSION" ]]; then
    echo "error: the built plug-ins are $VERSION / $LITE_VERSION but CMakeLists.txt says $SOURCE_VERSION - run Tools/build.sh first" >&2
    exit 1
fi
FOLDER="Ox $VERSION"
PKG_NAME="Ox and OxLite $VERSION.pkg"
ZIP_NAME="Ox-$VERSION-macOS-AppleSilicon.zip"
GUIDE="Ox - Getting Started.pdf"
LITE_GUIDE="OxLite - Getting Started.pdf"

rm -rf "$WORK"
mkdir -p "$WORK/scripts" "$WORK/resources" "$WORK/zip/$FOLDER" "$DIST"

cat > "$WORK/scripts/postinstall" <<'EOF'
#!/bin/bash
# Make macOS forget its cached list of Audio Units so music apps see the new plug-in right away.
killall -9 AudioComponentRegistrar 2>/dev/null || true
exit 0
EOF
chmod 755 "$WORK/scripts/postinstall"

# --- 1. A component package per plug-in -----------------------------------------------------------------------
component_package()   # name, the built component, identifier
{
    local name="$1" built="$2" id="$3" root="$WORK/root-$1"
    mkdir -p "$root"
    ditto "$built" "$root/$name.component"
    xattr -cr "$root"          # no Finder / quarantine metadata in the payload
    # Apple Silicon loads only signed code: sign the whole bundle, not only its binary, then verify strictly.
    ny_sign_bundle "$root/$name.component"
    # The installer may otherwise "relocate": update a copy with the same bundle id found elsewhere on the disk
    # (a developer's ~/Library copy) instead of installing into /Library. Turn that off.
    pkgbuild --analyze --root "$root" "$WORK/$name.plist" >/dev/null
    plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/$name.plist"
    pkgbuild --root "$root" \
             --component-plist "$WORK/$name.plist" \
             --scripts "$WORK/scripts" \
             --identifier "$id" \
             --version "$VERSION" \
             --install-location "/Library/Audio/Plug-Ins/Components" \
             "$WORK/${name}Component.pkg" >/dev/null
}
component_package Ox "$COMPONENT" com.ny.ox.component
component_package OxLite "$LITE_COMPONENT" com.ny.oxlite.component

# --- 2. Product archive (the installer the user double-clicks) ----------------------------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Ox and OxLite $VERSION</h2>
<p><b>Ox</b> is a channel strip by NY, as an Audio Unit effect: filters, gate, four-band equaliser, compressor,
drive, limiter and output, with a three-fader QUICK mode and factory presets.</p>
<p><b>OxLite</b> is its three-fader version: choose Voice, Guitars, Bass, Drums or Mix and set GATE, COMP and GAIN;
meters and live displays show what it does. The full sound of Ox, with presets for each source.</p>
<p>This installs both into <code>/Library/Audio/Plug-Ins/Components</code> for all users. To install only one,
click <b>Customize</b> at the Installation Type step and untick the other. You will be asked for your Mac's
password.</p>
<p>Requires a Mac with Apple Silicon (M1 or later) and macOS 12 or later.</p>
<p style="color:#666">Created by Nir Yaniv. Built with MakeASound by Eyal Amir and his companion libraries,
and Apple's AudioUnitSDK.</p>
</body></html>
EOF

cat > "$WORK/resources/conclusion.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Ox and OxLite are installed</h2>
<p>If Logic Pro or GarageBand is open, quit it completely (Cmd-Q) and open it again.</p>
<p>Then click an empty Audio FX slot on a channel and choose <b>Audio Units &rarr; NY &rarr; Ox</b> (or
<b>OxLite</b>). The presets are in the bar at the top of each window.</p>
</body></html>
EOF

cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Ox and OxLite $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions><os-version min="12.0"/></allowed-os-versions>
    </volume-check>
    <choices-outline>
        <line choice="ox"/>
        <line choice="oxlite"/>
    </choices-outline>
    <choice id="ox" title="Ox" description="The full channel strip: every section, its displays, QUICK mode and the presets." start_selected="true">
        <pkg-ref id="com.ny.ox.component"/>
    </choice>
    <choice id="oxlite" title="OxLite" description="Ox's sound behind three faders, with meters and live displays." start_selected="true">
        <pkg-ref id="com.ny.oxlite.component"/>
    </choice>
    <pkg-ref id="com.ny.ox.component" version="$VERSION">OxComponent.pkg</pkg-ref>
    <pkg-ref id="com.ny.oxlite.component" version="$VERSION">OxLiteComponent.pkg</pkg-ref>
</installer-gui-script>
EOF

productbuild --distribution "$WORK/distribution.xml" \
             --resources "$WORK/resources" \
             --package-path "$WORK" \
             ${NY_PKG_SIGN[@]+"${NY_PKG_SIGN[@]}"} \
             "$WORK/zip/$FOLDER/$PKG_NAME" >/dev/null
ny_notarize "$WORK/zip/$FOLDER/$PKG_NAME"

# --- 3. Read-me, licences, guides, zip ------------------------------------------------------------------------
OPEN_STEP=""; N=1
if [[ -z "$NY_SIGNED" ]]; then
    N=2
    OPEN_STEP="2. macOS will probably say it \"can't be opened\" / \"Apple could not verify\" it.
   That's because this installer comes from a friend, not the App Store, and isn't
   signed with a paid Apple developer certificate. It's expected. Click \"Done\" (not
   \"Move to Trash\"), then:

     - Open System Settings > Privacy & Security
     - Scroll down to the Security section. You'll see a note about
       \"$PKG_NAME\" with an \"Open Anyway\" button. Click it.
     - Confirm with your password or Touch ID, then click \"Open Anyway\" again.

   (On older macOS versions you can instead right-click the .pkg > Open > Open.)

"
fi
cat > "$WORK/zip/$FOLDER/READ ME FIRST.txt" <<EOF
Ox and OxLite $VERSION - channel strips (Audio Unit effects) by NY
==================================================================

Ox: the full channel strip. OxLite: Ox's sound behind three faders.
One installer puts in both (or just one: see step $((N + 1))).

Requirements: a Mac with Apple Silicon (M1 or later), macOS 12 or later,
and an Audio Unit host such as Logic Pro or GarageBand.


INSTALL
-------
1. Double-click "$PKG_NAME".

$OPEN_STEP$((N + 1)). Follow the installer. It installs both Ox and OxLite; to install only one,
   click "Customize" at the Installation Type step and untick the other.
   It asks for your Mac's password because it installs for all users, into
   /Library/Audio/Plug-Ins/Components.

$((N + 2)). Quit Logic / GarageBand completely (Cmd-Q) if it was open, and reopen it.
   Logic checks new plug-ins on launch.


USE
---
On any audio, instrument or bus channel, click an empty Audio FX slot and choose:
    Audio Units > NY > Ox      (or OxLite)

Then open the guides (in this folder):
    "$GUIDE"     - the presets, QUICK mode and every section of Ox's panel
    "$LITE_GUIDE" - OxLite's source buttons, faders, meters, displays and presets

If one doesn't show up in Logic: Logic Pro > Settings > Plug-in Manager, find
"NY: Ox" or "NY: OxLite", and click "Reset & Rescan Selection".

Your own presets (SAVE in either window) are kept in
    ~/Library/Audio/Presets/NY/Ox
and open in both. Copy that folder to take them to another Mac.


CREDITS
-------
Ox and OxLite were created by Nir Yaniv.

They are built with MakeASound, the audio plug-in library by Eyal Amir, and his
libraries eacp (the window and its graphics), Miro, EADataStructures, ESIMD and
ResEmbed (MIT licence); Apple's AudioUnitSDK (Apache License 2.0); and NY's own
EffectsCore (every sound they make) and MeterViews (their meters and displays)
libraries. Their licence texts are in "Licenses.txt" in this folder.


UNINSTALL
---------
In Finder choose Go > Go to Folder..., type
    /Library/Audio/Plug-Ins/Components
and move "Ox.component" and / or "OxLite.component" to the Trash (it asks for
your password).
EOF

cp "$ROOT/docs/licenses.txt" "$WORK/zip/$FOLDER/Licenses.txt"
"$ROOT/Tools/make_guide.sh" "$WORK/zip/$FOLDER/$GUIDE"
"$ROOT/Tools/make_guide.sh" --lite "$WORK/zip/$FOLDER/$LITE_GUIDE"

rm -f "$DIST/$ZIP_NAME"
ditto -c -k --norsrc --noextattr --noacl --keepParent "$WORK/zip/$FOLDER" "$DIST/$ZIP_NAME"

# Every installer zip carries the installer, both guides and the licences.
ZIP_LIST="$(unzip -l "$DIST/$ZIP_NAME")"
for f in "$PKG_NAME" "$GUIDE" "$LITE_GUIDE" "Licenses.txt" "READ ME FIRST.txt"; do
    [[ "$ZIP_LIST" == *"$f"* ]] || { echo "error: \"$f\" is not in the zip" >&2; exit 1; }
done
# ... and the installer both plug-ins, each its own package (a choice in Customize)
pkgutil --expand "$WORK/zip/$FOLDER/$PKG_NAME" "$WORK/expanded"
for name in Ox OxLite; do
    PAYLOAD="$(lsbom -s "$WORK/expanded/${name}Component.pkg/Bom")"
    [[ "$PAYLOAD" == *"./$name.component/Contents/MacOS/$name"* ]] || { echo "error: the installer lacks $name" >&2; exit 1; }
done
[[ "$(grep -c '<choice id=' "$WORK/expanded/Distribution")" == 2 ]] || { echo "error: the installer should offer 2 choices" >&2; exit 1; }

# Keep only the newest installer: earlier Ox-*.zip (and the separate OxLite-*.zip of 0.9.1 .. 0.10.0) go to the
# Trash (recoverable), only after the new zip is checked. Other plug-ins' zips in the shared folder are never touched.
for old in "$DIST"/Ox-*.zip "$DIST"/OxLite-*.zip; do
    [[ -e "$old" && "$old" != "$DIST/$ZIP_NAME" ]] || continue
    name="$(basename "$old")"
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/${name%.zip} $(date +%H.%M.%S).zip"
    mv "$old" "$dest"
    echo "Moved $name to the Trash"
done

rm -rf "$WORK"
echo "Built $DIST/$ZIP_NAME"
