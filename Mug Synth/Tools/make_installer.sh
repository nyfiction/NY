#!/bin/bash
# Builds the macOS installer for Mug Synth: one .pkg, ready to send, that also installs the Getting Started guide, a
# read-me and the licences. (Until 1.6.4 it was a zip with these beside the .pkg.)
#
#   Tools/make_installer.sh [output-folder]     (run after building the plugin in Release)
#
# Output: <output-folder>/MugSynth-<version>-macOS-AppleSilicon.pkg
#         The output folder defaults to DEV/INSTALLERS (next to the project) when it exists,
#         otherwise to the project's dist/ folder. A given folder must already exist.
#         Once the new one is built and checked, every earlier Mug Synth installer (.pkg, .zip) in the output folder goes
#         to the Trash (user's rule, 2026-12-10); MUG_TRASH_DIR overrides the Trash folder for one run (tests).
#
# How it works:
#   1. pkgbuild     wraps the .component in a "component package" that installs it to
#                   /Library/Audio/Plug-Ins/Components (all users; asks for an admin password)
#                   and runs a postinstall script so macOS re-scans Audio Units.
#   2. productbuild wraps that in a "product archive": the friendly installer app experience
#                   (title, welcome page, Apple-Silicon-only and macOS 12+ checks).
#   3. make_guide   prints the Getting Started guide (usage only) to PDF, from docs/guide and this build's screenshots;
#                   with the read-me and the licences it goes to /Applications/NY Plug-ins (.github/ny_docs.sh), where
#                   the panel's "?" finds it.
#
# Signing (.github/apple_sign.sh): on a Mac with the Developer ID certificates everything is signed and Apple checks the
# package. Elsewhere it is not, and the recipient approves it once in System Settings > Privacy & Security (the download
# page explains how).

set -euo pipefail
export COPYFILE_DISABLE=1   # no "._" files (extended attributes) in the packages

. "$(dirname "$0")/paths.sh"          # ROOT, BUILD_DIR, COMPONENT (build folder outside Google Drive)
. "$ROOT/../.github/apple_sign.sh"  # NY_SIGNED, ny_sign_bundle, NY_PKG_SIGN, ny_notarize
. "$ROOT/../.github/ny_docs.sh"     # NY_DOCS_DIR, ny_docs_package
WORK="$BUILD_DIR/installer"
if [[ $# -ge 1 ]]; then
    [[ -d "$1" ]] || { echo "error: output folder '$1' does not exist" >&2; exit 1; }
    DIST="$(cd "$1" && pwd)"
elif [[ -d "$ROOT/../INSTALLERS" ]]; then
    DIST="$(cd "$ROOT/../INSTALLERS" && pwd)"
else
    DIST="$ROOT/dist"
fi
TRASH="${MUG_TRASH_DIR:-$HOME/.Trash}"   # override for one run (e.g. a test)
IDENTIFIER="com.ny.mugsynth"

if [[ ! -d "$COMPONENT" ]]; then
    echo "error: $COMPONENT not found - run Tools/build.sh first" >&2
    exit 1
fi

VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"

# The build must match CMakeLists.txt's version. Otherwise (version bumped, not rebuilt) the installer
# would carry the old name and overwrite that release's real installer (happened on 2026-11-28).
SOURCE_VERSION="$(sed -n 's/^project(MugSynth VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
if [[ "$VERSION" != "$SOURCE_VERSION" ]]; then
    echo "error: the built plug-in is $VERSION but CMakeLists.txt says $SOURCE_VERSION - run Tools/build.sh first" >&2
    exit 1
fi
PKG_NAME="MugSynth-$VERSION-macOS-AppleSilicon.pkg"
GUIDE="Mug Synth - Getting Started.pdf"

rm -rf "$WORK"
mkdir -p "$WORK/root" "$WORK/scripts" "$WORK/resources" "$DIST"

# --- 1. Component package ---------------------------------------------------------------
ditto "$COMPONENT" "$WORK/root/Mug Synth.component"
xattr -cr "$WORK/root"          # drop Finder/quarantine metadata from the payload

# Apple Silicon only loads signed code: sign the whole bundle, not only its binary, then verify strictly.
ny_sign_bundle "$WORK/root/Mug Synth.component"

cat > "$WORK/scripts/postinstall" <<'EOF'
#!/bin/bash
# Make macOS forget its cached list of Audio Units so hosts see Mug Synth right away.
killall -9 AudioComponentRegistrar 2>/dev/null || true
exit 0
EOF
chmod 755 "$WORK/scripts/postinstall"

# By default the installer may "relocate" a bundle: if it finds the same bundle ID anywhere
# else on disk it updates that copy instead. Turn that off so it always lands in /Library.
pkgbuild --analyze --root "$WORK/root" "$WORK/component.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/component.plist"

pkgbuild --root "$WORK/root" \
         --component-plist "$WORK/component.plist" \
         --scripts "$WORK/scripts" \
         --identifier "$IDENTIFIER.component" \
         --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/Components" \
         "$WORK/MugSynthComponent.pkg"

# --- 2. The guide, a read-me and the licences ---------------------------------------------
cat > "$WORK/readme.txt" <<EOF
Mug Synth $VERSION - stereo analog-style synthesizer (Audio Unit) by NY
=====================================================================

Requirements: a Mac with Apple Silicon (M1 or later), macOS 12 or later,
and an Audio Unit host such as Logic Pro or GarageBand.


USE
---
If Logic / GarageBand was open during the installation, quit it completely (Cmd-Q)
and open it again.

Create a Software Instrument track and choose:
    AU Instruments > NY > Mug Synth

Then open "Mug Synth - Getting Started.pdf" (in this folder, or with the small "?" at the
top right of Mug Synth's window): a short illustrated guide to
the presets, every section of the panel, playing with velocity and aftertouch (including
MPE keyboards), the Stereo Field and the drum sounds.

If it doesn't show up in Logic: Logic Pro > Settings > Plug-in Manager, find
"NY: Mug Synth", and click "Reset & Rescan Selection".


CREDITS
-------
Mug Synth was created by Nir Yaniv.

It is built with MakeASound, the audio plug-in library by Eyal Amir, and his
libraries eacp (the window and its graphics), Miro, EADataStructures, ESIMD and
ResEmbed (MIT licence); Apple's AudioUnitSDK (Apache License 2.0); and NY's own
EffectsCore (filters and stereo effects) and PerKeyPressure (per-key aftertouch)
libraries. Their licence texts are in the "Licences" folder here.


UNINSTALL
---------
In Finder choose Go > Go to Folder..., type
    /Library/Audio/Plug-Ins/Components
and move "Mug Synth.component" to the Trash (it asks for your password).
Then move Mug Synth's files in this folder to the Trash.
EOF
"$ROOT/Tools/make_guide.sh" "$WORK/$GUIDE"
# (the libraries' licences ask that their notices travel with the plug-in)
ny_docs_package "Mug Synth" "$VERSION" "$IDENTIFIER.docs" "$WORK/MugSynthDocs.pkg" "$WORK/readme.txt" "$ROOT/docs/licenses.txt" "$WORK/$GUIDE"

# --- 3. Product archive (the installer the user double-clicks) ----------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Mug Synth $VERSION</h2>
<p>A stereo, dual-chain analog-style synthesizer by NY, as an Audio Unit instrument.</p>
<p>This installs <b>Mug Synth.component</b> into <code>/Library/Audio/Plug-Ins/Components</code>
for all users, and its Getting Started guide into <code>$NY_DOCS_DIR</code>. You will be asked for your Mac's password.</p>
<p>Requires a Mac with Apple Silicon (M1 or later) and macOS 12 or later.</p>
<p style="color:#666">Created by Nir Yaniv. Built with MakeASound by Eyal Amir and his companion libraries,
and Apple's AudioUnitSDK.</p>
</body></html>
EOF

cat > "$WORK/resources/conclusion.html" <<'EOF'
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Mug Synth is installed</h2>
<p>If Logic Pro or GarageBand is open, quit it completely (Cmd-Q) and open it again.</p>
<p>Then create a Software Instrument track and choose
<b>AU Instruments &rarr; NY &rarr; Mug Synth</b>. Presets are in the plugin's PRESET menu.</p>
<p>The Getting Started guide is in <b>Applications &gt; NY Plug-ins</b>; the small <b>?</b> at the top right of
Mug Synth's window opens it too.</p>
</body></html>
EOF

cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Mug Synth $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions><os-version min="12.0"/></allowed-os-versions>
    </volume-check>
    <choices-outline><line choice="default"/></choices-outline>
    <choice id="default" title="Mug Synth">
        <pkg-ref id="$IDENTIFIER.component"/>
        <pkg-ref id="$IDENTIFIER.docs"/>
    </choice>
    <pkg-ref id="$IDENTIFIER.component" version="$VERSION">MugSynthComponent.pkg</pkg-ref>
    <pkg-ref id="$IDENTIFIER.docs" version="$VERSION">MugSynthDocs.pkg</pkg-ref>
</installer-gui-script>
EOF

productbuild --distribution "$WORK/distribution.xml" \
             --resources "$WORK/resources" \
             --package-path "$WORK" \
             ${NY_PKG_SIGN[@]+"${NY_PKG_SIGN[@]}"} \
             "$WORK/$PKG_NAME"
ny_notarize "$WORK/$PKG_NAME"

# --- 4. Check it, then put it in the output folder ----------------------------------------
pkgutil --expand "$WORK/$PKG_NAME" "$WORK/expanded"
PAYLOAD="$(lsbom -s "$WORK/expanded/MugSynthComponent.pkg/Bom")"
[[ "$PAYLOAD" == *"./Mug Synth.component/Contents/MacOS/Mug Synth"* ]] || { echo "error: the installer lacks Mug Synth" >&2; exit 1; }
DOCS="$(lsbom -s "$WORK/expanded/MugSynthDocs.pkg/Bom")"
for f in "$GUIDE" "Mug Synth - Read Me.txt" "Licences/Mug Synth - Licences.txt"; do
    [[ "$DOCS" == *"./$f"* ]] || { echo "error: the installer lacks \"$f\"" >&2; exit 1; }
done
mv -f "$WORK/$PKG_NAME" "$DIST/$PKG_NAME"

# Keep only the newest installer: earlier ones go to the Trash (recoverable), only after the new one is checked.
for old in "$DIST"/MugSynth-*-macOS-AppleSilicon.pkg "$DIST"/MugSynth-*-macOS-AppleSilicon.zip; do
    [[ -e "$old" && "$old" != "$DIST/$PKG_NAME" ]] || continue
    name="$(basename "$old")"
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/$(date +%H.%M.%S) $name"
    mv "$old" "$dest"
    echo "Moved $name to the Trash"
done

# The staging folder is only needed while building.
rm -rf "$WORK"

echo "Built $DIST/$PKG_NAME"

# Publishing to GitHub Releases is NOT automatic (user's rule, 2026-12-06): after a successful build Claude asks the
# user, and publishes only when they choose "Publish".
echo "Not published. To publish this version: tag mug-v$VERSION, push main and the tag, then run .github/mac_release.sh mug in DEV (this Mac builds the Mac installer, GitHub the Windows one)"
