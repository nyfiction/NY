#!/bin/bash
# Builds DeepFuzz's macOS installer (.pkg) and zips it with a read-me, the licences and the Getting Started guide, ready to
# send. (Modelled on Ox's Tools/make_installer.sh.)
#
#   Tools/make_installer.sh [output-folder]          (run after Tools/build.sh)
#
# Output: <output-folder>/DeepFuzz-<version>-macOS-AppleSilicon.zip
#         The output folder defaults to DEV/INSTALLERS (shared with the other NY plug-ins: only DeepFuzz-*.zip is ever
#         touched there), otherwise the project's dist/ folder. A given folder must already exist. Once the new zip is
#         built and checked, every earlier DeepFuzz-*.zip in the output folder goes to the Trash; DEEPFUZZ_TRASH_DIR overrides the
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
TRASH="${DEEPFUZZ_TRASH_DIR:-$HOME/.Trash}"

[[ -d "$COMPONENT" ]] || { echo "error: $COMPONENT not found - run Tools/build.sh first" >&2; exit 1; }

VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"
# The build must match CMakeLists.txt: otherwise (version bumped, not rebuilt) the zip would carry the old version's
# name and replace that release's real installer.
SOURCE_VERSION="$(sed -n 's/^project(DeepFuzz VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
if [[ "$VERSION" != "$SOURCE_VERSION" ]]; then
    echo "error: the built plug-in is $VERSION but CMakeLists.txt says $SOURCE_VERSION - run Tools/build.sh first" >&2
    exit 1
fi
FOLDER="DeepFuzz $VERSION"
PKG_NAME="DeepFuzz $VERSION.pkg"
ZIP_NAME="DeepFuzz-$VERSION-macOS-AppleSilicon.zip"
GUIDE="DeepFuzz - Getting Started.pdf"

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
ditto "$COMPONENT" "$ROOTDIR/DeepFuzz.component"
xattr -cr "$ROOTDIR"          # no Finder / quarantine metadata in the payload
# Apple Silicon loads only signed code: sign the whole bundle, then verify strictly.
ny_sign_bundle "$ROOTDIR/DeepFuzz.component"
# The installer may otherwise "relocate": update a copy with the same bundle id found elsewhere on the disk (a
# developer's ~/Library copy) instead of installing into /Library. Turn that off.
pkgbuild --analyze --root "$ROOTDIR" "$WORK/DeepFuzz.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/DeepFuzz.plist"
pkgbuild --root "$ROOTDIR" \
         --component-plist "$WORK/DeepFuzz.plist" \
         --scripts "$WORK/scripts" \
         --identifier com.ny.deepfuzz.component \
         --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/Components" \
         "$WORK/DeepFuzzComponent.pkg" >/dev/null

# --- 2. Product archive (the installer the user double-clicks) ----------------------------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>DeepFuzz $VERSION</h2>
<p><b>DeepFuzz</b> is a live synth fuzz for bass guitar by NY, as an Audio Unit effect: your clean low end, a synth that
follows your notes, and a fuzz, mixed as you like, with no added delay.</p>
<p>This installs it into <code>/Library/Audio/Plug-Ins/Components</code> for all users. You will be asked for your
Mac's password.</p>
<p>Requires a Mac with Apple Silicon (M1 or later) and macOS 12 or later.</p>
<p style="color:#666">Created by Nir Yaniv. Built with MakeASound by Eyal Amir and his companion libraries, and
Apple's AudioUnitSDK.</p>
</body></html>
EOF

cat > "$WORK/resources/conclusion.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>DeepFuzz is installed</h2>
<p>If your music app is open, quit it completely (Cmd-Q) and open it again.</p>
<p>Then add <b>NY &rarr; DeepFuzz</b> as an Audio Unit effect on the bass track, and play.</p>
</body></html>
EOF

cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>DeepFuzz $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions><os-version min="12.0"/></allowed-os-versions>
    </volume-check>
    <choices-outline>
        <line choice="deepfuzz"/>
    </choices-outline>
    <choice id="deepfuzz" title="DeepFuzz" description="The synth fuzz for bass." start_selected="true">
        <pkg-ref id="com.ny.deepfuzz.component"/>
    </choice>
    <pkg-ref id="com.ny.deepfuzz.component" version="$VERSION">DeepFuzzComponent.pkg</pkg-ref>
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
DeepFuzz $VERSION - a live synth fuzz for bass (Audio Unit effect) by NY
===================================================================

DeepFuzz turns a bass guitar into a tight, synth-like fuzz bass as you play: your
clean low end, a synth that follows your notes, and a fuzz, mixed as you like.
It adds no delay.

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
On the bass track, add an Audio Unit effect:  NY > DeepFuzz
Click the preset's name at the top to try the sounds. For playing live, set a
small buffer in your music app (64 or 128 samples).

Then open the guide (in this folder):
    "$GUIDE"  - the controls, the presets, MATCH

If DeepFuzz doesn't show up, ask your music app to rescan its plug-ins (or reset its
plug-in list).


CREDITS
-------
DeepFuzz was created by Nir Yaniv.

It is built with MakeASound, the audio plug-in library by Eyal Amir, and his
libraries eacp (the window and its graphics), Miro, EADataStructures, ESIMD and
ResEmbed (MIT licence); Apple's AudioUnitSDK (Apache License 2.0); and NY's own
EffectsCore (its sound), MeterViews (its meters) and PresetViews (its preset list)
libraries. Their licence texts are in "Licenses.txt" in this folder.


UNINSTALL
---------
In Finder choose Go > Go to Folder..., type
    /Library/Audio/Plug-Ins/Components
and move "DeepFuzz.component" to the Trash (it asks for your password).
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
PAYLOAD="$(lsbom -s "$WORK/expanded/DeepFuzzComponent.pkg/Bom")"
[[ "$PAYLOAD" == *"./DeepFuzz.component/Contents/MacOS/DeepFuzz"* ]] || { echo "error: the installer lacks DeepFuzz" >&2; exit 1; }

# Keep only the newest installer: earlier DeepFuzz-*.zip go to the Trash (recoverable), only after the new zip is checked.
for old in "$DIST"/DeepFuzz-*.zip; do
    [[ -e "$old" && "$old" != "$DIST/$ZIP_NAME" ]] || continue
    name="$(basename "$old")"
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/${name%.zip} $(date +%H.%M.%S).zip"
    mv "$old" "$dest"
    echo "Moved $name to the Trash"
done

rm -rf "$WORK"
echo "Built $DIST/$ZIP_NAME"
