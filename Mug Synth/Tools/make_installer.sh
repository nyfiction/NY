#!/bin/bash
# Builds a macOS installer (.pkg) for Mug Synth and zips it with a read-me, ready to send.
#
#   Tools/make_installer.sh [output-folder]     (run after building the plugin in Release)
#
# Output: <output-folder>/MugSynth-<version>-macOS-AppleSilicon.zip
#         The output folder defaults to DEV/INSTALLERS (next to the project) when it exists,
#         otherwise to the project's dist/ folder. A given folder must already exist.
#         Once the new zip is built and checked, every previous MugSynth-*.zip (in the output
#         folder, its Windows/ sub-folder and DEV/Misc/Older installers) goes to the Trash (user's
#         rule, 2026-12-10); this version's Windows zip is kept, in <output-folder>/Windows;
#         MUG_TRASH_DIR overrides the Trash folder for one run (tests).
#
# How it works:
#   1. pkgbuild     wraps the .component in a "component package" that installs it to
#                   /Library/Audio/Plug-Ins/Components (all users; asks for an admin password)
#                   and runs a postinstall script so macOS re-scans Audio Units.
#   2. productbuild wraps that in a "product archive": the friendly installer app experience
#                   (title, welcome page, Apple-Silicon-only and macOS 12+ checks).
#   3. make_guide   prints the Getting Started guide (usage only) to PDF, from docs/guide and
#                   this build's screenshots (Tools/make_guide.sh); the zip must contain it.
#   4. ditto        zips the .pkg + read-me + guide the way Finder would.
#
# The package is NOT signed with a Developer ID or notarized (no certificate on this Mac),
# so the recipient must approve it once in System Settings > Privacy & Security.

set -euo pipefail

. "$(dirname "$0")/paths.sh"          # ROOT, BUILD_DIR, COMPONENT (build folder outside Google Drive)
WORK="$BUILD_DIR/installer"
if [[ $# -ge 1 ]]; then
    [[ -d "$1" ]] || { echo "error: output folder '$1' does not exist" >&2; exit 1; }
    DIST="$(cd "$1" && pwd)"
    OLDER=""
elif [[ -d "$ROOT/../INSTALLERS" ]]; then
    DIST="$(cd "$ROOT/../INSTALLERS" && pwd)"
    OLDER="$(cd "$ROOT/.." && pwd)/Misc/Older installers"   # where old zips used to be kept (until 2026-12-10)
else
    DIST="$ROOT/dist"
    OLDER=""
fi
TRASH="${MUG_TRASH_DIR:-$HOME/.Trash}"   # override for one run (e.g. a test)
IDENTIFIER="com.ny.mugsynth"

if [[ ! -d "$COMPONENT" ]]; then
    echo "error: $COMPONENT not found - run Tools/build.sh first" >&2
    exit 1
fi

VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"

# The build must match CMakeLists.txt's version. Otherwise (version bumped, not rebuilt) the zip
# would carry the old name and overwrite that release's real installer (happened on 2026-11-28).
SOURCE_VERSION="$(sed -n 's/^project(MugSynth VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
if [[ "$VERSION" != "$SOURCE_VERSION" ]]; then
    echo "error: the built plug-in is $VERSION but CMakeLists.txt says $SOURCE_VERSION - run Tools/build.sh first" >&2
    exit 1
fi
PKG_NAME="Mug Synth $VERSION.pkg"
ZIP_NAME="MugSynth-$VERSION-macOS-AppleSilicon.zip"

rm -rf "$WORK"
mkdir -p "$WORK/root" "$WORK/scripts" "$WORK/resources" "$WORK/zip/Mug Synth $VERSION" "$DIST"

# --- 1. Component package ---------------------------------------------------------------
ditto "$COMPONENT" "$WORK/root/Mug Synth.component"
xattr -cr "$WORK/root"          # drop Finder/quarantine metadata from the payload

# Apple Silicon only loads signed code. The build leaves just the binary ad-hoc signed by the
# linker; re-sign the whole bundle (ad-hoc, "-" = no certificate) so the bundle is sealed too,
# then verify strictly.
codesign --force --sign - --timestamp=none "$WORK/root/Mug Synth.component"
codesign --verify --deep --strict "$WORK/root/Mug Synth.component"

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

# --- 2. Product archive (the installer the user double-clicks) ----------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Mug Synth $VERSION</h2>
<p>A stereo, dual-chain analog-style synthesizer by NY, as an Audio Unit instrument.</p>
<p>This installs <b>Mug Synth.component</b> into <code>/Library/Audio/Plug-Ins/Components</code>
for all users. You will be asked for your Mac's password.</p>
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
    </choice>
    <pkg-ref id="$IDENTIFIER.component" version="$VERSION">MugSynthComponent.pkg</pkg-ref>
</installer-gui-script>
EOF

productbuild --distribution "$WORK/distribution.xml" \
             --resources "$WORK/resources" \
             --package-path "$WORK" \
             "$WORK/zip/Mug Synth $VERSION/$PKG_NAME"

# --- 3. Read-me + zip ---------------------------------------------------------------------
cat > "$WORK/zip/Mug Synth $VERSION/READ ME FIRST.txt" <<EOF
Mug Synth $VERSION - stereo analog-style synthesizer (Audio Unit) by NY
=====================================================================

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
   Logic checks new plugins on launch.


USE
---
Create a Software Instrument track and choose:
    AU Instruments > NY > Mug Synth

Then open "Mug Synth - Getting Started.pdf" (in this folder): a short illustrated guide to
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
libraries. Their licence texts are in "Licenses.txt" in this folder.


UNINSTALL
---------
In Finder choose Go > Go to Folder..., type
    /Library/Audio/Plug-Ins/Components
and move "Mug Synth.component" to the Trash (it asks for your password).
EOF

# The libraries' licence texts (their licences ask that the notices travel with the plug-in).
cp "$ROOT/docs/licenses.txt" "$WORK/zip/Mug Synth $VERSION/Licenses.txt"

# The Getting Started guide (usage only), printed from docs/guide with this build's screenshots.
"$ROOT/Tools/make_guide.sh" "$WORK/zip/Mug Synth $VERSION/Mug Synth - Getting Started.pdf"

rm -f "$DIST/$ZIP_NAME"
ditto -c -k --norsrc --noextattr --noacl --keepParent "$WORK/zip/Mug Synth $VERSION" "$DIST/$ZIP_NAME"

# Every installer zip must include the guide (user's rule).
ZIP_LIST="$(unzip -l "$DIST/$ZIP_NAME")"
[[ "$ZIP_LIST" == *"Mug Synth - Getting Started.pdf"* ]] || { echo "error: the guide is not in the zip" >&2; exit 1; }
[[ "$ZIP_LIST" == *"Licenses.txt"* ]] || { echo "error: Licenses.txt is not in the zip" >&2; exit 1; }

# Keep only the newest Mug Synth installer (user's rule, 2026-12-10; until then old zips moved to
# DEV/Misc/Older installers): every earlier MugSynth-*.zip in the output folder and in that old
# folder goes to the Trash (recoverable until the Trash is emptied). This runs only after the new
# zip exists and contains the guide and licences, so there is always a working installer.
# Windows installers live in <output folder>/Windows (the owner's rule, 2026-12-13: every non-macOS
# installer in INSTALLERS/<OS name>): this version's Windows zip, if found at the top, moves there;
# older Windows zips there go to the Trash too.
# Other plug-ins' installers in the shared folders (e.g. Jung-*.zip) are never touched.
WIN_DIST="$DIST/Windows"
to_trash() {
    local name dest
    name="$(basename "$1")"
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/${name%.zip} $(date +%H.%M.%S).zip"
    mv "$1" "$dest"
    echo "Moved $name to the Trash"
}
if [[ -e "$DIST/MugSynth-$VERSION-Windows.zip" ]]; then
    mkdir -p "$WIN_DIST"
    mv -f "$DIST/MugSynth-$VERSION-Windows.zip" "$WIN_DIST/"
    echo "Moved MugSynth-$VERSION-Windows.zip to $WIN_DIST"
fi
OLD_ZIPS=("$DIST"/MugSynth-*.zip "$WIN_DIST"/MugSynth-*.zip)
[[ -n "$OLDER" ]] && OLD_ZIPS+=("$OLDER"/MugSynth-*.zip)
for old in "${OLD_ZIPS[@]}"; do
    [[ -e "$old" && "$old" != "$DIST/$ZIP_NAME" && "$old" != "$WIN_DIST/MugSynth-$VERSION-Windows.zip" ]] || continue
    to_trash "$old"
done

# The staging folder (copies of the plugin and packages, ~9 MB) is only needed while building.
rm -rf "$WORK"

echo "Built $DIST/$ZIP_NAME"

# Publishing to GitHub Releases is NOT automatic (user's rule, 2026-12-06, replacing the earlier
# auto-publish): after a successful build Claude asks the user, and runs Tools/publish_release.sh
# only when they choose "Publish".
echo "Not published. To publish this version: tag mug-v$VERSION, push main and the tag, then run .github/mac_release.sh mug in DEV (this Mac builds the Mac zip, GitHub the Windows one)"
