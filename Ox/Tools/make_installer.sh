#!/bin/bash
# Builds a macOS installer (.pkg) for Ox and zips it with a read-me, the licences and the Getting Started guide,
# ready to send. (Modelled on Mug Synth's Tools/make_installer.sh.)
#
#   Tools/make_installer.sh [output-folder]          (run after Tools/build.sh)
#   Tools/make_installer.sh --lite [output-folder]   OxLite's (0.9.1): OxLite.component, its guide, OxLite-*.zip
#
# Output: <output-folder>/Ox-<version>-macOS-AppleSilicon.zip (OxLite: OxLite-<version>-...; Ox-*.zip and
#         OxLite-*.zip never touch each other)
#         The output folder defaults to DEV/INSTALLERS (shared with the other NY plug-ins: only Ox-*.zip is
#         ever touched there), otherwise the project's dist/ folder. A given folder must already exist.
#         Once the new zip is built and checked, every earlier Ox-*.zip in the output folder goes to the
#         Trash (as Mug's); OX_TRASH_DIR overrides the Trash folder for one run (tests).
#
# How it works:
#   1. pkgbuild     wraps Ox.component in a "component package" that installs it to
#                   /Library/Audio/Plug-Ins/Components (all users; asks for the Mac's password) and runs a
#                   postinstall script so macOS re-scans Audio Units.
#   2. productbuild wraps that in a "product archive": the installer app the user double-clicks (title,
#                   welcome and closing pages, Apple Silicon only, macOS 12 or later).
#   3. make_guide   prints the Getting Started guide to PDF (Tools/make_guide.sh); the zip must contain it.
#   4. ditto        zips the .pkg, read-me, licences and guide the way Finder would.
#
# The package is NOT signed with a Developer ID or notarized (no certificate on this Mac), so the recipient
# approves it once in System Settings > Privacy & Security (the read-me explains how).

set -euo pipefail

. "$(dirname "$0")/paths.sh"          # ROOT, BUILD_DIR, COMPONENT
check_build_dir
NAME="Ox"; IDENTIFIER="com.ny.ox"; GUIDE_FLAG=()
if [[ "${1:-}" == "--lite" ]]; then
    shift
    NAME="OxLite"; IDENTIFIER="com.ny.oxlite"; COMPONENT="$LITE_COMPONENT"; GUIDE_FLAG=(--lite)
fi
WORK="$BUILD_DIR/installer-$NAME"
if [[ $# -ge 1 ]]; then
    [[ -d "$1" ]] || { echo "error: output folder '$1' does not exist" >&2; exit 1; }
    DIST="$(cd "$1" && pwd)"
elif [[ -d "$ROOT/../INSTALLERS" ]]; then
    DIST="$(cd "$ROOT/../INSTALLERS" && pwd)"
else
    DIST="$ROOT/dist"
fi
TRASH="${OX_TRASH_DIR:-$HOME/.Trash}"

[[ -d "$COMPONENT" ]] || { echo "error: $COMPONENT not found - run Tools/build.sh first" >&2; exit 1; }

VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"
# The build must match CMakeLists.txt: otherwise (version bumped, not rebuilt) the zip would carry the old
# version's name and replace that release's real installer.
SOURCE_VERSION="$(sed -n 's/^project(Ox VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
if [[ "$VERSION" != "$SOURCE_VERSION" ]]; then
    echo "error: the built plug-in is $VERSION but CMakeLists.txt says $SOURCE_VERSION - run Tools/build.sh first" >&2
    exit 1
fi
FOLDER="$NAME $VERSION"
PKG_NAME="$NAME $VERSION.pkg"
ZIP_NAME="$NAME-$VERSION-macOS-AppleSilicon.zip"
GUIDE_NAME="$NAME - Getting Started.pdf"
if [[ "$NAME" == "OxLite" ]]; then
    ABOUT="A channel strip in three faders by NY, as an Audio Unit effect: choose Voice, Guitars, Bass or Drums and set
GATE, COMP and GAIN; meters and live displays show what it does. The full sound of Ox, with presets for each source."
    WHAT="the source buttons, the three faders, the meters and displays, and the presets"
    SOUND_CREDIT="every sound OxLite makes"
else
    ABOUT="A channel strip by NY, as an Audio Unit effect: filters, gate, four-band equaliser, compressor, drive,
limiter and output, with a three-fader QUICK mode and factory presets."
    WHAT="the presets, QUICK mode and every section of the panel"
    SOUND_CREDIT="every sound Ox makes"
fi

rm -rf "$WORK"
mkdir -p "$WORK/root" "$WORK/scripts" "$WORK/resources" "$WORK/zip/$FOLDER" "$DIST"

# --- 1. Component package ---------------------------------------------------------------------------------
ditto "$COMPONENT" "$WORK/root/$NAME.component"
xattr -cr "$WORK/root"          # no Finder / quarantine metadata in the payload

# Apple Silicon loads only signed code. Re-sign the whole bundle ad hoc ("-": no certificate) so the bundle is
# sealed, not only its binary, then verify strictly.
codesign --force --sign - --timestamp=none "$WORK/root/$NAME.component"
codesign --verify --deep --strict "$WORK/root/$NAME.component"

cat > "$WORK/scripts/postinstall" <<'EOF'
#!/bin/bash
# Make macOS forget its cached list of Audio Units so music apps see the new plug-in right away.
killall -9 AudioComponentRegistrar 2>/dev/null || true
exit 0
EOF
chmod 755 "$WORK/scripts/postinstall"

# The installer may otherwise "relocate": update a copy with the same bundle id found elsewhere on the disk
# (a developer's ~/Library copy) instead of installing into /Library. Turn that off.
pkgbuild --analyze --root "$WORK/root" "$WORK/component.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/component.plist"

pkgbuild --root "$WORK/root" \
         --component-plist "$WORK/component.plist" \
         --scripts "$WORK/scripts" \
         --identifier "$IDENTIFIER.component" \
         --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/Components" \
         "$WORK/${NAME}Component.pkg" >/dev/null

# --- 2. Product archive (the installer the user double-clicks) ----------------------------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>$NAME $VERSION</h2>
<p>$ABOUT</p>
<p>This installs <b>$NAME.component</b> into <code>/Library/Audio/Plug-Ins/Components</code> for all users.
You will be asked for your Mac's password.</p>
<p>Requires a Mac with Apple Silicon (M1 or later) and macOS 12 or later.</p>
<p style="color:#666">Created by Nir Yaniv. Built with MakeASound by Eyal Amir and his companion libraries,
and Apple's AudioUnitSDK.</p>
</body></html>
EOF

cat > "$WORK/resources/conclusion.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>$NAME is installed</h2>
<p>If Logic Pro or GarageBand is open, quit it completely (Cmd-Q) and open it again.</p>
<p>Then click an empty Audio FX slot on a channel and choose <b>Audio Units &rarr; NY &rarr; $NAME</b>.
The presets are in the bar at the top of $NAME's window.</p>
</body></html>
EOF

cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>$NAME $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions><os-version min="12.0"/></allowed-os-versions>
    </volume-check>
    <choices-outline><line choice="default"/></choices-outline>
    <choice id="default" title="$NAME">
        <pkg-ref id="$IDENTIFIER.component"/>
    </choice>
    <pkg-ref id="$IDENTIFIER.component" version="$VERSION">${NAME}Component.pkg</pkg-ref>
</installer-gui-script>
EOF

productbuild --distribution "$WORK/distribution.xml" \
             --resources "$WORK/resources" \
             --package-path "$WORK" \
             "$WORK/zip/$FOLDER/$PKG_NAME" >/dev/null

# --- 3. Read-me, licences, guide, zip ------------------------------------------------------------------------
cat > "$WORK/zip/$FOLDER/READ ME FIRST.txt" <<EOF
$NAME $VERSION - channel strip (Audio Unit effect) by NY
==================================================

Requirements: a Mac with Apple Silicon (M1 or later), macOS 12 or later,
and an Audio Unit host such as Logic Pro or GarageBand.


INSTALL
-------
1. Double-click "$PKG_NAME".

2. macOS will probably say it "can't be opened" / "Apple could not verify" it.
   That's because this installer comes from a friend, not the App Store, and isn't
   signed with a paid Apple developer certificate. It's expected. Click "Done" (not
   "Move to Trash"), then:

     - Open System Settings > Privacy & Security
     - Scroll down to the Security section. You'll see a note about
       "$PKG_NAME" with an "Open Anyway" button. Click it.
     - Confirm with your password or Touch ID, then click "Open Anyway" again.

   (On older macOS versions you can instead right-click the .pkg > Open > Open.)

3. Follow the installer. It asks for your Mac's password because it installs
   for all users, into /Library/Audio/Plug-Ins/Components.

4. Quit Logic / GarageBand completely (Cmd-Q) if it was open, and reopen it.
   Logic checks new plug-ins on launch.


USE
---
On any audio, instrument or bus channel, click an empty Audio FX slot and choose:
    Audio Units > NY > $NAME

Then open "$GUIDE_NAME" (in this folder): a short illustrated guide
to $WHAT.

If it doesn't show up in Logic: Logic Pro > Settings > Plug-in Manager, find
"NY: $NAME", and click "Reset & Rescan Selection".

Your own presets (SAVE in $NAME's window) are kept in
    ~/Library/Audio/Presets/NY/Ox
(shared by Ox and OxLite). Copy that folder to take them to another Mac.


CREDITS
-------
$NAME was created by Nir Yaniv.

It is built with MakeASound, the audio plug-in library by Eyal Amir, and his
libraries eacp (the window and its graphics), Miro, EADataStructures, ESIMD and
ResEmbed (MIT licence); Apple's AudioUnitSDK (Apache License 2.0); and NY's own
EffectsCore ($SOUND_CREDIT) and MeterViews (its meters and displays)
libraries. Their licence texts are in "Licenses.txt" in this folder.


UNINSTALL
---------
In Finder choose Go > Go to Folder..., type
    /Library/Audio/Plug-Ins/Components
and move "$NAME.component" to the Trash (it asks for your password).
EOF

cp "$ROOT/docs/licenses.txt" "$WORK/zip/$FOLDER/Licenses.txt"
"$ROOT/Tools/make_guide.sh" ${GUIDE_FLAG[@]+"${GUIDE_FLAG[@]}"} "$WORK/zip/$FOLDER/$GUIDE_NAME"

rm -f "$DIST/$ZIP_NAME"
ditto -c -k --norsrc --noextattr --noacl --keepParent "$WORK/zip/$FOLDER" "$DIST/$ZIP_NAME"

# Every installer zip carries the guide and the licences.
ZIP_LIST="$(unzip -l "$DIST/$ZIP_NAME")"
[[ "$ZIP_LIST" == *"$GUIDE_NAME"* ]] || { echo "error: the guide is not in the zip" >&2; exit 1; }
[[ "$ZIP_LIST" == *"Licenses.txt"* ]] || { echo "error: Licenses.txt is not in the zip" >&2; exit 1; }
[[ "$ZIP_LIST" == *"$PKG_NAME"* ]] || { echo "error: the installer is not in the zip" >&2; exit 1; }

# Keep only the newest Ox installer: earlier Ox-*.zip go to the Trash (recoverable), only after the new zip
# is checked. Other plug-ins' zips in the shared folder are never touched.
for old in "$DIST"/"$NAME"-*.zip; do
    [[ -e "$old" && "$old" != "$DIST/$ZIP_NAME" ]] || continue
    name="$(basename "$old")"
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/${name%.zip} $(date +%H.%M.%S).zip"
    mv "$old" "$dest"
    echo "Moved $name to the Trash"
done

rm -rf "$WORK"
echo "Built $DIST/$ZIP_NAME"
