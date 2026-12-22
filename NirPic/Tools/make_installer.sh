#!/bin/bash
# Builds the macOS installer for NirPic: a plain .pkg (no zip, no read-me; user's
# choice, 2026-11-27).
#
#   Tools/make_installer.sh [output-folder]     (builds the app first)
#
# Output: <output-folder>/NirPic <version>.pkg
#         The output folder defaults to "Utilities Inst" beside the project (user's
#         choice, 2026-11-27) when it exists, otherwise to <build folder>/dist (never into the
#         project folder). Staging happens in <build folder>/installer, outside Google Drive.
#         Previous "NirPic *.pkg" files in the output folder are then DELETED (user's
#         rule, 2026-11-27), only after the new pkg was built and checked. Other files in that
#         shared folder (other utilities' installers, README.txt) are never touched.
#
#   1. pkgbuild     wraps the .app in a component package installed to /Applications.
#   2. productbuild wraps that in the friendly installer (welcome page, Apple Silicon + macOS 13 checks).
#
# Signing (.github/apple_sign.sh at the repository root, 2026-12-22): on a Mac with the Developer ID certificates the app and the package are
# signed and Apple checks them. Elsewhere they are not (NY_UNSIGNED=1 too), and the recipient approves the package once in
# System Settings > Privacy & Security.

set -euo pipefail
export COPYFILE_DISABLE=1   # no "._" files in the package
. "$(dirname "$0")/paths.sh"
. "$ROOT/../.github/apple_sign.sh"  # ny_sign_bundle, NY_PKG_SIGN, ny_notarize

"$ROOT/Tools/build.sh"

WORK="$BUILD_DIR/installer"
refuse_drive "$WORK/" "installer staging"
if [[ $# -ge 1 ]]; then
    [[ -d "$1" ]] || { echo "error: output folder '$1' does not exist" >&2; exit 1; }
    DIST="$(cd "$1" && pwd)"
elif [[ -d "$ROOT/../Utilities Inst" ]]; then
    DIST="$(cd "$ROOT/../Utilities Inst" && pwd)"
else
    DIST="$BUILD_DIR/dist"
fi
IDENTIFIER="com.ny.nirpic"
PKG_NAME="NirPic $VERSION.pkg"

rm -rf "$WORK"
mkdir -p "$WORK/root" "$WORK/resources" "$DIST"

# --- 1. Component package ---------------------------------------------------------------
ditto "$APP" "$WORK/root/NirPic.app"
xattr -cr "$WORK/root"
ny_sign_bundle "$WORK/root/NirPic.app"

# Always install into /Applications, even if another copy exists elsewhere on disk.
pkgbuild --analyze --root "$WORK/root" "$WORK/component.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/component.plist"

pkgbuild --root "$WORK/root" \
         --component-plist "$WORK/component.plist" \
         --identifier "$IDENTIFIER.app" \
         --version "$VERSION" \
         --install-location "/Applications" \
         "$WORK/NirPicApp.pkg"

# --- 2. Product archive -------------------------------------------------------------------
cat > "$WORK/resources/welcome.html" <<EOF
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>NirPic $VERSION</h2>
<p>Resizes JPEG, PNG and HEIC images by a percentage and saves the results as new JPEG files.
The original images are never changed.</p>
<p>This installs <b>NirPic.app</b> into your <code>Applications</code> folder.
You will be asked for your Mac's password.</p>
<p>Requires a Mac with Apple Silicon (M1 or later) and macOS 13 or later.</p>
</body></html>
EOF

cat > "$WORK/resources/conclusion.html" <<'EOF'
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px;">
<h2>NirPic is installed</h2>
<p>Open it from your Applications folder, or select images in Finder, right-click, and choose
<b>Open With &rarr; NirPic</b>.</p>
</body></html>
EOF

cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>NirPic $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions><os-version min="13.0"/></allowed-os-versions>
    </volume-check>
    <choices-outline><line choice="default"/></choices-outline>
    <choice id="default" title="NirPic">
        <pkg-ref id="$IDENTIFIER.app"/>
    </choice>
    <pkg-ref id="$IDENTIFIER.app" version="$VERSION">NirPicApp.pkg</pkg-ref>
</installer-gui-script>
EOF

productbuild --distribution "$WORK/distribution.xml" \
             --resources "$WORK/resources" \
             --package-path "$WORK" \
             ${NY_PKG_SIGN[@]+"${NY_PKG_SIGN[@]}"} "$WORK/$PKG_NAME"
ny_notarize "$WORK/$PKG_NAME"

# Check the new pkg before removing anything, so there is always a working installer.
pkgutil --payload-files "$WORK/$PKG_NAME" | grep -q "NirPic.app/Contents/MacOS/NirPic" \
    || { echo "error: the new pkg is incomplete; previous installers kept" >&2; exit 1; }
rm -f "$DIST/$PKG_NAME"
mv "$WORK/$PKG_NAME" "$DIST/$PKG_NAME"

# Keep only the newest NirPic installer: delete earlier ones (user's rule, 2026-11-27).
# Matches "NirPic *.pkg" and the installers from before the app was renamed ("Image Resizer
# *.pkg", "ImageResizer-*.zip") only, so other utilities' installers in the folder are safe.
for old in "$DIST"/"NirPic "*.pkg "$DIST"/"Image Resizer "*.pkg "$DIST"/ImageResizer-*.zip; do
    [[ -e "$old" && "$old" != "$DIST/$PKG_NAME" ]] || continue
    rm -f "$old"
    echo "Deleted previous installer $(basename "$old")"
done

rm -rf "$WORK"
echo "Built $DIST/$PKG_NAME"

# Publishing to GitHub Releases is NOT automatic (user's rule, 2026-12-06): after a successful
# build, Claude asks whether to publish and runs Tools/publish_release.sh only on "Publish".
