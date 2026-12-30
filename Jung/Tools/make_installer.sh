#!/bin/bash
# Builds Jung's macOS installer: one .pkg (since 1.7.1 the download itself, no zip round it; the owner, 2026-12-22, for
# every NY app) that installs the plug-in, its factory sample library and, into /Applications/NY Plug-ins, the Getting
# Started guide (which the window's "?" opens), a read-me and the licences. Same approach as Mug Synth's installer.
#
#   Tools/make_installer.sh [output-folder]     (run after Tools/build.sh)
#
# Output: Jung-<version>-macOS-AppleSilicon.pkg        a public build (what a release publishes), in
#                                                      DEV/INSTALLERS/GitHub Installers (1.7.1)
#         Jung-LOCAL-<version>-macOS-AppleSilicon.pkg  the owner's own build (every preset): DEV/INSTALLERS, never published
#         Without DEV/INSTALLERS: <build>/dist. A given folder must already exist and be outside Google Drive.
#         Older Jung installers of the same kind (.pkg and .zip) go to the Trash once the new one is checked.
#
# How it works:
#   1. JungTool     generates the factory sample library (every sound made by Jung's engine).
#   2. pkgbuild     makes three component packages:
#                     - the plugin  -> /Library/Audio/Plug-Ins/Components (all users), signed (.github/apple_sign.sh)
#                     - the samples -> /Library/Application Support/NY/Jung/Samples
#                     - the guide, read-me and licences -> /Applications/NY Plug-ins (.github/ny_docs.sh)
#                   The plugin package's postinstall makes macOS re-scan Audio Units.
#   3. productbuild wraps them in one installer (title, welcome, Apple-Silicon-only and macOS 12+ checks), signed, and
#                   Apple checks it (notarized: needs this Mac unlocked and online). On a Mac without the certificates
#                   (or NY_UNSIGNED=1) it is unsigned, as before.
#   4. checks       expands the finished .pkg and verifies install locations, signatures, and that every sample and
#                   document is inside (no installing needed).

set -euo pipefail

source "$(dirname "$0")/paths.sh"   # JUNG_ROOT, JUNG_BUILD (~/Library/Caches/NY Builds/Jung, never in Drive), jung_guard_temp
ROOT="$JUNG_ROOT"
BUILD="$JUNG_BUILD"
. "$ROOT/../.github/apple_sign.sh"   # NY_SIGNED, ny_sign_bundle, NY_PKG_SIGN, ny_notarize
. "$ROOT/../.github/ny_docs.sh"      # NY_DOCS_DIR, ny_docs_package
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
BASS_COMPONENT="$BUILD/AU/JungBass.component"   # 1.11.0: JungBass comes in the same installer
[[ -d "$BASS_COMPONENT" ]] || { echo "error: $BASS_COMPONENT not found - run Tools/build.sh first" >&2; exit 1; }
[[ -x "$TOOL" ]] || { echo "error: $TOOL not found - run Tools/build.sh first" >&2; exit 1; }

VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"
[[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$BASS_COMPONENT/Contents/Info.plist")" == "$VERSION" ]] || { echo "error: JungBass is another version" >&2; exit 1; }
# 1.5.4: which Jung this is, by the build and by the plug-in itself (its Grooves are readable text inside it)
HELD=0
for id in produce2 pushy2; do
    IN=0
    for p in Jung JungBass; do   # (both plug-ins, or neither)
        if LC_ALL=C grep -aqE "\"id\": *\"$id\"" "$BUILD/AU/$p.component/Contents/MacOS/$p"; then IN=$((IN + 1)); fi
    done
    [[ "$IN" != 1 ]] || { echo "error: Jung and JungBass are different builds" >&2; exit 1; }
    [[ "$IN" == 0 ]] || HELD=$((HELD + 1))
done
if [[ "$LOCAL" == 1 ]]; then
    [[ "$HELD" == 2 ]] || { echo "error: a local build without the local presets ($HELD of 2)" >&2; exit 1; }
    OUT_NAME="Jung-LOCAL-$VERSION-macOS-AppleSilicon.pkg"
else
    [[ "$HELD" == 0 ]] || { echo "error: a public build holds $HELD of the local presets' Grooves" >&2; exit 1; }
    OUT_NAME="Jung-$VERSION-macOS-AppleSilicon.pkg"
fi

rm -rf "$WORK"
mkdir -p "$WORK/plugin-root" "$WORK/samples-root" "$WORK/scripts" "$WORK/resources" "$WORK/zip/Jung $VERSION" "$DIST"

# --- 1. Factory samples -------------------------------------------------------------------
"$TOOL" factory-library "$WORK/samples-root" "$ROOT/Content/Imported"
# The owner's own build: the private add-on packs built in, so one installer has everything (never in the downloads')
PRIVATE_PACKS=0
if [[ "$LOCAL" == 1 && -f "$ROOT/Content/Private/PrivatePacks.inc" ]]; then
    "$TOOL" private-packs "$ROOT/Content/Private" "$WORK/samples-root"
    PRIVATE_PACKS=1
fi
chmod -R a+rX "$WORK/samples-root"
SAMPLE_COUNT="$(find "$WORK/samples-root" -name '*.wav' | wc -l | tr -d ' ')"

# --- 2a. Plugin package -------------------------------------------------------------------
ditto "$COMPONENT" "$WORK/plugin-root/Jung.component"
ditto "$BASS_COMPONENT" "$WORK/plugin-root/JungBass.component"
xattr -cr "$WORK/plugin-root"          # drop Finder/quarantine metadata from the payload
# Apple Silicon only loads signed code: signed with the Developer ID (hardened runtime) where this Mac has it, else
# ad hoc; then verified strictly (.github/apple_sign.sh).
ny_sign_bundle "$WORK/plugin-root/Jung.component"
ny_sign_bundle "$WORK/plugin-root/JungBass.component"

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
for i in 0 1; do plutil -replace $i.BundleIsRelocatable -bool NO "$WORK/component.plist"; done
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

# --- 2c. The guide, read-me and licences -> /Applications/NY Plug-ins (where the window's "?" finds the guide) -----
GUIDE="Jung - Getting Started.pdf"
# (also kept at <build>/installer/zip/Jung <version>/: .github/mac_release.sh hands it to the Windows installer)
"$ROOT/Tools/make_guide.sh" "$WORK/zip/Jung $VERSION/$GUIDE"
if [[ -n "$NY_SIGNED" ]]; then
    OPENING="Double-click \"$OUT_NAME\" and follow the installer."
else
    OPENING="Double-click \"$OUT_NAME\". macOS may say it can't verify it (this build isn't signed): click \"Done\",
   then System Settings > Privacy & Security > \"Open Anyway\", and confirm."
fi
cat > "$WORK/readme.txt" <<EOF
Jung $VERSION - drum machine for jungle & drum'n'bass (Audio Unit) by NY
=========================================================================

Requirements: a Mac with Apple Silicon (M1 or later), macOS 12 or later,
and an Audio Unit host such as Logic Pro or GarageBand.


INSTALL
-------
1. $OPENING

2. It asks for your Mac's password because it installs for all users: the plugins into
   /Library/Audio/Plug-Ins/Components, the factory samples into
   /Library/Application Support/NY/Jung/Samples, and this read-me, the guide and the
   licences into $NY_DOCS_DIR.

3. Quit Logic / GarageBand completely (Cmd-Q) if it was open, and reopen it.


USE
---
Create a Software Instrument track and choose:  AU Instruments > NY > Jung
(or JungBass: Jung's bass alone, to play note by note on a track of its own)
Then open "$GUIDE" (in this folder, or with the small "?" at the bottom left of
Jung's window): how to play patterns from the keyboard, bend them with aftertouch and the
wheels, change kits and edit Grooves.


UNINSTALL
---------
In Finder choose Go > Go to Folder... and move these to the Trash (it asks for your password):
    /Library/Audio/Plug-Ins/Components/Jung.component
    /Library/Audio/Plug-Ins/Components/JungBass.component
    /Library/Application Support/NY/Jung
Then move Jung's files in this folder to the Trash.
Your own Grooves are in ~/Library/Application Support/NY/Jung/User Grooves.
EOF
# (the libraries' licences ask that their notices travel with the plug-in)
ny_docs_package "Jung" "$VERSION" "$IDENTIFIER.docs" "$WORK/JungDocs.pkg" "$WORK/readme.txt" "$ROOT/docs/licenses.txt" "$WORK/zip/Jung $VERSION/$GUIDE"

# --- 3. Product archive (the installer the user double-clicks) ----------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Jung $VERSION</h2>
<p>A drum machine for jungle and drum&amp;bass by NY, as an Audio Unit instrument: 8 voices
(synth or sample), a pattern generator with Grooves, stored variations and aftertouch.</p>
<p>This installs, for all users:</p>
<ul>
<li><b>Jung</b> and <b>JungBass</b> (its bass alone, played note by note) into <code>/Library/Audio/Plug-Ins/Components</code></li>
<li>the factory samples ($SAMPLE_COUNT sounds) into <code>/Library/Application Support/NY/Jung/Samples</code></li>
<li>its Getting Started guide, read-me and licences into <code>$NY_DOCS_DIR</code></li>
</ul>
<p>You will be asked for your Mac's password. Requires a Mac with Apple Silicon (M1 or later)
and macOS 12 or later.</p>
</body></html>
EOF

cat > "$WORK/resources/conclusion.html" <<'EOF'
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>Jung is installed</h2>
<p>If Logic Pro or GarageBand is open, quit it completely (Cmd-Q) and open it again.</p>
<p>Then create a Software Instrument track and choose <b>AU Instruments &rarr; NY &rarr; Jung</b> (or <b>JungBass</b>, its bass alone).</p>
<p>The Getting Started guide is in <b>Applications &gt; NY Plug-ins</b>; the small <b>?</b> at the bottom left of
Jung's window opens it too.</p>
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
        <pkg-ref id="$IDENTIFIER.docs"/>
    </choice>
    <pkg-ref id="$IDENTIFIER.component" version="$VERSION">JungComponent.pkg</pkg-ref>
    <pkg-ref id="$IDENTIFIER.samples" version="$VERSION">JungSamples.pkg</pkg-ref>
    <pkg-ref id="$IDENTIFIER.docs" version="$VERSION">JungDocs.pkg</pkg-ref>
</installer-gui-script>
EOF

productbuild --distribution "$WORK/distribution.xml" \
             --resources "$WORK/resources" \
             --package-path "$WORK" \
             ${NY_PKG_SIGN[@]+"${NY_PKG_SIGN[@]}"} \
             "$WORK/$OUT_NAME"
ny_notarize "$WORK/$OUT_NAME"

# --- 5. Checks (without installing) -------------------------------------------------------
CHECK="$WORK/check"
rm -rf "$CHECK"
pkgutil --expand-full "$WORK/$OUT_NAME" "$CHECK"
grep -q 'install-location="/Library/Audio/Plug-Ins/Components"' "$CHECK/JungComponent.pkg/PackageInfo"
grep -q 'relocatable="false"' "$CHECK/JungComponent.pkg/PackageInfo" || grep -q 'BundleIsRelocatable' "$WORK/component.plist"
grep -q 'install-location="/Library/Application Support/NY/Jung/Samples"' "$CHECK/JungSamples.pkg/PackageInfo"
for p in Jung JungBass; do codesign --verify --deep --strict "$CHECK/JungComponent.pkg/Payload/$p.component"; done
[[ "$(grep -c 'relocatable="true"' "$CHECK/JungComponent.pkg/PackageInfo")" == 0 ]]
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
# Add-on packs: built in only in the owner's own installer; the downloads' must have none
PACK_FILES="$(find "$CHECK/JungSamples.pkg/Payload" -maxdepth 1 \( -name 'addon-*.json' -o -name 'library-*.json' \) | wc -l | tr -d ' ')"
if [[ "$LOCAL" == 1 ]]; then
    [[ "$PRIVATE_PACKS" == 0 || "$PACK_FILES" -ge 2 ]] || { echo "error: the private packs are not in the package" >&2; exit 1; }
else
    [[ "$PACK_FILES" == 0 ]] || { echo "error: the downloads' package holds an add-on pack" >&2; exit 1; }
fi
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
DOCS="$(find "$CHECK/JungDocs.pkg/Payload" -type f | sed "s#^$CHECK/JungDocs.pkg/Payload/##")"
for f in "$GUIDE" "Jung - Read Me.txt" "Licences/Jung - Licences.txt"; do
    [[ "$DOCS" == *"$f"* ]] || { echo "error: the installer lacks \"$f\"" >&2; exit 1; }
done
grep -q "install-location=\"$NY_DOCS_DIR\"" "$CHECK/JungDocs.pkg/PackageInfo"
mv -f "$WORK/$OUT_NAME" "$DIST/$OUT_NAME"

echo "Checked: install locations, bundle signature, postinstall, $PAYLOAD_COUNT samples + library.json ($REF_COUNT named by the plugin, all present), the guide, read-me and licences${NY_SIGNED:+, signed and accepted by Apple}"
echo "Built $DIST/$OUT_NAME ($(du -h "$DIST/$OUT_NAME" | cut -f1))"

# The owner's rule (2026-12-10, replaces the 0.54.0 "move to Older Installers"): once a new installer is built and
# checked, the previous Jung installers are deleted (to the Trash), here and in DEV/Misc/Older Installers. Other
# products' zips (Mug Synth, Wuv ...) and the Jungle OG pack are not touched.
# (1.5.4: the local and the public one stay side by side: each replaces only its own kind.)
# (1.7.1: the installer is a .pkg; earlier ones were zips: both kinds go)
for ext in pkg zip; do
    if [[ "$LOCAL" == 1 ]]; then OLD="Jung-LOCAL-[0-9]*-macOS-AppleSilicon.$ext"; else OLD="Jung-[0-9]*-macOS-AppleSilicon.$ext"; fi
    jung_trash_old_zips "$DIST" "$OLD" "$OUT_NAME"
done

# Not published from here (the owner's rule, 2026-12-06, second version): after a passing build the owner is asked
# whether to publish; only on "Publish" does Tools/publish_release.sh run.
