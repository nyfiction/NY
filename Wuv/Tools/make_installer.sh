#!/bin/bash
# Builds a macOS installer (.pkg) for Wuv, zipped with a read-me (as Chop's, Jung's and Mug Synth's installers).
# Tools/build.sh runs it after every successful full build.
#
#   Tools/make_installer.sh [output-folder]     (after Tools/build.sh)
#
# Output: <output-folder>/Wuv-<version>-macOS-AppleSilicon.zip = "Wuv <version>/" with "Wuv <version>.pkg" and
#         "READ ME FIRST.txt" and "Wuv - Getting Started.pdf" (Tools/make_guide.sh; the zip must hold it). The output folder: $1, else DEV/INSTALLERS. Older Wuv zips there move to
#         DEV/Misc/Older Installers (other products' are left alone).
# Not signed with a Developer ID or notarized (no certificate on this Mac): the recipient approves the .pkg once in
# System Settings > Privacy & Security.
set -euo pipefail
export COPYFILE_DISABLE=1   # no "._" AppleDouble files in the payload or the zip

source "$(dirname "$0")/paths.sh"
ROOT="$WUV_ROOT"
BUILD="$WUV_BUILD_DIR"
APP="$WUV_APP"
VERSION="$(sed -n 's/^project(Wuv VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
DIST="${1:-$WUV_INSTALLERS}"           # the deliverable: the one thing written into Drive
WORK="$WUV_INSTALLER_WORK"              # staging: in the build folder, never in Drive
wuv_refuse_drive "$WORK"
IDENTIFIER="com.ny.wuv"

[[ -d "$APP" ]] || { echo "error: no built app in $BUILD: run Tools/build.sh first" >&2; exit 1; }
BUILT="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$APP/Contents/Info.plist")"
[[ "$BUILT" == "$VERSION" ]] || { echo "error: Wuv.app is $BUILT, CMakeLists says $VERSION: run Tools/build.sh" >&2; exit 1; }
mkdir -p "$DIST"
DIST="$(cd "$DIST" && pwd)"
PKG_NAME="Wuv $VERSION.pkg"
ZIP="Wuv-$VERSION-$WUV_PLATFORM.zip"   # (paths.sh: macOS-AppleSilicon)

OLDER="$ROOT/../Misc/Older Installers"
for old in "$DIST"/Wuv-*-"$WUV_PLATFORM".zip; do   # only this platform's older zips
    [[ -e "$old" && "$(basename "$old")" != "$ZIP" ]] || continue
    mkdir -p "$OLDER"
    mv "$old" "$OLDER/"
    echo "Moved $(basename "$old") to Misc/Older Installers"
done

rm -rf "$WORK"
mkdir -p "$WORK/app-root" "$WORK/resources" "$WORK/zip/Wuv $VERSION"
ditto "$APP" "$WORK/app-root/Wuv.app"
xattr -cr "$WORK/app-root"
codesign --force --deep --sign - --timestamp=none "$WORK/app-root/Wuv.app"
codesign --verify --deep --strict "$WORK/app-root/Wuv.app"
pkgbuild --analyze --root "$WORK/app-root" "$WORK/app.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/app.plist"
pkgbuild --root "$WORK/app-root" --component-plist "$WORK/app.plist" --identifier "$IDENTIFIER.app" --version "$VERSION" \
         --install-location "/Applications" "$WORK/WuvApp.pkg" >/dev/null

cat > "$WORK/resources/welcome.html" <<HTML
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Wuv $VERSION</h2>
<p>An audio file editor: open WAV, AIFF, FLAC, MP3 and AAC files (each in its own tab), select, cut, copy, paste,
fade, normalize, resample, and save as WAV, AIFF, FLAC, MP3 or AAC.</p>
<p>This installs <b>Wuv.app</b> into <code>/Applications</code>. Requires a Mac with Apple Silicon (M1 or later) and
macOS 12 or later.</p>
</body></html>
HTML
cat > "$WORK/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Wuv $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check><allowed-os-versions><os-version min="12.0"/></allowed-os-versions></volume-check>
    <choices-outline><line choice="default"/></choices-outline>
    <choice id="default" title="Wuv"><pkg-ref id="$IDENTIFIER.app"/></choice>
    <pkg-ref id="$IDENTIFIER.app" version="$VERSION">WuvApp.pkg</pkg-ref>
</installer-gui-script>
XML
productbuild --distribution "$WORK/distribution.xml" --resources "$WORK/resources" --package-path "$WORK" \
             "$WORK/zip/Wuv $VERSION/$PKG_NAME" >/dev/null
{
    cat <<TXT
Wuv $VERSION (by NY) - an audio file editor
=========================================

Requirements: a Mac with Apple Silicon (M1 or later), macOS 12 or later.

INSTALL
-------
1. Double-click "$PKG_NAME".
2. macOS will probably say it "can't be opened" / "Apple could not verify" it, because the installer isn't signed
   with a paid Apple developer certificate. Click "Done" (not "Move to Trash"), then open System Settings >
   Privacy & Security and, next to "$PKG_NAME", click "Open Anyway".
3. Follow the installer (it asks for your password: it installs into /Applications).

Then open "Wuv - Getting Started.pdf" (in this folder): a short illustrated guide to Wuv.

UNINSTALL
---------
Move /Applications/Wuv.app to the Trash (settings: ~/Library/Application Support/NY/Wuv).

TXT
    sed -n '/^## Using it/,/^## Building/p' "$ROOT/README.md" | sed '$d' | sed 's/^## //; s/\*\*//g'
} > "$WORK/zip/Wuv $VERSION/READ ME FIRST.txt"
# The Getting Started guide (usage only), printed from docs/guide with this build's pictures (the owner, 2026-12-07)
"$ROOT/Tools/make_guide.sh" "$WORK/zip/Wuv $VERSION/Wuv - Getting Started.pdf"
# The open-source libraries' licence notices (libFLAC's BSD licence asks for it; 0.42.0); the app holds a copy too
cp "$ROOT/Resources/Licences.txt" "$WORK/zip/Wuv $VERSION/Licences.txt"
rm -f "$DIST/$ZIP"
(cd "$WORK/zip" && ditto -c -k --norsrc --noextattr --keepParent "Wuv $VERSION" "$DIST/$ZIP")
# Every installer zip must include the guide
# (the listing is read whole first: "grep -q" stopping early would cut unzip off, which pipefail counts as a failure)
LISTING=$(unzip -l "$DIST/$ZIP")
grep -q "Wuv - Getting Started.pdf" <<< "$LISTING" || { echo "error: the guide is not in the zip" >&2; exit 1; }
grep -q "Licences.txt" <<< "$LISTING" || { echo "error: the licence notices are not in the zip" >&2; exit 1; }

CHECK="$WORK/check"
pkgutil --expand "$WORK/zip/Wuv $VERSION/$PKG_NAME" "$CHECK"
grep -q 'install-location="/Applications"' "$CHECK/WuvApp.pkg/PackageInfo" || { echo "error: the app package doesn't install into /Applications" >&2; exit 1; }
grep -q "version=\"$VERSION\"" "$CHECK/WuvApp.pkg/PackageInfo" || { echo "error: wrong version in the package" >&2; exit 1; }
mkdir -p "$CHECK/payload"
(cd "$CHECK/payload" && cat "$CHECK/WuvApp.pkg/Payload" | gunzip -dc | cpio -i --quiet)
codesign --verify --deep --strict "$CHECK/payload/Wuv.app"
! find "$CHECK/payload" -name '._*' | grep -q . || { echo "error: AppleDouble files in the payload" >&2; exit 1; }
echo "Installer: $DIST/$ZIP ($PKG_NAME: the app -> /Applications)"
