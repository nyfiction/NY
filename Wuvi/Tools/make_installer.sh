#!/bin/bash
# Builds the macOS installer (.pkg) for Wuvi, zipped with a read-me, the Getting Started guide and the licence
# notices (as Wuv's, Chop's and Mug Synth's installers).
#
#   Tools/make_installer.sh [output-folder]     (after Tools/build.sh)
#
# Output: <output-folder>/Wuvi-<version>-macOS-AppleSilicon.zip = "Wuvi <version>/" with "Wuvi <version>.pkg",
#         "READ ME FIRST.txt", "Wuvi - Getting Started.pdf" (Tools/make_guide.sh) and "Licences.txt".
#         The output folder: $1, else DEV/INSTALLERS; older Wuvi zips there move to DEV/Misc/Older Installers.
#         Also <build>/guide/screenshot.png: the release screenshot (the demo project, no device names).
# Not signed with a Developer ID or notarized (no paid certificate): the app inside is signed ad-hoc, and the
# recipient approves the .pkg once in System Settings > Privacy & Security.
set -euo pipefail
export COPYFILE_DISABLE=1   # no "._" AppleDouble files in the payload or the zip

source "$(dirname "$0")/paths.sh"
ROOT="$WUVI_ROOT"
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
PKG_NAME="Wuvi $VERSION.pkg"
ZIP="Wuvi-$VERSION-$WUVI_PLATFORM.zip"

if [[ -d "$ROOT/../Misc" ]]; then   # (on this Mac; not on GitHub)
    for old in "$DIST"/Wuvi-*-"$WUVI_PLATFORM".zip; do
        [[ -e "$old" && "$(basename "$old")" != "$ZIP" ]] || continue
        mkdir -p "$ROOT/../Misc/Older Installers"
        mv "$old" "$ROOT/../Misc/Older Installers/"
        echo "Moved $(basename "$old") to Misc/Older Installers"
    done
fi

rm -rf "$WORK"
mkdir -p "$WORK/app-root" "$WORK/resources" "$WORK/zip/Wuvi $VERSION"
ditto "$APP" "$WORK/app-root/Wuvi.app"
xattr -cr "$WORK/app-root"
# ad-hoc: the people who install it don't have this Mac's own certificate
codesign --force --deep --sign - --timestamp=none "$WORK/app-root/Wuvi.app"
codesign --verify --deep --strict "$WORK/app-root/Wuvi.app"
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
cat > "$WORK/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Wuvi $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check><allowed-os-versions><os-version min="13.0"/></allowed-os-versions></volume-check>
    <choices-outline><line choice="default"/></choices-outline>
    <choice id="default" title="Wuvi"><pkg-ref id="$IDENTIFIER.app"/></choice>
    <pkg-ref id="$IDENTIFIER.app" version="$VERSION">WuviApp.pkg</pkg-ref>
</installer-gui-script>
XML
productbuild --distribution "$WORK/distribution.xml" --resources "$WORK/resources" --package-path "$WORK" \
             "$WORK/zip/Wuvi $VERSION/$PKG_NAME" >/dev/null
{
    cat <<TXT
Wuvi $VERSION (by NY) - a video and sound recorder made of shots
===============================================================

Requirements: a Mac with Apple Silicon (M1 or later), macOS 13 or later.

INSTALL
-------
1. Double-click "$PKG_NAME".
2. macOS will probably say it "can't be opened" / "Apple could not verify" it, because the installer isn't signed
   with a paid Apple developer certificate. Click "Done" (not "Move to Trash"), then open System Settings >
   Privacy & Security and, next to "$PKG_NAME", click "Open Anyway".
3. Follow the installer (it asks for your password: it installs into /Applications).

The first time Wuvi records, macOS asks whether it may record the screen and the Mac's sound, use the camera and use
the microphone: allow them (System Settings > Privacy & Security changes them later). After turning on Screen &
System Audio Recording, quit and reopen Wuvi.

Then open "Wuvi - Getting Started.pdf" (in this folder): a short illustrated guide to Wuvi.

UNINSTALL
---------
Move /Applications/Wuvi.app to the Trash (your project and settings: ~/Library/Application Support/Wuvi).

TXT
    sed -n '/^## Using it/,/^## Building/p' "$ROOT/README.md" | sed '$d' | sed 's/^## //; s/\*\*//g'
} > "$WORK/zip/Wuvi $VERSION/READ ME FIRST.txt"
"$ROOT/Tools/make_guide.sh" "$WORK/zip/Wuvi $VERSION/Wuvi - Getting Started.pdf"
cp "$ROOT/Resources/Licences.txt" "$WORK/zip/Wuvi $VERSION/Licences.txt"
rm -f "$DIST/$ZIP"
(cd "$WORK/zip" && ditto -c -k --norsrc --noextattr --keepParent "Wuvi $VERSION" "$DIST/$ZIP")

# Checks: the zip holds the guide and the notices; the package installs the right version into /Applications
LISTING=$(unzip -l "$DIST/$ZIP")
grep -q "Wuvi - Getting Started.pdf" <<< "$LISTING" || { echo "error: the guide is not in the zip" >&2; exit 1; }
grep -q "Licences.txt" <<< "$LISTING" || { echo "error: the licence notices are not in the zip" >&2; exit 1; }
CHECK="$WORK/check"
pkgutil --expand "$WORK/zip/Wuvi $VERSION/$PKG_NAME" "$CHECK"
grep -q 'install-location="/Applications"' "$CHECK/WuviApp.pkg/PackageInfo" || { echo "error: the package doesn't install into /Applications" >&2; exit 1; }
grep -q "version=\"$VERSION\"" "$CHECK/WuviApp.pkg/PackageInfo" || { echo "error: wrong version in the package" >&2; exit 1; }
mkdir -p "$CHECK/payload"
(cd "$CHECK/payload" && cat "$CHECK/WuviApp.pkg/Payload" | gunzip -dc | cpio -i --quiet)
codesign --verify --deep --strict "$CHECK/payload/Wuvi.app"
! find "$CHECK/payload" -name '._*' | grep -q . || { echo "error: AppleDouble files in the payload" >&2; exit 1; }
echo "Installer: $DIST/$ZIP ($PKG_NAME: the app -> /Applications)"
