#!/bin/bash
# Builds ONE macOS installer (.pkg) for both plug-ins, Ox and OxLite (0.10.1, the owner's choice: one download),
# ready to send, that also installs both Getting Started guides, a read-me and the licences. (Modelled on Mug Synth's
# Tools/make_installer.sh. Until 0.17.2 it was a zip with these beside the .pkg.)
#
#   Tools/make_installer.sh [output-folder]          (run after Tools/build.sh)
#
# Output: <output-folder>/Ox-<version>-macOS-AppleSilicon.pkg
#         The output folder defaults to DEV/INSTALLERS (shared with the other NY plug-ins: only Ox's own installers
#         are touched there), otherwise the project's dist/ folder. A given folder must already exist. Once the new one
#         is built and checked, every earlier Ox / OxLite installer (.pkg, .zip) in the output folder goes to the Trash;
#         OX_TRASH_DIR overrides the Trash folder for one run.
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
#   3. make_guide   prints the Getting Started guide to PDF (Tools/make_guide.sh); with the read-me and the licences it
#                   goes to /Applications/NY Plug-ins (.github/ny_docs.sh), where the panel's "?" finds it.
#
# Signing (.github/apple_sign.sh): on a Mac with the Developer ID certificates, the plug-in and the package are signed and
# Apple checks the package. Elsewhere they are not, and the recipient approves the package once in System Settings >
# Privacy & Security (the download page explains how).

set -euo pipefail
export COPYFILE_DISABLE=1   # no "._" files (extended attributes) in the packages

. "$(dirname "$0")/paths.sh"          # ROOT, BUILD_DIR, COMPONENT, LITE_COMPONENT
check_build_dir
. "$ROOT/../.github/apple_sign.sh"  # NY_SIGNED, ny_sign_bundle, NY_PKG_SIGN, ny_notarize
. "$ROOT/../.github/ny_docs.sh"     # NY_DOCS_DIR, ny_docs_package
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
# The build must match CMakeLists.txt: otherwise (version bumped, not rebuilt) the installer would carry the old
# version's name and replace that release's real installer.
SOURCE_VERSION="$(sed -n 's/^project(Ox VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
if [[ "$VERSION" != "$SOURCE_VERSION" || "$LITE_VERSION" != "$SOURCE_VERSION" ]]; then
    echo "error: the built plug-ins are $VERSION / $LITE_VERSION but CMakeLists.txt says $SOURCE_VERSION - run Tools/build.sh first" >&2
    exit 1
fi
PKG_NAME="Ox-$VERSION-macOS-AppleSilicon.pkg"
GUIDE="Ox - Getting Started.pdf"
LITE_GUIDE="OxLite - Getting Started.pdf"

rm -rf "$WORK"
mkdir -p "$WORK/scripts" "$WORK/resources" "$DIST"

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

# --- 2. The guide, a read-me and the licences ---------------------------------------------------------------
cat > "$WORK/readme.txt" <<EOF
Ox and OxLite $VERSION - channel strips (Audio Unit effects) by NY
==================================================================

Ox: the full channel strip. OxLite: Ox's sound behind three faders.

Requirements: a Mac with Apple Silicon (M1 or later), macOS 12 or later,
and an Audio Unit host such as Logic Pro or GarageBand.


USE
---
If your music app was open during the installation, quit it completely (Cmd-Q)
and open it again.

On any audio, instrument or bus channel, click an empty Audio FX slot and choose:
    Audio Units > NY > Ox      (or OxLite)

Then open the guides, in this folder or with the small "?" in each window:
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
libraries. Their licence texts are in
the "Licences" folder here.


UNINSTALL
---------
In Finder choose Go > Go to Folder..., type
    /Library/Audio/Plug-Ins/Components
and move "Ox.component" and / or "OxLite.component" to the Trash (it asks for
your password).
Then move their files in this folder to the Trash.
EOF
"$ROOT/Tools/make_guide.sh" "$WORK/$GUIDE"
"$ROOT/Tools/make_guide.sh" --lite "$WORK/$LITE_GUIDE"
ny_docs_package Ox "$VERSION" com.ny.ox.docs "$WORK/OxDocs.pkg" "$WORK/readme.txt" "$ROOT/docs/licenses.txt" "$WORK/$GUIDE"
ny_docs_package OxLite "$VERSION" com.ny.oxlite.docs "$WORK/OxLiteDocs.pkg" "$WORK/readme.txt" "$ROOT/docs/licenses.txt" "$WORK/$LITE_GUIDE"

# --- 3. Product archive (the installer the user double-clicks) ----------------------------------------------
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
<p>The Getting Started guides go into <code>$NY_DOCS_DIR</code>.</p>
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
<p>The Getting Started guides are in <b>Applications &gt; NY Plug-ins</b>; the small <b>?</b> at the top of each window opens them too.</p>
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
        <pkg-ref id="com.ny.ox.docs"/>
    </choice>
    <choice id="oxlite" title="OxLite" description="Ox's sound behind three faders, with meters and live displays." start_selected="true">
        <pkg-ref id="com.ny.oxlite.component"/>
        <pkg-ref id="com.ny.oxlite.docs"/>
    </choice>
    <pkg-ref id="com.ny.ox.component" version="$VERSION">OxComponent.pkg</pkg-ref>
    <pkg-ref id="com.ny.ox.docs" version="$VERSION">OxDocs.pkg</pkg-ref>
    <pkg-ref id="com.ny.oxlite.component" version="$VERSION">OxLiteComponent.pkg</pkg-ref>
    <pkg-ref id="com.ny.oxlite.docs" version="$VERSION">OxLiteDocs.pkg</pkg-ref>
</installer-gui-script>
EOF

productbuild --distribution "$WORK/distribution.xml" \
             --resources "$WORK/resources" \
             --package-path "$WORK" \
             ${NY_PKG_SIGN[@]+"${NY_PKG_SIGN[@]}"} \
             "$WORK/$PKG_NAME" >/dev/null
ny_notarize "$WORK/$PKG_NAME"

# --- 4. Check it, then put it in the output folder ------------------------------------------------------------
pkgutil --expand "$WORK/$PKG_NAME" "$WORK/expanded"
for name in Ox OxLite; do
    PAYLOAD="$(lsbom -s "$WORK/expanded/${name}Component.pkg/Bom")"
    [[ "$PAYLOAD" == *"./$name.component/Contents/MacOS/$name"* ]] || { echo "error: the installer lacks $name" >&2; exit 1; }
    DOCS="$(lsbom -s "$WORK/expanded/${name}Docs.pkg/Bom")"
    for f in "$name - Getting Started.pdf" "$name - Read Me.txt" "Licences/$name - Licences.txt"; do
        [[ "$DOCS" == *"./$f"* ]] || { echo "error: the installer lacks \"$f\"" >&2; exit 1; }
    done
done
[[ "$(grep -c '<choice id=' "$WORK/expanded/Distribution")" == 2 ]] || { echo "error: the installer should offer 2 choices" >&2; exit 1; }
mv -f "$WORK/$PKG_NAME" "$DIST/$PKG_NAME"

# Keep only the newest installer: earlier ones go to the Trash (recoverable), only after the new one is checked.
for old in "$DIST"/Ox-*-macOS-AppleSilicon.pkg "$DIST"/Ox-*-macOS-AppleSilicon.zip "$DIST"/OxLite-*.zip; do
    [[ -e "$old" && "$old" != "$DIST/$PKG_NAME" ]] || continue
    name="$(basename "$old")"
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/$(date +%H.%M.%S) $name"
    mv "$old" "$dest"
    echo "Moved $name to the Trash"
done

rm -rf "$WORK"
echo "Built $DIST/$PKG_NAME"
