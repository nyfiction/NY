#!/bin/bash
# Builds the macOS installer for Chop: one .pkg, ready to send. (Until 2.21.4 it was a zip with the guide, a read-me and
# the credits beside the .pkg: they are installed now.) Tools/build.sh runs it after every successful build (the owner,
# 2026-12-02).
#
#   Tools/make_installer.sh [output-folder]     (after Tools/build.sh)
#
# Output: <output-folder>/Chop-<version>-macOS-AppleSilicon.pkg. The output folder: $1, else DEV/INSTALLERS. Older Chop
#         installers there (.pkg, .zip) go to the Trash (CHOP_TRASH_DIR: another folder).
#
# How it works:
#   1. pkgbuild     two component packages, for all users:
#                     - the Audio Unit -> /Library/Audio/Plug-Ins/Components/Chop.component (its postinstall
#                       makes macOS re-scan Audio Units)
#                     - the app        -> /Applications/Chop.app
#                     - 0.36.0: the factory presets -> /Library/Application Support/NY/Chop/Factory Presets (built
#                       by ChopTool factory-presets from Content/Factory Presets; the folder is replaced each time)
#                   Both "not relocatable": the installer must not update a stray copy elsewhere (the build folder).
#   2. productbuild wraps both in one installer (title, welcome, Apple-Silicon-only and macOS 12+ checks).
#   3. make_guide   prints the illustrated guide from docs/guide and this build's own snapshots; with the read-me and the
#                   credits it goes to /Applications/NY Plug-ins (.github/ny_docs.sh), where the window's "?" finds it.
#   4. checks       expands the finished .pkg and verifies the install locations, the versions and the signatures.
#
# Signing (.github/apple_sign.sh): on a Mac with the Developer ID certificates everything is signed and Apple checks the
# package. Elsewhere it is not, and the recipient approves it once in System Settings > Privacy & Security (the download
# page explains how).

set -euo pipefail
export COPYFILE_DISABLE=1   # no "._" AppleDouble files (extended attributes) in the payload

source "$(dirname "$0")/paths.sh"   # ROOT, BUILD (outside Google Drive), DIST, refuse_drive
. "$ROOT/../.github/apple_sign.sh"  # NY_SIGNED, ny_sign_bundle, NY_PKG_SIGN, ny_notarize
. "$ROOT/../.github/ny_docs.sh"     # NY_DOCS_DIR, ny_docs_package
VERSION="$(sed -n 's/^project(Chop VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
DIST="${1:-$DIST}"
WORK="$BUILD/installer"
IDENTIFIER="com.ny.chop"

[[ -d "$APP" && -d "$AU" ]] || { echo "error: no built app / AU in $BUILD: run Tools/build.sh first" >&2; exit 1; }
for b in "$APP" "$AU"; do
    BUILT="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$b/Contents/Info.plist")"
    [[ "$BUILT" == "$VERSION" ]] || { echo "error: $(basename "$b") is $BUILT, CMakeLists says $VERSION: run Tools/build.sh" >&2; exit 1; }
done
mkdir -p "$DIST"
DIST="$(cd "$DIST" && pwd)"
PKG_NAME="Chop-$VERSION-macOS-AppleSilicon.pkg"
GUIDE="Chop - Getting Started.pdf"
TRASH="${CHOP_TRASH_DIR:-$HOME/.Trash}"

rm -rf "$WORK"
mkdir -p "$WORK/au-root" "$WORK/app-root" "$WORK/scripts" "$WORK/preset-scripts" "$WORK/resources"

# --- 1. Component packages -----------------------------------------------------------------------------------------
ditto "$AU" "$WORK/au-root/Chop.component"
ditto "$APP" "$WORK/app-root/Chop.app"
xattr -cr "$WORK/au-root" "$WORK/app-root"   # no Finder / quarantine metadata in the payload
# Apple Silicon only loads signed code: sign each bundle, then verify strictly. (The app records: the microphone.)
ny_sign_bundle "$WORK/au-root/Chop.component"
ny_sign_bundle "$WORK/app-root/Chop.app" com.apple.security.device.audio-input

cat > "$WORK/scripts/postinstall" <<'EOF'
#!/bin/bash
# 0.35.0: Sample Cutter was renamed Chop (the same AU codes): remove the old copies this installer put there
rm -rf "/Library/Audio/Plug-Ins/Components/Sample Cutter.component" "/Applications/Sample Cutter.app"
# Make macOS forget its cached list of Audio Units so Logic sees Chop right away.
killall -9 AudioComponentRegistrar 2>/dev/null || true
exit 0
EOF
chmod 755 "$WORK/scripts/postinstall"

# 0.36.0: the factory presets
"$TOOL" factory-presets "$ROOT/Content/Factory Presets" "$WORK/presets-root" >/dev/null
PRESET_COUNT="$(find "$WORK/presets-root" -name preset.json | wc -l | tr -d ' ')"
[[ "$PRESET_COUNT" -gt 0 ]] || { echo "error: no factory presets built from Content/Factory Presets" >&2; exit 1; }
xattr -cr "$WORK/presets-root"
cat > "$WORK/preset-scripts/preinstall" <<'PREINSTALL'
#!/bin/bash
# The factory presets are replaced whole: one removed from Chop doesn't stay behind. (Your own presets are elsewhere,
# in ~/Library/Application Support/NY/Chop/Presets, and are never touched.)
rm -rf "/Library/Application Support/NY/Chop/Factory Presets"
exit 0
PREINSTALL
chmod 755 "$WORK/preset-scripts/preinstall"

for part in au app; do
    pkgbuild --analyze --root "$WORK/$part-root" "$WORK/$part.plist" >/dev/null
    plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/$part.plist"
done
pkgbuild --root "$WORK/au-root" --component-plist "$WORK/au.plist" --scripts "$WORK/scripts" \
         --identifier "$IDENTIFIER.component" --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/Components" "$WORK/ChopAU.pkg" >/dev/null
pkgbuild --root "$WORK/presets-root" --scripts "$WORK/preset-scripts" \
         --identifier "$IDENTIFIER.presets" --version "$VERSION" \
         --install-location "/Library/Application Support/NY/Chop/Factory Presets" "$WORK/ChopPresets.pkg" >/dev/null
pkgbuild --root "$WORK/app-root" --component-plist "$WORK/app.plist" \
         --identifier "$IDENTIFIER.app" --version "$VERSION" \
         --install-location "/Applications" "$WORK/ChopApp.pkg" >/dev/null

# --- 2. The guide, a read-me, the credits and licences --------------------------------------------------------------
{
    cat <<EOF
Chop $VERSION (by NY) - the sampler that makes its own samples; an app and an Audio Unit
====================================================================================

Requirements: a Mac with Apple Silicon (M1 or later), macOS 12 or later; Logic Pro (or another Audio Unit host) for
the plug-in.


USE
---
If Logic was open during the installation, quit it completely (Cmd-Q) and reopen it: Chop is under
AU Instruments > NY > Chop (on a Software Instrument track). The app is in Applications.

Open "Chop - Getting Started.pdf" (in this folder, or with the small "?" at the top of Chop's window): a short illustrated guide to opening or recording a
recording, checking its notes, playing them from a MIDI keyboard (aftertouch included), the envelope and volume,
writing the files and presets, and Chop in Logic. More detail follows below.


CREDITS
-------
Chop was created by Nir Yaniv. It is built with MakeASound and eacp by Eyal Amir; who made what, and the licences,
are in the "Licences" folder here.


UNINSTALL
---------
Move these to the Trash (Finder: Go > Go to Folder...; it asks for your password):
    /Library/Audio/Plug-Ins/Components/Chop.component
    /Applications/Chop.app
    /Library/Application Support/NY/Chop/Factory Presets
    and Chop's files in this folder
(your own presets: ~/Library/Application Support/NY/Chop/Presets)


EOF
    sed -n '/^## Using it/,/^## Installing/p' "$ROOT/README.md" | sed '$d' | sed 's/^## //; s/\*\*//g'
} > "$WORK/readme.txt"
# Credits and licences (2.0.1): who made Chop, the libraries built into it, their licences.
"$ROOT/Tools/make_credits.sh" "$WORK/credits.txt" >/dev/null
# The Getting Started guide (usage only), printed from docs/guide with this build's snapshots.
"$ROOT/Tools/make_guide.sh" "$WORK/$GUIDE"
ny_docs_package Chop "$VERSION" "$IDENTIFIER.docs" "$WORK/ChopDocs.pkg" "$WORK/readme.txt" "$WORK/credits.txt" "$WORK/$GUIDE"

# --- 3. The installer (what the user double-clicks) ----------------------------------------------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Chop $VERSION</h2>
<p>Turns a recording of an instrument into samples: it finds every note, measures and labels it, lets you check and
play them (General, Bass and Drums instruments), and writes one file per note plus a multi-zone file for Jung.</p>
<p>This installs, for all users:</p>
<ul>
<li><b>Chop.component</b> (the Audio Unit, for Logic) into <code>/Library/Audio/Plug-Ins/Components</code></li>
<li><b>Chop.app</b> (the app) into <code>/Applications</code></li>
<li>$PRESET_COUNT <b>factory presets</b> into <code>/Library/Application Support/NY/Chop/Factory Presets</code></li>
<li>the Getting Started guide into <code>$NY_DOCS_DIR</code></li>
</ul>
<p>You will be asked for your Mac's password. Requires a Mac with Apple Silicon (M1 or later) and macOS 12 or later.</p>
</body></html>
EOF
cat > "$WORK/resources/conclusion.html" <<'EOF'
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Chop is installed</h2>
<p><b>The app:</b> open Chop from Applications. The first time, macOS asks whether it may use audio inputs
(for recording): allow it.</p>
<p><b>In Logic:</b> if Logic is open, quit it completely (Cmd-Q) and open it again. Then create a Software Instrument
track and choose <b>AU Instruments &rarr; NY &rarr; Chop</b>.</p>
<p>The Getting Started guide is in <b>Applications &gt; NY Plug-ins</b>; the small <b>?</b> at the top of Chop's window
opens it too.</p>
</body></html>
EOF
cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Chop $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions><os-version min="12.0"/></allowed-os-versions>
    </volume-check>
    <choices-outline><line choice="default"/></choices-outline>
    <choice id="default" title="Chop">
        <pkg-ref id="$IDENTIFIER.component"/>
        <pkg-ref id="$IDENTIFIER.app"/>
        <pkg-ref id="$IDENTIFIER.presets"/>
        <pkg-ref id="$IDENTIFIER.docs"/>
    </choice>
    <pkg-ref id="$IDENTIFIER.component" version="$VERSION">ChopAU.pkg</pkg-ref>
    <pkg-ref id="$IDENTIFIER.app" version="$VERSION">ChopApp.pkg</pkg-ref>
    <pkg-ref id="$IDENTIFIER.presets" version="$VERSION">ChopPresets.pkg</pkg-ref>
    <pkg-ref id="$IDENTIFIER.docs" version="$VERSION">ChopDocs.pkg</pkg-ref>
</installer-gui-script>
EOF
productbuild --distribution "$WORK/distribution.xml" --resources "$WORK/resources" --package-path "$WORK" \
             ${NY_PKG_SIGN[@]+"${NY_PKG_SIGN[@]}"} "$WORK/$PKG_NAME" >/dev/null
ny_notarize "$WORK/$PKG_NAME"

# --- 4. Checks: what the package would install, where ---------------------------------------------------------------
CHECK="$WORK/check"
pkgutil --expand "$WORK/$PKG_NAME" "$CHECK"
grep -q 'install-location="/Library/Audio/Plug-Ins/Components"' "$CHECK/ChopAU.pkg/PackageInfo" \
    || { echo "error: the AU package doesn't install into /Library/Audio/Plug-Ins/Components" >&2; exit 1; }
grep -q 'install-location="/Applications"' "$CHECK/ChopApp.pkg/PackageInfo" \
    || { echo "error: the app package doesn't install into /Applications" >&2; exit 1; }
grep -q 'install-location="/Library/Application Support/NY/Chop/Factory Presets"' "$CHECK/ChopPresets.pkg/PackageInfo" \
    || { echo "error: the presets package doesn't install into /Library/Application Support/NY/Chop/Factory Presets" >&2; exit 1; }
mkdir -p "$CHECK/payload-presets"
(cd "$CHECK/payload-presets" && cat "$CHECK/ChopPresets.pkg/Payload" | gunzip -dc | cpio -i --quiet)
[[ "$(find "$CHECK/payload-presets" -name preset.json | wc -l | tr -d ' ')" == "$PRESET_COUNT" ]] \
    || { echo "error: the presets package doesn't hold the $PRESET_COUNT factory presets" >&2; exit 1; }
for p in ChopAU ChopApp ChopPresets; do
    grep -q "version=\"$VERSION\"" "$CHECK/$p.pkg/PackageInfo" || { echo "error: $p has the wrong version" >&2; exit 1; }
done
mkdir -p "$CHECK/payload-au" "$CHECK/payload-app"
(cd "$CHECK/payload-au" && cat "$CHECK/ChopAU.pkg/Payload" | gunzip -dc | cpio -i --quiet)
(cd "$CHECK/payload-app" && cat "$CHECK/ChopApp.pkg/Payload" | gunzip -dc | cpio -i --quiet)
codesign --verify --deep --strict "$CHECK/payload-au/Chop.component"
codesign --verify --deep --strict "$CHECK/payload-app/Chop.app"
! find "$CHECK/payload-au" "$CHECK/payload-app" -name '._*' | grep -q . || { echo "error: AppleDouble files in the payload" >&2; exit 1; }
# The guide (the owner, 2026-12-05: always with it) and the credits
DOCS="$(lsbom -s "$CHECK/ChopDocs.pkg/Bom")"
for f in "$GUIDE" "Chop - Read Me.txt" "Licences/Chop - Licences.txt"; do
    [[ "$DOCS" == *"./$f"* ]] || { echo "error: the installer lacks \"$f\"" >&2; exit 1; }
done
mv -f "$WORK/$PKG_NAME" "$DIST/$PKG_NAME"

# Keep only the newest installer: earlier ones go to the Trash (recoverable), only after the new one is checked.
for old in "$DIST"/Chop-*-macOS-AppleSilicon.pkg "$DIST"/Chop-*-macOS-AppleSilicon.zip; do
    [[ -e "$old" && "$old" != "$DIST/$PKG_NAME" ]] || continue
    name="$(basename "$old")"
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/$(date +%H.%M.%S) $name"
    mv "$old" "$dest"
    echo "Moved $name to the Trash"
done
echo "Installer: $DIST/$PKG_NAME (the AU -> /Library/Audio/Plug-Ins/Components, the app -> /Applications, $PRESET_COUNT factory presets -> /Library/Application Support/NY/Chop/Factory Presets, the guide -> $NY_DOCS_DIR)"
