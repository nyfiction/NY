#!/bin/bash
# Makes an NY app's macOS release on THIS Mac and hands it to the GitHub pipeline (since 2026-12-15, the owner's
# decision: GitHub's Apple Silicon Mac machines stopped starting for this account, so GitHub builds Windows only).
#
#   .github/mac_release.sh <app> [--no-dispatch]          app: wuv | wuvi | chop | mug | ox | jung | eeq | deep | deepfuzz | deepmorph
#
# 1. Checks out the app's release tag (<app>-v<version>, the version in <App>/CMakeLists.txt on main, unless
#    NY_RELEASE_VERSION says otherwise) into a clean folder outside Drive: the build uses exactly the tagged code,
#    never uncommitted files. The tag must already be pushed, and cleared by .github/legal_check.py.
# 2. Runs what GitHub's macOS job used to run there: build, tests, installer, guide, screenshot, and the pieces the
#    Windows installer shares (guides, Chop's factory presets and credits, Jung's sample library).
#    (Mug, Ox, Eeq and Deep: the auval / Stressor checks are not run here, because they install into this Mac: the app's own
#    session runs them on its build before the release.)
# 3. Packs those pieces as mac-pieces.tar.gz into a DRAFT release "<tag>-mac" on nyfiction/NY (drafts are not
#    public), laid out as the old job's artifacts, replacing an older draft of the same app.
# 4. Starts the app's workflow on the tag: its "macos" job now fetches these pieces, the Windows builds run on GitHub,
#    and for a tag the Windows installer is made and ci_publish publishes both (Mac .pkg, Windows .zip).
# 5. Copies the macOS installer (.pkg) into DEV/INSTALLERS (INSTALLERS/GitHub Installers for an app that also has a local installer).
#
# Needs: gh signed in (with "repo" and "workflow" access), the app's usual build tools. Jung also needs its private
# sample sources in Jung/Content/Imported of this checkout.
set -euo pipefail

APP="${1:?usage: .github/mac_release.sh <wuv|wuvi|chop|mug|ox|jung|eeq|deep|deepfuzz|deepmorph> [--no-dispatch]}"
DISPATCH=1; [[ "${2:-}" == "--no-dispatch" ]] && DISPATCH=
DEV="$(cd "$(dirname "$0")/.." && pwd)"
REPO="nyfiction/NY"

case "$APP" in
    wuv)  DIR="Wuv";       PROJ="Wuv";       PREFIX="WUV"  ;;
    wuvi) DIR="Wuvi";      PROJ="Wuvi";      PREFIX="WUVI" ;;
    chop) DIR="Chop";      PROJ="Chop";      PREFIX="CHOP" ;;
    mug)  DIR="Mug Synth"; PROJ="MugSynth";  PREFIX="MUG"  ;;
    ox)   DIR="Ox";        PROJ="Ox";        PREFIX="OX"   ;;
    jung) DIR="Jung";      PROJ="Jung";      PREFIX="JUNG" ;;
    eeq)  DIR="Eeq";       PROJ="Eeq";       PREFIX="EEQ"  ;;
    deep) DIR="Deep";      PROJ="Deep";      PREFIX="DEEP" ;;
    deepfuzz) DIR="DeepFuzz"; PROJ="DeepFuzz"; PREFIX="DEEPFUZZ" ;;
    deepmorph) DIR="DeepMorph"; PROJ="DeepMorph"; PREFIX="DEEPMORPH" ;;
    *) echo "error: unknown app '$APP'" >&2; exit 1 ;;
esac

VERSION="${NY_RELEASE_VERSION:-$(sed -n 's/^project([A-Za-z]* VERSION \([0-9.]*\).*/\1/p' "$DEV/$DIR/CMakeLists.txt" | head -1)}"
[[ -n "$VERSION" ]] || { echo "error: no version in $DIR/CMakeLists.txt" >&2; exit 1; }
TAG="$APP-v$VERSION"
git -C "$DEV" fetch -q origin "refs/tags/$TAG:refs/tags/$TAG" 2>/dev/null \
    || { echo "error: tag $TAG isn't on GitHub: commit, tag and push it first" >&2; exit 1; }

# Legal: nothing is released before the Legal Dept. session approved this version (the owner, 2026-12-22); a version with
# no new text, sound, picture or library since its last approval passes by itself.
"$DEV/.github/legal_check.py" check "$APP" "$TAG" || { echo "error: $TAG isn't cleared by the legal check" >&2; exit 1; }

# One release at a time on this Mac (side by side, the speed tests fail): a second one waits here for its turn.
LOCK="$HOME/Library/Caches/NY Builds/mac-release.lock"; mkdir -p "$(dirname "$LOCK")"
SAID=
until mkdir "$LOCK" 2>/dev/null; do
    OTHER="$(cat "$LOCK/pid" 2>/dev/null || true)"
    if [[ -n "$OTHER" ]] && ! kill -0 "$OTHER" 2>/dev/null; then rm -rf "$LOCK"; continue; fi   # (left by a stopped one)
    if [[ -z "$OTHER" && -n "$(find "$LOCK" -maxdepth 0 -mmin +2 2>/dev/null)" ]]; then rm -rf "$LOCK"; continue; fi   # (stopped before it wrote its number)
    [[ -n "$SAID" ]] || { echo "== $TAG waits: another release is running ($(cat "$LOCK/tag" 2>/dev/null || true))"; SAID=1; }
    sleep 10
done
echo $$ > "$LOCK/pid"; echo "$TAG" > "$LOCK/tag"
trap 'rm -rf "$LOCK"' EXIT

# Everything outside Drive.
WORK="$HOME/Library/Caches/NY Builds/mac-release/$TAG"
SRC="$WORK/src"; OUT="$WORK/out"; PIECES="$WORK/pieces"
rm -rf "$WORK"; mkdir -p "$OUT" "$PIECES"
git -C "$DEV" worktree prune
git -C "$DEV" worktree add -q --detach "$SRC" "$TAG"
trap 'git -C "$DEV" worktree remove --force "$SRC" 2>/dev/null || true; rm -rf "$LOCK"' EXIT
cd "$SRC"
export CPM_SOURCE_CACHE="$HOME/Library/Caches/NY Builds/cpm-release"
export "${PREFIX}_BUILD_DIR=$OUT/build" "${PREFIX}_INSTALLERS=$OUT/installers" "${PREFIX}_TRASH_DIR=$OUT/trash"
B="$OUT/build"; I="$OUT/installers"
mkdir -p "$I" "$OUT/trash"
echo "== $TAG: building from a clean checkout of the tag ($(git rev-parse --short HEAD))"

piece() { local name="$1"; shift; mkdir -p "$PIECES/$name"; for f in "$@"; do cp -R "$f" "$PIECES/$name/"; done; }   # (one old artifact)

case "$APP" in
    wuvi)
        Wuvi/Tools/build.sh
        Wuvi/Tools/make_installer.sh "$I"
        piece wuvi-macos "$I"/Wuvi-"$VERSION"-macOS-AppleSilicon.pkg "$B/guide/screenshot.png" ;;
    wuv)
        Wuv/Tools/build.sh
        piece wuv-macos "$I"/Wuv-"$VERSION"-macOS-AppleSilicon.pkg "$B/test-output/release/screenshot.png"
        piece wuv-guide "$B/installer/Wuv - Getting Started.pdf" ;;
    chop)
        Chop/Tools/build.sh
        Chop/Tools/make_screenshot.sh "$B/release-shot/screenshot.png"
        piece chop-macos "$I"/Chop-"$VERSION"-macOS-AppleSilicon.pkg "$B/release-shot/screenshot.png"
        mkdir -p "$PIECES/chop-shared"
        "$B/ChopTool" factory-presets "Chop/Content/Factory Presets" "$PIECES/chop-shared/Factory Presets" >/dev/null
        Chop/Tools/make_guide.sh "$PIECES/chop-shared/Chop - Getting Started.pdf"
        Chop/Tools/make_credits.sh "$PIECES/chop-shared/Credits and Licenses.txt" windows ;;
    mug)
        "Mug Synth/Tools/build.sh" --test
        "Mug Synth/Tools/make_installer.sh" "$I"
        piece mug-macos "$I"/MugSynth-"$VERSION"-macOS-AppleSilicon.pkg "$B/test-output/release/screenshot.png"
        mkdir -p "$PIECES/mug-guide"
        "Mug Synth/Tools/make_guide.sh" "$PIECES/mug-guide/Mug Synth - Getting Started.pdf" ;;
    ox)
        Ox/Tools/build.sh
        swift Ox/Tools/side_by_side.swift "$B/test-output/panel.png" "$B/test-output/panel-lite.png" "$B/test-output/screenshot.png"
        Ox/Tools/make_installer.sh "$I"
        piece ox-macos "$I"/Ox-"$VERSION"-macOS-AppleSilicon.pkg "$B/test-output/screenshot.png"
        mkdir -p "$PIECES/ox-guides"
        Ox/Tools/make_guide.sh "$PIECES/ox-guides/Ox - Getting Started.pdf"
        Ox/Tools/make_guide.sh --lite "$PIECES/ox-guides/OxLite - Getting Started.pdf" ;;
    eeq)
        Eeq/Tools/build.sh
        cp "$B/test-output/panel.png" "$B/test-output/screenshot.png"
        Eeq/Tools/make_installer.sh "$I"
        piece eeq-macos "$I"/Eeq-"$VERSION"-macOS-AppleSilicon.pkg "$B/test-output/screenshot.png"
        mkdir -p "$PIECES/eeq-guide"
        Eeq/Tools/make_guide.sh "$PIECES/eeq-guide/Eeq - Getting Started.pdf" ;;
    deep)
        Deep/Tools/build.sh
        cp "$B/test-output/panel-guide.png" "$B/test-output/screenshot.png"
        Deep/Tools/make_installer.sh "$I"
        piece deep-macos "$I"/Deep-"$VERSION"-macOS-AppleSilicon.pkg "$B/test-output/screenshot.png"
        mkdir -p "$PIECES/deep-guide"
        Deep/Tools/make_guide.sh "$PIECES/deep-guide/Deep - Getting Started.pdf" ;;
    deepfuzz)
        DeepFuzz/Tools/build.sh
        cp "$B/test-output/panel-notes.png" "$B/test-output/screenshot.png"
        DeepFuzz/Tools/make_installer.sh "$I"
        piece deepfuzz-macos "$I"/DeepFuzz-"$VERSION"-macOS-AppleSilicon.pkg "$B/test-output/screenshot.png"
        mkdir -p "$PIECES/deepfuzz-guide"
        DeepFuzz/Tools/make_guide.sh "$PIECES/deepfuzz-guide/DeepFuzz - Getting Started.pdf" ;;
    deepmorph)
        DeepMorph/Tools/build.sh   # (makes test-output/screenshot.png itself)
        DeepMorph/Tools/make_installer.sh "$I"
        piece deepmorph-macos "$I"/DeepMorph-"$VERSION"-macOS-AppleSilicon.pkg "$B/test-output/screenshot.png"
        mkdir -p "$PIECES/deepmorph-guide"
        DeepMorph/Tools/make_guide.sh "$PIECES/deepmorph-guide/DeepMorph - Getting Started.pdf" ;;
    jung)
        [[ -d "$DEV/Jung/Content/Imported" ]] || { echo "error: no Jung/Content/Imported (the private sample sources)" >&2; exit 1; }
        mkdir -p Jung/Content; rm -rf Jung/Content/Imported; cp -R "$DEV/Jung/Content/Imported" Jung/Content/Imported
        [[ ! -e Jung/Content/Private ]] || { echo "error: the tag holds Jung/Content/Private" >&2; exit 1; }
        JUNG_PUBLIC=1 Jung/Tools/build.sh   # (1.5.4: without the owner's local presets)
        Jung/Tools/make_installer.sh "$I"
        piece jung-macos "$I"/Jung-"$VERSION"-macOS-AppleSilicon.pkg "$B/test-output/release/screenshot.png"
        mkdir -p "$PIECES/jung-samples"; cp -R "$B/installer/samples-root/." "$PIECES/jung-samples/"
        piece jung-guide "$B"/installer/zip/*/"Jung - Getting Started.pdf" ;;
esac

MAC_PKG="$(find "$PIECES" -name "$PROJ-$VERSION-macOS-AppleSilicon.pkg" | head -1)"
[[ -s "$MAC_PKG" ]] || { echo "error: no $PROJ-$VERSION-macOS-AppleSilicon.pkg was made" >&2; exit 1; }
# The download pages say so: only a signed installer that Apple has checked is ever published (since 2026-12-22).
xcrun stapler validate -q "$MAC_PKG" && spctl -a -t install "$MAC_PKG" \
    || { echo "error: $(basename "$MAC_PKG") isn't signed and approved by Apple (.github/apple_sign.sh)" >&2; exit 1; }
[[ -n "$(find "$PIECES" -name screenshot.png)" ]] || { echo "error: no screenshot was made" >&2; exit 1; }

# The pieces, as a private draft release of nyfiction/NY (an older draft of this app is replaced).
tar -czf "$WORK/mac-pieces.tar.gz" -C "$PIECES" .
for old in $(gh api "repos/$REPO/releases?per_page=100" -q ".[] | select(.draft and (.tag_name | startswith(\"$APP-v\")) and (.tag_name | endswith(\"-mac\"))) | .id"); do
    gh api -X DELETE "repos/$REPO/releases/$old" >/dev/null
done
gh release create "$TAG-mac" "$WORK/mac-pieces.tar.gz" -R "$REPO" --draft --target main \
    --title "$TAG: macOS pieces (made on the owner's Mac; not a release)" \
    --notes "Read by .github/workflows/$APP.yml. Made by .github/mac_release.sh." >/dev/null
echo "== uploaded the macOS pieces (draft $TAG-mac)"

# An app with its own local installer (<App>-LOCAL-<version>-... in INSTALLERS, today only Jung): the published one goes
# to INSTALLERS/GitHub Installers (the owner, 2026-12-21).
DEST="INSTALLERS"
if compgen -G "$DEV/INSTALLERS/$PROJ-LOCAL-*-macOS-AppleSilicon.*" >/dev/null; then DEST="INSTALLERS/GitHub Installers"; fi
mkdir -p "$DEV/$DEST"
cp "$MAC_PKG" "$DEV/$DEST/"
echo "== $(basename "$MAC_PKG") is in DEV/$DEST"
"$DEV/.github/tidy_installers.sh"   # only the newest version of each installer stays there (the owner, 2026-12-20)

if [[ -n "$DISPATCH" ]]; then
    gh workflow run "$APP.yml" -R "$REPO" --ref main -f tag="$TAG"   # (main's workflow, building the tag)
    sleep 8
    echo "== started: $(gh run list -R "$REPO" --workflow "$APP.yml" -L 1 --json url -q '.[0].url')"
fi
