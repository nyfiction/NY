#!/bin/bash
# Builds DeepMorph's macOS installer: one .pkg, ready to send, that also installs the Getting Started guide, a read-me and
# the licences. (Modelled on the other NY plug-ins'.)
#
#   Tools/make_installer.sh [output-folder]          (run after Tools/build.sh)
#
# Output: <output-folder>/DeepMorph-<version>-macOS-AppleSilicon.pkg
#         The output folder defaults to DEV/INSTALLERS (shared with the other NY plug-ins: only DeepMorph's own installers
#         are touched there), otherwise the project's dist/ folder. A given folder must already exist. Once the new one
#         is built and checked, every earlier DeepMorph installer (.pkg, .zip) in the output folder goes to the Trash;
#         DEEPMORPH_TRASH_DIR overrides the Trash folder for one run.
#
# How it works:
#   1. pkgbuild     wraps the plug-in in a component package that installs it to /Library/Audio/Plug-Ins/Components
#                   (all users; asks for the Mac's password) and makes macOS re-scan Audio Units afterwards.
#   2. productbuild wraps that in the installer the user double-clicks (title, welcome and closing pages, Apple
#                   Silicon only, macOS 12 or later).
#   3. make_guide   prints the Getting Started guide to PDF (Tools/make_guide.sh); with the read-me and the licences it
#                   goes to /Applications/NY Plug-ins (.github/ny_docs.sh), where the panel's "?" finds it.
#
# Signing (.github/apple_sign.sh): on a Mac with the Developer ID certificates, the plug-in and the package are signed and
# Apple checks the package. Elsewhere they are not, and the recipient approves the package once in System Settings >
# Privacy & Security (the download page explains how).

set -euo pipefail
export COPYFILE_DISABLE=1   # no "._" files (extended attributes) in the packages

. "$(dirname "$0")/paths.sh"          # ROOT, BUILD_DIR, COMPONENT
check_build_dir
. "$ROOT/../.github/apple_sign.sh"  # NY_SIGNED, ny_sign_bundle, NY_PKG_SIGN, ny_notarize
. "$ROOT/../.github/ny_docs.sh"     # NY_DOCS_DIR, ny_docs_package
# NY_COMPONENT=<bundle>: pack that plug-in instead of the last build (signing an already released version again).
COMPONENT="${NY_COMPONENT:-$COMPONENT}"
WORK="$BUILD_DIR/installer"
if [[ $# -ge 1 ]]; then
    [[ -d "$1" ]] || { echo "error: output folder '$1' does not exist" >&2; exit 1; }
    DIST="$(cd "$1" && pwd)"
elif [[ -d "$ROOT/../INSTALLERS" ]]; then
    DIST="$(cd "$ROOT/../INSTALLERS" && pwd)"
else
    DIST="$ROOT/dist"
fi
TRASH="${DEEPMORPH_TRASH_DIR:-$HOME/.Trash}"

[[ -d "$COMPONENT" ]] || { echo "error: $COMPONENT not found - run Tools/build.sh first" >&2; exit 1; }

VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"
# The build must match CMakeLists.txt: otherwise (version bumped, not rebuilt) the installer would carry the old version's
# name and replace that release's real installer.
SOURCE_VERSION="$(sed -n 's/^project(DeepMorph VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
if [[ "$VERSION" != "$SOURCE_VERSION" ]]; then
    echo "error: the built plug-in is $VERSION but CMakeLists.txt says $SOURCE_VERSION - run Tools/build.sh first" >&2
    exit 1
fi
PKG_NAME="DeepMorph-$VERSION-macOS-AppleSilicon.pkg"
GUIDE="DeepMorph - Getting Started.pdf"

rm -rf "$WORK"
mkdir -p "$WORK/scripts" "$WORK/resources" "$DIST"

cat > "$WORK/scripts/postinstall" <<'EOF'
#!/bin/bash
# Make macOS forget its cached list of Audio Units so music apps see the new plug-in right away.
killall -9 AudioComponentRegistrar 2>/dev/null || true
exit 0
EOF
chmod 755 "$WORK/scripts/postinstall"

# --- 1. The component package -------------------------------------------------------------------------------
ROOTDIR="$WORK/root"
mkdir -p "$ROOTDIR"
ditto "$COMPONENT" "$ROOTDIR/DeepMorph.component"
xattr -cr "$ROOTDIR"          # no Finder / quarantine metadata in the payload
# Apple Silicon loads only signed code: sign the whole bundle, then verify strictly.
ny_sign_bundle "$ROOTDIR/DeepMorph.component"
# The installer may otherwise "relocate": update a copy with the same bundle id found elsewhere on the disk (a
# developer's ~/Library copy) instead of installing into /Library. Turn that off.
pkgbuild --analyze --root "$ROOTDIR" "$WORK/DeepMorph.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/DeepMorph.plist"
pkgbuild --root "$ROOTDIR" \
         --component-plist "$WORK/DeepMorph.plist" \
         --scripts "$WORK/scripts" \
         --identifier com.ny.deepmorph.component \
         --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/Components" \
         "$WORK/DeepMorphComponent.pkg" >/dev/null

# --- 2. The guide, a read-me and the licences ---------------------------------------------------------------
cat > "$WORK/readme.txt" <<EOF
DeepMorph $VERSION - a live cycle shaper for single notes (Audio Unit effect) by NY
===========================================================================

DeepMorph takes every cycle of a sound as it comes in and draws it again in
another shape: a saw, a pulse, a sine; also an octave lower. It is for any
instrument that plays one note at a time, and for the voice. It adds no delay.

Requirements: a Mac with Apple Silicon (M1 or later), macOS 12 or later, and a
music app that loads Audio Unit effects.


USE
---
If your music app was open during the installation, quit it completely (Cmd-Q)
and open it again.

On a track with one instrument (or one voice) playing single notes, add an Audio
Unit effect:  NY > DeepMorph
Click the preset's name at the top to try the sounds. For playing live, set a
small buffer in your music app (64 or 128 samples).

Then open the guide, in this folder or with the small "?" in the window:
    "$GUIDE"  - the controls, the presets, MATCH

If DeepMorph doesn't show up, ask your music app to rescan its plug-ins (or reset its
plug-in list).


CREDITS
-------
DeepMorph was created by Nir Yaniv.

It is built with MakeASound, the audio plug-in library by Eyal Amir, and his
libraries eacp (the window and its graphics), Miro, EADataStructures, ESIMD and
ResEmbed (MIT licence); Apple's AudioUnitSDK (Apache License 2.0); and NY's own
EffectsCore (its sound), MeterViews (its meters) and PresetViews (its preset list)
libraries. Their licence texts are in
the "Licences" folder here.


UNINSTALL
---------
In Finder choose Go > Go to Folder..., type
    /Library/Audio/Plug-Ins/Components
and move "DeepMorph.component" to the Trash (it asks for your password).
Then move DeepMorph's files in this folder to the Trash.
EOF
"$ROOT/Tools/make_guide.sh" "$WORK/$GUIDE"
ny_docs_package DeepMorph "$VERSION" com.ny.deepmorph.docs "$WORK/DeepMorphDocs.pkg" "$WORK/readme.txt" "$ROOT/docs/licenses.txt" "$WORK/$GUIDE"

# --- 3. Product archive (the installer the user double-clicks) ----------------------------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>DeepMorph $VERSION</h2>
<p><b>DeepMorph</b> by NY, an Audio Unit effect, takes every cycle of a sound as it comes in and draws it again in another
shape, also an octave lower, with no added delay. For any instrument that plays one note at a time, and for the voice.</p>
<p>This installs it into <code>/Library/Audio/Plug-Ins/Components</code> for all users. You will be asked for your
Mac's password.</p>
<p>The Getting Started guide goes into <code>$NY_DOCS_DIR</code>.</p>
<p>Requires a Mac with Apple Silicon (M1 or later) and macOS 12 or later.</p>
<p style="color:#666">Created by Nir Yaniv. Built with MakeASound by Eyal Amir and his companion libraries, and
Apple's AudioUnitSDK.</p>
</body></html>
EOF

cat > "$WORK/resources/conclusion.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>DeepMorph is installed</h2>
<p>If your music app is open, quit it completely (Cmd-Q) and open it again.</p>
<p>Then add <b>NY &rarr; DeepMorph</b> as an Audio Unit effect on a track with single notes, and play.</p>
<p>The Getting Started guide is in <b>Applications &gt; NY Plug-ins</b>; the small <b>?</b> at the top of DeepMorph's window opens it too.</p>
</body></html>
EOF

cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>DeepMorph $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions><os-version min="12.0"/></allowed-os-versions>
    </volume-check>
    <choices-outline>
        <line choice="deepmorph"/>
    </choices-outline>
    <choice id="deepmorph" title="DeepMorph" description="The live cycle shaper." start_selected="true">
        <pkg-ref id="com.ny.deepmorph.component"/>
        <pkg-ref id="com.ny.deepmorph.docs"/>
    </choice>
    <pkg-ref id="com.ny.deepmorph.component" version="$VERSION">DeepMorphComponent.pkg</pkg-ref>
    <pkg-ref id="com.ny.deepmorph.docs" version="$VERSION">DeepMorphDocs.pkg</pkg-ref>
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
for name in DeepMorph; do
    PAYLOAD="$(lsbom -s "$WORK/expanded/${name}Component.pkg/Bom")"
    [[ "$PAYLOAD" == *"./$name.component/Contents/MacOS/$name"* ]] || { echo "error: the installer lacks $name" >&2; exit 1; }
    DOCS="$(lsbom -s "$WORK/expanded/${name}Docs.pkg/Bom")"
    for f in "$name - Getting Started.pdf" "$name - Read Me.txt" "Licences/$name - Licences.txt"; do
        [[ "$DOCS" == *"./$f"* ]] || { echo "error: the installer lacks \"$f\"" >&2; exit 1; }
    done
done
mv -f "$WORK/$PKG_NAME" "$DIST/$PKG_NAME"

# Keep only the newest installer: earlier ones go to the Trash (recoverable), only after the new one is checked.
for old in "$DIST"/DeepMorph-*-macOS-AppleSilicon.pkg "$DIST"/DeepMorph-*-macOS-AppleSilicon.zip; do
    [[ -e "$old" && "$old" != "$DIST/$PKG_NAME" ]] || continue
    name="$(basename "$old")"
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/$(date +%H.%M.%S) $name"
    mv "$old" "$dest"
    echo "Moved $name to the Trash"
done

rm -rf "$WORK"
echo "Built $DIST/$PKG_NAME"
