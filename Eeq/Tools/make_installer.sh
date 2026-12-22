#!/bin/bash
# Builds Eeq's macOS installer (.pkg) and zips it with a read-me, the licences and the Getting Started guide, ready to
# send. (Modelled on Ox's Tools/make_installer.sh.)
#
#   Tools/make_installer.sh [output-folder]          (run after Tools/build.sh)
#
# Output: <output-folder>/Eeq-<version>-macOS-AppleSilicon.zip
#         The output folder defaults to DEV/INSTALLERS (shared with the other NY plug-ins: only Eeq-*.zip is ever
#         touched there), otherwise the project's dist/ folder. A given folder must already exist. Once the new zip is
#         built and checked, every earlier Eeq-*.zip in the output folder goes to the Trash; EEQ_TRASH_DIR overrides the
#         Trash folder for one run.
#
# How it works:
#   1. pkgbuild     wraps the plug-in in a component package that installs it to /Library/Audio/Plug-Ins/Components
#                   (all users; asks for the Mac's password) and makes macOS re-scan Audio Units afterwards.
#   2. productbuild wraps that in the installer the user double-clicks (title, welcome and closing pages, Apple
#                   Silicon only, macOS 12 or later).
#   3. make_guide   prints the Getting Started guide to PDF (Tools/make_guide.sh); the zip must contain it.
#   4. ditto        zips the .pkg, read-me, licences and guide the way Finder would.
#
# Signing (.github/apple_sign.sh): on a Mac with the Developer ID certificates, the plug-in and the package are signed and
# Apple checks the package. Elsewhere they are not, and the recipient approves the package once in System Settings >
# Privacy & Security (the read-me explains how).

set -euo pipefail

. "$(dirname "$0")/paths.sh"          # ROOT, BUILD_DIR, COMPONENT
check_build_dir
. "$ROOT/../.github/apple_sign.sh"  # NY_SIGNED, ny_sign_bundle, NY_PKG_SIGN, ny_notarize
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
TRASH="${EEQ_TRASH_DIR:-$HOME/.Trash}"

[[ -d "$COMPONENT" ]] || { echo "error: $COMPONENT not found - run Tools/build.sh first" >&2; exit 1; }

VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"
# The build must match CMakeLists.txt: otherwise (version bumped, not rebuilt) the zip would carry the old version's
# name and replace that release's real installer.
SOURCE_VERSION="$(sed -n 's/^project(Eeq VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
if [[ "$VERSION" != "$SOURCE_VERSION" ]]; then
    echo "error: the built plug-in is $VERSION but CMakeLists.txt says $SOURCE_VERSION - run Tools/build.sh first" >&2
    exit 1
fi
FOLDER="Eeq $VERSION"
PKG_NAME="Eeq $VERSION.pkg"
ZIP_NAME="Eeq-$VERSION-macOS-AppleSilicon.zip"
GUIDE="Eeq - Getting Started.pdf"

rm -rf "$WORK"
mkdir -p "$WORK/scripts" "$WORK/resources" "$WORK/zip/$FOLDER" "$DIST"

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
ditto "$COMPONENT" "$ROOTDIR/Eeq.component"
xattr -cr "$ROOTDIR"          # no Finder / quarantine metadata in the payload
# Apple Silicon loads only signed code: sign the whole bundle, then verify strictly.
ny_sign_bundle "$ROOTDIR/Eeq.component"
# The installer may otherwise "relocate": update a copy with the same bundle id found elsewhere on the disk (a
# developer's ~/Library copy) instead of installing into /Library. Turn that off.
pkgbuild --analyze --root "$ROOTDIR" "$WORK/Eeq.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/Eeq.plist"
pkgbuild --root "$ROOTDIR" \
         --component-plist "$WORK/Eeq.plist" \
         --scripts "$WORK/scripts" \
         --identifier com.ny.eeq.component \
         --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/Components" \
         "$WORK/EeqComponent.pkg" >/dev/null

# --- 2. Product archive (the installer the user double-clicks) ----------------------------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Eeq $VERSION</h2>
<p><b>Eeq</b> is a resonance EQ by NY, as an Audio Unit effect: press LEARN, play the part, and it finds the
frequencies that ring, whistle, box or muddy the sound and sets narrow cuts on them, up to twelve bands. Each band
can also be set by hand, static or dynamic, with a high-pass and a low-pass filter before them.</p>
<p>This installs it into <code>/Library/Audio/Plug-Ins/Components</code> for all users. You will be asked for your
Mac's password.</p>
<p>Requires a Mac with Apple Silicon (M1 or later) and macOS 12 or later.</p>
<p style="color:#666">Created by Nir Yaniv. Built with MakeASound by Eyal Amir and his companion libraries, and
Apple's AudioUnitSDK.</p>
</body></html>
EOF

cat > "$WORK/resources/conclusion.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Eeq is installed</h2>
<p>If your music app is open, quit it completely (Cmd-Q) and open it again.</p>
<p>Then add <b>NY &rarr; Eeq</b> as an Audio Unit effect on a track. Its window starts LEARN the first time it opens:
play the part.</p>
</body></html>
EOF

cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Eeq $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions><os-version min="12.0"/></allowed-os-versions>
    </volume-check>
    <choices-outline>
        <line choice="eeq"/>
    </choices-outline>
    <choice id="eeq" title="Eeq" description="The resonance EQ." start_selected="true">
        <pkg-ref id="com.ny.eeq.component"/>
    </choice>
    <pkg-ref id="com.ny.eeq.component" version="$VERSION">EeqComponent.pkg</pkg-ref>
</installer-gui-script>
EOF

productbuild --distribution "$WORK/distribution.xml" \
             --resources "$WORK/resources" \
             --package-path "$WORK" \
             ${NY_PKG_SIGN[@]+"${NY_PKG_SIGN[@]}"} \
             "$WORK/zip/$FOLDER/$PKG_NAME" >/dev/null
ny_notarize "$WORK/zip/$FOLDER/$PKG_NAME"

# --- 3. Read-me, licences, guide, zip -------------------------------------------------------------------------
OPEN_STEP=""; N=1
if [[ -z "$NY_SIGNED" ]]; then
    N=2
    OPEN_STEP="2. macOS will probably say it \"can't be opened\" / \"Apple could not verify\" it.
   That's because this installer isn't signed with a paid Apple developer
   certificate. It's expected. Click \"Done\" (not \"Move to Trash\"), then:

     - Open System Settings > Privacy & Security
     - Scroll down to the Security section. You'll see a note about
       \"$PKG_NAME\" with an \"Open Anyway\" button. Click it.
     - Confirm with your password or Touch ID, then click \"Open Anyway\" again.

   (On older macOS versions you can instead right-click the .pkg > Open > Open.)

"
fi
cat > "$WORK/zip/$FOLDER/READ ME FIRST.txt" <<EOF
Eeq $VERSION - a resonance EQ (Audio Unit effect) by NY
======================================================

Press LEARN, play the part: Eeq finds the frequencies that ring, whistle, box or
muddy the sound, and sets narrow cuts on them.

Requirements: a Mac with Apple Silicon (M1 or later), macOS 12 or later, and a
music app that loads Audio Unit effects.


INSTALL
-------
1. Double-click "$PKG_NAME".

$OPEN_STEP$((N + 1)). Follow the installer. It asks for your Mac's password because it installs
   for all users, into /Library/Audio/Plug-Ins/Components.

$((N + 2)). If your music app was open, quit it completely (Cmd-Q) and open it again.


USE
---
On a track or bus, add an Audio Unit effect:  NY > Eeq
Its window starts LEARN the first time it opens: play the part, and Eeq stops
listening by itself and sets its bands.

Then open the guide (in this folder):
    "$GUIDE"  - LEARN, LEARN ALL, the bands, the filters and MAIN

If Eeq doesn't show up, ask your music app to rescan its plug-ins (or reset its
plug-in list).


CREDITS
-------
Eeq was created by Nir Yaniv.

It is built with MakeASound, the audio plug-in library by Eyal Amir, and his
libraries eacp (the window and its graphics), Miro, EADataStructures, ESIMD and
ResEmbed (MIT licence); Apple's AudioUnitSDK (Apache License 2.0); and NY's own
EffectsCore (its sound), ResonanceScan (what LEARN hears), MeterViews (its graph)
and InstanceLink libraries. Their licence texts are in "Licenses.txt" in this
folder.


UNINSTALL
---------
In Finder choose Go > Go to Folder..., type
    /Library/Audio/Plug-Ins/Components
and move "Eeq.component" to the Trash (it asks for your password).
EOF

cp "$ROOT/docs/licenses.txt" "$WORK/zip/$FOLDER/Licenses.txt"
"$ROOT/Tools/make_guide.sh" "$WORK/zip/$FOLDER/$GUIDE"

rm -f "$DIST/$ZIP_NAME"
ditto -c -k --norsrc --noextattr --noacl --keepParent "$WORK/zip/$FOLDER" "$DIST/$ZIP_NAME"

# The zip carries the installer, the guide and the licences; the installer the plug-in.
ZIP_LIST="$(unzip -l "$DIST/$ZIP_NAME")"
for f in "$PKG_NAME" "$GUIDE" "Licenses.txt" "READ ME FIRST.txt"; do
    [[ "$ZIP_LIST" == *"$f"* ]] || { echo "error: \"$f\" is not in the zip" >&2; exit 1; }
done
pkgutil --expand "$WORK/zip/$FOLDER/$PKG_NAME" "$WORK/expanded"
PAYLOAD="$(lsbom -s "$WORK/expanded/EeqComponent.pkg/Bom")"
[[ "$PAYLOAD" == *"./Eeq.component/Contents/MacOS/Eeq"* ]] || { echo "error: the installer lacks Eeq" >&2; exit 1; }

# Keep only the newest installer: earlier Eeq-*.zip go to the Trash (recoverable), only after the new zip is checked.
for old in "$DIST"/Eeq-*.zip; do
    [[ -e "$old" && "$old" != "$DIST/$ZIP_NAME" ]] || continue
    name="$(basename "$old")"
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/${name%.zip} $(date +%H.%M.%S).zip"
    mv "$old" "$dest"
    echo "Moved $name to the Trash"
done

rm -rf "$WORK"
echo "Built $DIST/$ZIP_NAME"
