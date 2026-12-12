#!/bin/bash
# Builds a macOS installer (.pkg) for Chop, zipped with a read-me (as Jung's and Mug Synth's installers).
# Tools/build.sh runs it after every successful build (the owner, 2026-12-02).
#
#   Tools/make_installer.sh [output-folder]     (after Tools/build.sh)
#
# Output: <output-folder>/Chop-<version>-macOS-AppleSilicon.zip = "Chop <version>/" with
#         "Chop <version>.pkg", "READ ME FIRST.txt" and "Chop - Getting Started.pdf" (the illustrated guide, made by
#         Tools/make_guide.sh from docs/guide and this build's own snapshots: every installer must hold it). The output folder: $1, else DEV/INSTALLERS. Older
#         Chop zips there are deleted (other products' are left alone).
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
#   3. ditto        zips the .pkg + the read-me + the Getting Started guide the way Finder would.
#   4. checks       expands the finished .pkg and verifies the install locations, the versions and the signatures.
#
# Not signed with a Developer ID or notarized (no certificate on this Mac): the recipient approves the .pkg once in
# System Settings > Privacy & Security.

set -euo pipefail
export COPYFILE_DISABLE=1   # no "._" AppleDouble files (extended attributes) in the payload or the zip

source "$(dirname "$0")/paths.sh"   # ROOT, BUILD (outside Google Drive), DIST, refuse_drive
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
PKG_NAME="Chop $VERSION.pkg"
ZIP="Chop-$VERSION-macOS-AppleSilicon.zip"

for old in "$DIST"/Chop-*-macOS-AppleSilicon.zip "$DIST"/SampleCutter-*-macOS-AppleSilicon.zip; do   # (0.35.0: and the old name's)
    [[ -e "$old" && "$(basename "$old")" != "$ZIP" ]] || continue
    rm -f "$old"   # (the owner, 2026-12-10: older installers are deleted, never kept)
    echo "Deleted the older $(basename "$old")"
done

rm -rf "$WORK"
mkdir -p "$WORK/au-root" "$WORK/app-root" "$WORK/scripts" "$WORK/preset-scripts" "$WORK/resources" "$WORK/zip/Chop $VERSION"

# --- 1. Component packages -----------------------------------------------------------------------------------------
ditto "$AU" "$WORK/au-root/Chop.component"
ditto "$APP" "$WORK/app-root/Chop.app"
xattr -cr "$WORK/au-root" "$WORK/app-root"   # no Finder / quarantine metadata in the payload
# Apple Silicon only loads signed code: seal each bundle ad-hoc ("-" = no certificate), then verify strictly.
codesign --force --deep --sign - --timestamp=none "$WORK/au-root/Chop.component"
codesign --force --deep --sign - --timestamp=none "$WORK/app-root/Chop.app"
codesign --verify --deep --strict "$WORK/au-root/Chop.component"
codesign --verify --deep --strict "$WORK/app-root/Chop.app"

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

# --- 2. The installer (what the user double-clicks) ----------------------------------------------------------------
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
    </choice>
    <pkg-ref id="$IDENTIFIER.component" version="$VERSION">ChopAU.pkg</pkg-ref>
    <pkg-ref id="$IDENTIFIER.app" version="$VERSION">ChopApp.pkg</pkg-ref>
    <pkg-ref id="$IDENTIFIER.presets" version="$VERSION">ChopPresets.pkg</pkg-ref>
</installer-gui-script>
EOF
productbuild --distribution "$WORK/distribution.xml" --resources "$WORK/resources" --package-path "$WORK" \
             "$WORK/zip/Chop $VERSION/$PKG_NAME" >/dev/null

# --- 3. Read-me + zip ----------------------------------------------------------------------------------------------
{
    cat <<EOF
Chop $VERSION (by NY) - the sampler that makes its own samples; an app and an Audio Unit
====================================================================================

Requirements: a Mac with Apple Silicon (M1 or later), macOS 12 or later; Logic Pro (or another Audio Unit host) for
the plug-in.


INSTALL
-------
1. Double-click "$PKG_NAME".

2. macOS will probably say it "can't be opened" / "Apple could not verify" it. That's because this installer isn't
   signed with a paid Apple developer certificate. It's expected. Click "Done" (not "Move to Trash"), then:
     - Open System Settings > Privacy & Security
     - In the Security section, next to "$PKG_NAME", click "Open Anyway"
     - Confirm with your password or Touch ID, then click "Open Anyway" again.

3. Follow the installer. It asks for your Mac's password because it installs for all users: the Audio Unit into
   /Library/Audio/Plug-Ins/Components and the app into /Applications.

4. Quit Logic completely (Cmd-Q) if it was open, and reopen it: Chop is under
   AU Instruments > NY > Chop (on a Software Instrument track).


USE
---
Open "Chop - Getting Started.pdf" (in this folder): a short illustrated guide to opening or recording a
recording, checking its notes, playing them from a MIDI keyboard (aftertouch included), the envelope and volume,
writing the files and presets, and Chop in Logic. More detail follows below.


CREDITS
-------
Chop was created by Nir Yaniv. It is built with MakeASound and eacp by Eyal Amir; who made what, and the licences,
are in "Credits and Licenses.txt" (in this folder).


UNINSTALL
---------
Move these to the Trash (Finder: Go > Go to Folder...; it asks for your password):
    /Library/Audio/Plug-Ins/Components/Chop.component
    /Applications/Chop.app
    /Library/Application Support/NY/Chop/Factory Presets
(your own presets: ~/Library/Application Support/NY/Chop/Presets)


EOF
    sed -n '/^## Using it/,/^## Installing/p' "$ROOT/README.md" | sed '$d' | sed 's/^## //; s/\*\*//g'
} > "$WORK/zip/Chop $VERSION/READ ME FIRST.txt"
# Credits and licences (2.0.1): who made Chop, the libraries built into it, their licences.
"$ROOT/Tools/make_credits.sh" "$WORK/zip/Chop $VERSION/Credits and Licenses.txt" >/dev/null
# The Getting Started guide (usage only), printed from docs/guide with this build's snapshots.
"$ROOT/Tools/make_guide.sh" "$WORK/zip/Chop $VERSION/Chop - Getting Started.pdf"
rm -f "$DIST/$ZIP"
(cd "$WORK/zip" && ditto -c -k --norsrc --noextattr --keepParent "Chop $VERSION" "$DIST/$ZIP")

# --- 4. Checks: what the package would install, where ---------------------------------------------------------------
CHECK="$WORK/check"
pkgutil --expand "$WORK/zip/Chop $VERSION/$PKG_NAME" "$CHECK"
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
# Every installer zip must include the guide (the owner, 2026-12-05).
# (the listing first: with pipefail, grep -q stopping early made unzip fail on a broken pipe)
LISTING="$(unzip -l "$DIST/$ZIP")"
[[ "$LISTING" == *"Chop - Getting Started.pdf"* ]] || { echo "error: the guide is not in the zip" >&2; exit 1; }
[[ "$LISTING" == *"Credits and Licenses.txt"* ]] || { echo "error: the credits are not in the zip" >&2; exit 1; }
echo "Installer: $DIST/$ZIP ($PKG_NAME: the AU -> /Library/Audio/Plug-Ins/Components, the app -> /Applications, $PRESET_COUNT factory presets -> /Library/Application Support/NY/Chop/Factory Presets; the Getting Started guide)"
