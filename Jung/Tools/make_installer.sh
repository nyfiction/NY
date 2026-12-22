#!/bin/bash
# Builds a macOS installer (.pkg) for Jung, with its factory sample library, zipped with a read-me.
# Same approach as Mug Synth's installer.
#
#   Tools/make_installer.sh [output-folder]     (run after Tools/build.sh)
#
# Output: <output-folder>/Jung-<version>-macOS-AppleSilicon.zip        a public build (what a release publishes)
#         <output-folder>/Jung-LOCAL-<version>-macOS-AppleSilicon.zip  the owner's own build, with the presets kept in
#                                                                      Content/Private (1.5.4): never published
#         The output folder defaults to DEV/INSTALLERS (next to the project) when it exists,
#         otherwise to <build>/dist (~/Library/Caches/NY Builds/Jung/dist). A given folder must already exist and,
#         unless it is DEV/INSTALLERS, must be outside Google Drive.
#
# How it works:
#   1. JungTool     generates the factory sample library (every sound made by Jung's engine).
#   2. pkgbuild     makes two component packages:
#                     - the plugin  -> /Library/Audio/Plug-Ins/Components (all users)
#                     - the samples -> /Library/Application Support/NY/Jung/Samples
#                   The plugin package's postinstall makes macOS re-scan Audio Units.
#   3. productbuild wraps both in one installer (title, welcome, Apple-Silicon-only and
#                   macOS 12+ checks).
#   4. ditto        zips the .pkg + read-me + the Getting Started guide (PDF, made by
#                   Tools/make_guide.sh from docs/guide and this build's screenshots) the way
#                   Finder would.
#   5. checks       expands the finished .pkg and verifies install locations, signatures,
#                   and that every sample is inside (no installing needed).
#
# Not signed with a Developer ID or notarized (no certificate on this Mac): the recipient
# approves the .pkg once in System Settings > Privacy & Security.

set -euo pipefail

source "$(dirname "$0")/paths.sh"   # JUNG_ROOT, JUNG_BUILD (~/Library/Caches/NY Builds/Jung, never in Drive), jung_guard_temp
ROOT="$JUNG_ROOT"
BUILD="$JUNG_BUILD"
COMPONENT="$BUILD/AU/Jung.component"
TOOL="$BUILD/JungTool_artefacts/Release/JungTool"
WORK="$BUILD/installer"
LOCAL="$(cat "$BUILD/local-presets.txt")"
if [[ $# -ge 1 ]]; then
    [[ -d "$1" ]] || { echo "error: output folder '$1' does not exist" >&2; exit 1; }
    DIST="$(cd "$1" && pwd)"
elif [[ -d "$JUNG_DELIVERY" ]]; then
    # 1.7.1 (the owner's rule): the local installer in DEV/INSTALLERS, the downloads' one in DEV/INSTALLERS/GitHub Installers
    if [[ "$LOCAL" == 1 ]]; then DIST="$JUNG_DELIVERY"; else mkdir -p "$JUNG_DELIVERY_PUBLIC"; DIST="$JUNG_DELIVERY_PUBLIC"; fi
else
    DIST="$BUILD/dist"
fi
# The zip is a deliverable: DEV/INSTALLERS (and its GitHub Installers folder) is the one place in Google Drive a build
# writes to; anywhere else in Drive is refused.
[[ "$DIST" == "$JUNG_DELIVERY" || "$DIST" == "$JUNG_DELIVERY_PUBLIC" ]] || jung_guard_temp "$DIST" "the installer output"
jung_guard_temp "$WORK" "the installer staging"
IDENTIFIER="com.ny.jung"

[[ -d "$COMPONENT" ]] || { echo "error: $COMPONENT not found - run Tools/build.sh first" >&2; exit 1; }
[[ -x "$TOOL" ]] || { echo "error: $TOOL not found - run Tools/build.sh first" >&2; exit 1; }

VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"
PKG_NAME="Jung $VERSION.pkg"
# 1.5.4: which Jung this is, by the build and by the plug-in itself (its Grooves are readable text inside it)
HELD=0
for id in produce2 pushy2; do
    if LC_ALL=C grep -aqE "\"id\": *\"$id\"" "$COMPONENT/Contents/MacOS/Jung"; then HELD=$((HELD + 1)); fi
done
if [[ "$LOCAL" == 1 ]]; then
    [[ "$HELD" == 2 ]] || { echo "error: a local build without the local presets ($HELD of 2)" >&2; exit 1; }
    ZIP_NAME="Jung-LOCAL-$VERSION-macOS-AppleSilicon.zip"
else
    [[ "$HELD" == 0 ]] || { echo "error: a public build holds $HELD of the local presets' Grooves" >&2; exit 1; }
    ZIP_NAME="Jung-$VERSION-macOS-AppleSilicon.zip"
fi

rm -rf "$WORK"
mkdir -p "$WORK/plugin-root" "$WORK/samples-root" "$WORK/scripts" "$WORK/resources" "$WORK/zip/Jung $VERSION" "$DIST"

# --- 1. Factory samples -------------------------------------------------------------------
"$TOOL" factory-library "$WORK/samples-root" "$ROOT/Content/Imported"
chmod -R a+rX "$WORK/samples-root"
SAMPLE_COUNT="$(find "$WORK/samples-root" -name '*.wav' | wc -l | tr -d ' ')"

# --- 2a. Plugin package -------------------------------------------------------------------
ditto "$COMPONENT" "$WORK/plugin-root/Jung.component"
xattr -cr "$WORK/plugin-root"          # drop Finder/quarantine metadata from the payload
# Apple Silicon only loads signed code. Re-sign the whole bundle ad-hoc ("-" = no certificate)
# so the bundle is sealed too, then verify strictly.
codesign --force --sign - --timestamp=none "$WORK/plugin-root/Jung.component"
codesign --verify --deep --strict "$WORK/plugin-root/Jung.component"

{
    cat <<'EOF'
#!/bin/bash
# Make macOS forget its cached list of Audio Units so hosts see Jung right away.
killall -9 AudioComponentRegistrar 2>/dev/null || true
# 0.47.0 renamed the factory samples: delete the old-named files an earlier Jung installed
# (only those names; songs that use them are translated to the new names by Jung itself).
SAMPLES="/Library/Application Support/NY/Jung/Samples"
if [[ -d "$SAMPLES" ]]; then
    while IFS= read -r old; do
        [[ -n "$old" ]] && rm -f "$SAMPLES/$old"
    done <<'NAMES'
EOF
    "$TOOL" legacy-sample-files
    cat <<'EOF'
NAMES
fi
exit 0
EOF
} > "$WORK/scripts/postinstall"
chmod 755 "$WORK/scripts/postinstall"

# The installer must not "relocate" the bundle to a stray copy elsewhere on disk.
pkgbuild --analyze --root "$WORK/plugin-root" "$WORK/component.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/component.plist"
pkgbuild --root "$WORK/plugin-root" \
         --component-plist "$WORK/component.plist" \
         --scripts "$WORK/scripts" \
         --identifier "$IDENTIFIER.component" \
         --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/Components" \
         "$WORK/JungComponent.pkg"

# --- 2b. Samples package ------------------------------------------------------------------
pkgbuild --root "$WORK/samples-root" \
         --identifier "$IDENTIFIER.samples" \
         --version "$VERSION" \
         --ownership recommended \
         --install-location "/Library/Application Support/NY/Jung/Samples" \
         "$WORK/JungSamples.pkg"

# --- 3. Product archive (the installer the user double-clicks) ----------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Jung $VERSION</h2>
<p>A drum machine for jungle and drum&amp;bass by NY, as an Audio Unit instrument: 8 voices
(synth or sample), a pattern generator with Grooves, stored variations and aftertouch.</p>
<p>This installs, for all users:</p>
<ul>
<li><b>Jung.component</b> into <code>/Library/Audio/Plug-Ins/Components</code></li>
<li>the factory samples ($SAMPLE_COUNT sounds) into <code>/Library/Application Support/NY/Jung/Samples</code></li>
</ul>
<p>You will be asked for your Mac's password. Requires a Mac with Apple Silicon (M1 or later)
and macOS 12 or later.</p>
</body></html>
EOF

cat > "$WORK/resources/conclusion.html" <<'EOF'
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Jung is installed</h2>
<p>If Logic Pro or GarageBand is open, quit it completely (Cmd-Q) and open it again.</p>
<p>Then create a Software Instrument track and choose <b>AU Instruments &rarr; NY &rarr; Jung</b>.</p>
<p>Press Play and hold a key from C3 up to start a pattern; C1 to G1 play the 8 drums directly.</p>
</body></html>
EOF

cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Jung $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions><os-version min="12.0"/></allowed-os-versions>
    </volume-check>
    <choices-outline><line choice="default"/></choices-outline>
    <choice id="default" title="Jung">
        <pkg-ref id="$IDENTIFIER.component"/>
        <pkg-ref id="$IDENTIFIER.samples"/>
    </choice>
    <pkg-ref id="$IDENTIFIER.component" version="$VERSION">JungComponent.pkg</pkg-ref>
    <pkg-ref id="$IDENTIFIER.samples" version="$VERSION">JungSamples.pkg</pkg-ref>
</installer-gui-script>
EOF

productbuild --distribution "$WORK/distribution.xml" \
             --resources "$WORK/resources" \
             --package-path "$WORK" \
             "$WORK/zip/Jung $VERSION/$PKG_NAME"

# --- 4. Read-me + zip ---------------------------------------------------------------------
cat > "$WORK/zip/Jung $VERSION/READ ME FIRST.txt" <<EOF
Jung $VERSION - drum machine for jungle & drum'n'bass (Audio Unit) by NY
=========================================================================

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

3. Follow the installer. It asks for your Mac's password because it installs for
   all users: the plugin into /Library/Audio/Plug-Ins/Components and the factory
   samples into /Library/Application Support/NY/Jung/Samples.

4. Quit Logic / GarageBand completely (Cmd-Q) if it was open, and reopen it.


USE
---
Create a Software Instrument track and choose:  AU Instruments > NY > Jung
Then open "Jung - Getting Started.pdf" (in this folder): how to play patterns from
the keyboard, bend them with aftertouch and the wheels, change kits and edit Grooves.


UNINSTALL
---------
In Finder choose Go > Go to Folder... and move these to the Trash (it asks for your password):
    /Library/Audio/Plug-Ins/Components/Jung.component
    /Library/Application Support/NY/Jung
Your own Grooves are in ~/Library/Application Support/NY/Jung/User Grooves.
EOF

# The Getting Started guide (usage only), printed from docs/guide with this build's screenshots.
"$ROOT/Tools/make_guide.sh" "$WORK/zip/Jung $VERSION/Jung - Getting Started.pdf"
# 1.1.0: the libraries' licence texts (makeasound and its parts, Apple's AudioUnitSDK, fmt, miniaudio ask that their
# notices travel with the plug-in).
cp "$ROOT/docs/licenses.txt" "$WORK/zip/Jung $VERSION/Licenses.txt"

rm -f "$DIST/$ZIP_NAME"
ditto -c -k --norsrc --noextattr --noacl --keepParent "$WORK/zip/Jung $VERSION" "$DIST/$ZIP_NAME"

# --- 5. Checks (without installing) -------------------------------------------------------
CHECK="$WORK/check"
rm -rf "$CHECK"
pkgutil --expand-full "$WORK/zip/Jung $VERSION/$PKG_NAME" "$CHECK"
grep -q 'install-location="/Library/Audio/Plug-Ins/Components"' "$CHECK/JungComponent.pkg/PackageInfo"
grep -q 'relocatable="false"' "$CHECK/JungComponent.pkg/PackageInfo" || grep -q 'BundleIsRelocatable' "$WORK/component.plist"
grep -q 'install-location="/Library/Application Support/NY/Jung/Samples"' "$CHECK/JungSamples.pkg/PackageInfo"
codesign --verify --deep --strict "$CHECK/JungComponent.pkg/Payload/Jung.component"
[[ -f "$CHECK/JungSamples.pkg/Payload/library.json" ]]
PAYLOAD_COUNT="$(find "$CHECK/JungSamples.pkg/Payload" -name '*.wav' | wc -l | tr -d ' ')"
[[ "$PAYLOAD_COUNT" == "$SAMPLE_COUNT" ]] || { echo "error: $PAYLOAD_COUNT of $SAMPLE_COUNT samples in the package" >&2; exit 1; }
[[ -x "$CHECK/JungComponent.pkg/Scripts/postinstall" ]]
# Every sample the plugin's kits and presets name must be in the package (the imported kits too:
# a library built without Content/Imported would otherwise ship silently incomplete).
# (0.47.0: names have spaces, so they are read line by line.) The Jungle OG pack's breaks (0.107.0) are not Jung's:
# they ship only in the separate private pack installer.
# 1.7.0: the kits of THIS build (the source also names kits only the owner's builds have)
REFERENCED="$("$TOOL" referenced-samples | grep -v '^Breaks/DevBreak_' | grep -v '^JungleOG/' | sort -u)"
# 1.7.0 (the owner): the downloads ship only what they play: any other sample in the package stops the installer
NOT_ALLOWED=""
[[ "$LOCAL" == 1 ]] || NOT_ALLOWED="$("$TOOL" samples-not-allowed "$CHECK/JungSamples.pkg/Payload")"
[[ -z "$NOT_ALLOWED" ]] || { echo "error: the package holds samples this build may not ship:" >&2; echo "$NOT_ALLOWED" >&2; exit 1; }
MISSING=""
while IFS= read -r id; do
    [[ -f "$CHECK/JungSamples.pkg/Payload/$id.wav" ]] || MISSING="$MISSING [$id]"
done <<< "$REFERENCED"
# No old (pre-0.47.0) name may be shipped, and the postinstall must delete them.
LEGACY="$("$TOOL" legacy-sample-files)"
while IFS= read -r old; do
    [[ ! -f "$CHECK/JungSamples.pkg/Payload/$old" ]] || MISSING="$MISSING [old name shipped: $old]"
done <<< "$LEGACY"
grep -q 'Pushy/Kick.wav' "$CHECK/JungComponent.pkg/Scripts/postinstall" || { echo "error: the postinstall does not list the old sample names" >&2; exit 1; }
[[ -z "$MISSING" ]] || { echo "error: samples named by the plugin are not in the package:$MISSING" >&2; exit 1; }
REF_COUNT="$(echo "$REFERENCED" | wc -l | tr -d ' ')"
# (Listed first: with pipefail, "unzip | grep -q" fails at random when grep stops reading early.)
ZIP_LIST="$(unzip -l "$DIST/$ZIP_NAME")"
[[ "$ZIP_LIST" == *"Jung - Getting Started.pdf"* ]] || { echo "error: the guide is not in the zip" >&2; exit 1; }
[[ "$ZIP_LIST" == *"Licenses.txt"* ]] || { echo "error: the licence notices are not in the zip" >&2; exit 1; }

echo "Checked: install locations, bundle signature, postinstall, $PAYLOAD_COUNT samples + library.json ($REF_COUNT named by the plugin, all present), the guide"
echo "Built $DIST/$ZIP_NAME ($(du -h "$DIST/$ZIP_NAME" | cut -f1))"

# The owner's rule (2026-12-10, replaces the 0.54.0 "move to Older Installers"): once a new installer is built and
# checked, the previous Jung installers are deleted (to the Trash), here and in DEV/Misc/Older Installers. Other
# products' zips (Mug Synth, Wuv ...) and the Jungle OG pack are not touched.
# (1.5.4: the local and the public one stay side by side: each replaces only its own kind.)
if [[ "$LOCAL" == 1 ]]; then OLD="Jung-LOCAL-[0-9]*-macOS-AppleSilicon.zip"; else OLD="Jung-[0-9]*-macOS-AppleSilicon.zip"; fi
jung_trash_old_zips "$DIST" "$OLD" "$ZIP_NAME"

# Not published from here (the owner's rule, 2026-12-06, second version): after a passing build the owner is asked
# whether to publish; only on "Publish" does Tools/publish_release.sh run.
