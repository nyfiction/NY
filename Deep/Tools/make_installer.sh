#!/bin/bash
# Builds Deep's macOS installer (.pkg) and zips it with a read-me, the licences and the Getting Started guide, ready to
# send. (Modelled on Ox's Tools/make_installer.sh.)
#
#   Tools/make_installer.sh [output-folder]          (run after Tools/build.sh)
#
# Output: <output-folder>/Deep-<version>-macOS-AppleSilicon.zip
#         The output folder defaults to DEV/INSTALLERS (shared with the other NY plug-ins: only Deep-*.zip is ever
#         touched there), otherwise the project's dist/ folder. A given folder must already exist. Once the new zip is
#         built and checked, every earlier Deep-*.zip in the output folder goes to the Trash; DEEP_TRASH_DIR overrides the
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
TRASH="${DEEP_TRASH_DIR:-$HOME/.Trash}"

[[ -d "$COMPONENT" ]] || { echo "error: $COMPONENT not found - run Tools/build.sh first" >&2; exit 1; }

VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"
# The build must match CMakeLists.txt: otherwise (version bumped, not rebuilt) the zip would carry the old version's
# name and replace that release's real installer.
SOURCE_VERSION="$(sed -n 's/^project(Deep VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
if [[ "$VERSION" != "$SOURCE_VERSION" ]]; then
    echo "error: the built plug-in is $VERSION but CMakeLists.txt says $SOURCE_VERSION - run Tools/build.sh first" >&2
    exit 1
fi
FOLDER="Deep $VERSION"
PKG_NAME="Deep $VERSION.pkg"
ZIP_NAME="Deep-$VERSION-macOS-AppleSilicon.zip"
GUIDE="Deep - Getting Started.pdf"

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
ditto "$COMPONENT" "$ROOTDIR/Deep.component"
xattr -cr "$ROOTDIR"          # no Finder / quarantine metadata in the payload
# Apple Silicon loads only signed code: sign the whole bundle, then verify strictly.
ny_sign_bundle "$ROOTDIR/Deep.component"
# The installer may otherwise "relocate": update a copy with the same bundle id found elsewhere on the disk (a
# developer's ~/Library copy) instead of installing into /Library. Turn that off.
pkgbuild --analyze --root "$ROOTDIR" "$WORK/Deep.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/Deep.plist"
pkgbuild --root "$ROOTDIR" \
         --component-plist "$WORK/Deep.plist" \
         --scripts "$WORK/scripts" \
         --identifier com.ny.deep.component \
         --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/Components" \
         "$WORK/DeepComponent.pkg" >/dev/null

# --- 2. Product archive (the installer the user double-clicks) ----------------------------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Deep $VERSION</h2>
<p><b>Deep</b> is a bass shaper by NY, as an Audio Unit effect: it follows every note of a bass line and gives it what
it lacks: fuller lows, smoother mids, even loudness. For bass guitar and other bass parts, sung
ones included.</p>
<p>This installs it into <code>/Library/Audio/Plug-Ins/Components</code> for all users. You will be asked for your
Mac's password.</p>
<p>Requires a Mac with Apple Silicon (M1 or later) and macOS 12 or later.</p>
<p style="color:#666">Created by Nir Yaniv. Built with MakeASound by Eyal Amir and his companion libraries, and
Apple's AudioUnitSDK.</p>
</body></html>
EOF

cat > "$WORK/resources/conclusion.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Deep is installed</h2>
<p>If your music app is open, quit it completely (Cmd-Q) and open it again.</p>
<p>Then add <b>NY &rarr; Deep</b> as an Audio Unit effect on the bass track. For bass guitar, choose a preset under
GUITAR.</p>
</body></html>
EOF

cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Deep $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions><os-version min="12.0"/></allowed-os-versions>
    </volume-check>
    <choices-outline>
        <line choice="deep"/>
    </choices-outline>
    <choice id="deep" title="Deep" description="The bass shaper." start_selected="true">
        <pkg-ref id="com.ny.deep.component"/>
    </choice>
    <pkg-ref id="com.ny.deep.component" version="$VERSION">DeepComponent.pkg</pkg-ref>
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
Deep $VERSION - a bass shaper (Audio Unit effect) by NY
=====================================================

Deep follows every note of a bass line and gives it what it lacks: fuller lows,
smoother mids, even loudness. For bass guitar and other bass parts, sung
ones included.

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
On the bass track, add an Audio Unit effect:  NY > Deep
For bass guitar, click the preset's name at the top and choose one under GUITAR.
For sung bass, start with Init, the preset it opens with.

Then open the guide (in this folder):
    "$GUIDE"  - the controls, the presets, MATCH

If Deep doesn't show up, ask your music app to rescan its plug-ins (or reset its
plug-in list).


CREDITS
-------
Deep was created by Nir Yaniv.

It is built with MakeASound, the audio plug-in library by Eyal Amir, and his
libraries eacp (the window and its graphics), Miro, EADataStructures, ESIMD and
ResEmbed (MIT licence); Apple's AudioUnitSDK (Apache License 2.0); and NY's own
EffectsCore (its sound), MeterViews (its meters) and PresetViews (its preset list)
libraries. Their licence texts are in "Licenses.txt" in this folder.


UNINSTALL
---------
In Finder choose Go > Go to Folder..., type
    /Library/Audio/Plug-Ins/Components
and move "Deep.component" to the Trash (it asks for your password).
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
PAYLOAD="$(lsbom -s "$WORK/expanded/DeepComponent.pkg/Bom")"
[[ "$PAYLOAD" == *"./Deep.component/Contents/MacOS/Deep"* ]] || { echo "error: the installer lacks Deep" >&2; exit 1; }

# Keep only the newest installer: earlier Deep-*.zip go to the Trash (recoverable), only after the new zip is checked.
for old in "$DIST"/Deep-*.zip; do
    [[ -e "$old" && "$old" != "$DIST/$ZIP_NAME" ]] || continue
    name="$(basename "$old")"
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/${name%.zip} $(date +%H.%M.%S).zip"
    mv "$old" "$dest"
    echo "Moved $name to the Trash"
done

rm -rf "$WORK"
echo "Built $DIST/$ZIP_NAME"
