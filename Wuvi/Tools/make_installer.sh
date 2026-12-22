#!/bin/bash
# Builds the macOS installer for Wuvi: one .pkg, ready to send. The Getting Started guide and the licence notices are
# inside the app (Contents/Resources); the "?" in its window opens the guide. (It used to be a zip with a read-me and
# these beside the .pkg.)
#
#   Tools/make_installer.sh [output-folder]     (after Tools/build.sh)
#
# Output: <output-folder>/Wuvi-<version>-macOS-AppleSilicon.pkg. The output folder: $1, else DEV/INSTALLERS; older Wuvi
#         installers there (.pkg, .zip) go to the Trash (WUVI_TRASH_DIR: another folder).
#         Also <build>/guide/screenshot.png: the release screenshot (the demo project, no device names).
# Signing (.github/apple_sign.sh): on a Mac with the Developer ID certificates everything is signed and Apple checks the
# package. Elsewhere it is not, and the recipient approves it once in System Settings > Privacy & Security (the download
# page explains how).
set -euo pipefail
export COPYFILE_DISABLE=1   # no "._" AppleDouble files in the payload

source "$(dirname "$0")/paths.sh"
ROOT="$WUVI_ROOT"
. "$ROOT/../.github/apple_sign.sh"  # NY_SIGNED, ny_sign_bundle, NY_PKG_SIGN, ny_notarize
APP="$WUVI_APP"
VERSION="$WUVI_VERSION"
DIST="${1:-$WUVI_INSTALLERS}"
WORK="$WUVI_INSTALLER_WORK"
wuvi_refuse_drive "$WORK"
IDENTIFIER="com.ny.wuvi"

[[ -d "$APP" ]] || { echo "error: no built app: run Tools/build.sh first" >&2; exit 1; }
BUILT="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$APP/Contents/Info.plist")"
[[ "$BUILT" == "$VERSION" ]] || { echo "error: Wuvi.app is $BUILT, CMakeLists says $VERSION: run Tools/build.sh" >&2; exit 1; }
mkdir -p "$DIST"
DIST="$(cd "$DIST" && pwd)"
PKG_NAME="Wuvi-$VERSION-$WUVI_PLATFORM.pkg"   # (paths.sh: macOS-AppleSilicon)
GUIDE="Wuvi - Getting Started.pdf"
TRASH="${WUVI_TRASH_DIR:-$HOME/.Trash}"

rm -rf "$WORK"
mkdir -p "$WORK/app-root" "$WORK/resources"
ditto "$APP" "$WORK/app-root/Wuvi.app"
# The Getting Started guide (usage only), printed from docs/guide with this build's pictures; then the app is signed (it
# records sound and cameras).
"$ROOT/Tools/make_guide.sh" "$WORK/$GUIDE"
cp "$WORK/$GUIDE" "$WORK/app-root/Wuvi.app/Contents/Resources/$GUIDE"
cp "$ROOT/Resources/Licences.txt" "$WORK/app-root/Wuvi.app/Contents/Resources/Licences.txt"
xattr -cr "$WORK/app-root"
ny_sign_bundle "$WORK/app-root/Wuvi.app" com.apple.security.device.audio-input com.apple.security.device.camera
pkgbuild --analyze --root "$WORK/app-root" "$WORK/app.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/app.plist"
pkgbuild --root "$WORK/app-root" --component-plist "$WORK/app.plist" --identifier "$IDENTIFIER.app" --version "$VERSION" \
         --install-location "/Applications" "$WORK/WuviApp.pkg" >/dev/null

cat > "$WORK/resources/welcome.html" <<HTML
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Wuvi $VERSION</h2>
<p>A video and sound recorder made of shots: your screen, an app or one window, your cameras and titles on each shot,
your microphones and the Mac's sound with them, every shot recorded to its own file at the same time.</p>
<p>This installs <b>Wuvi.app</b> into <code>/Applications</code>. Requires a Mac with Apple Silicon (M1 or later) and
macOS 13 or later.</p>
</body></html>
HTML
cat > "$WORK/resources/conclusion.html" <<'HTML'
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Wuvi is installed</h2>
<p>Open <b>Wuvi</b> from Applications. The small <b>?</b> at the top of its window opens the Getting Started guide.</p>
<p>The first time Wuvi records, macOS asks whether it may record the screen and the Mac's sound, use the camera and use
the microphone: allow them (System Settings &gt; Privacy &amp; Security changes them later). After turning on Screen &amp;
System Audio Recording, quit and reopen Wuvi.</p>
<p>To remove it, move Wuvi from Applications to the Trash.</p>
</body></html>
HTML
cat > "$WORK/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Wuvi $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check><allowed-os-versions><os-version min="13.0"/></allowed-os-versions></volume-check>
    <choices-outline><line choice="default"/></choices-outline>
    <choice id="default" title="Wuvi"><pkg-ref id="$IDENTIFIER.app"/></choice>
    <pkg-ref id="$IDENTIFIER.app" version="$VERSION">WuviApp.pkg</pkg-ref>
</installer-gui-script>
XML
productbuild --distribution "$WORK/distribution.xml" --resources "$WORK/resources" --package-path "$WORK" \
             ${NY_PKG_SIGN[@]+"${NY_PKG_SIGN[@]}"} "$WORK/$PKG_NAME" >/dev/null
ny_notarize "$WORK/$PKG_NAME"

# Checks: the package installs the right version into /Applications, with the guide and the notices in the app
CHECK="$WORK/check"
pkgutil --expand "$WORK/$PKG_NAME" "$CHECK"
grep -q 'install-location="/Applications"' "$CHECK/WuviApp.pkg/PackageInfo" || { echo "error: the package doesn't install into /Applications" >&2; exit 1; }
grep -q "version=\"$VERSION\"" "$CHECK/WuviApp.pkg/PackageInfo" || { echo "error: wrong version in the package" >&2; exit 1; }
mkdir -p "$CHECK/payload"
(cd "$CHECK/payload" && cat "$CHECK/WuviApp.pkg/Payload" | gunzip -dc | cpio -i --quiet)
codesign --verify --deep --strict "$CHECK/payload/Wuvi.app"
! find "$CHECK/payload" -name '._*' | grep -q . || { echo "error: AppleDouble files in the payload" >&2; exit 1; }
for f in "$GUIDE" Licences.txt; do
    [[ -s "$CHECK/payload/Wuvi.app/Contents/Resources/$f" ]] || { echo "error: the app lacks $f" >&2; exit 1; }
done
mv -f "$WORK/$PKG_NAME" "$DIST/$PKG_NAME"

# Keep only the newest installer: earlier ones go to the Trash (recoverable), only after the new one is checked.
for old in "$DIST"/Wuvi-*-macOS-AppleSilicon.pkg "$DIST"/Wuvi-*-macOS-AppleSilicon.zip; do
    [[ -e "$old" && "$old" != "$DIST/$PKG_NAME" ]] || continue
    name="$(basename "$old")"
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/$(date +%H.%M.%S) $name"
    mv "$old" "$dest"
    echo "Moved $name to the Trash"
done
echo "Installer: $DIST/$PKG_NAME (the app -> /Applications)"
