#!/bin/bash
# Publishes a Chop release on https://github.com/nyfiction/chop-releases from the GitHub build
# (.github/workflows/chop.yml, in the NY repository), as Wuv's does on wuv-releases.
#
#   Chop/Tools/ci_publish.sh <artifacts-folder>
#
# Needs: TAG = "chop-v<version>" (the pushed tag; it must match Chop/CMakeLists.txt), GH_TOKEN = a token that may write
# to nyfiction/chop-releases (the repository secret CHOP_RELEASES_TOKEN). CHOP_PUBLISH_DRY_RUN=1 writes nothing to
# GitHub: the README and notes go to ./publish-dry-run.
#
# What it does (as the Mac publisher, Tools/publish_release.sh, did until 2026-12-12):
#   - creates (or updates: the files replaced) release v<version> on chop-releases with Chop-<version>-macOS-AppleSilicon.pkg
#     (and, 2.20.0, Chop-<version>-Windows.zip when the Windows jobs made one), as Latest; older releases are never touched;
#   - the notes: the screenshot (pinned to its commit), docs/releases/<version>.md and a source-code line; refused if
#     they hold a path, an address, a recording name or an internal tool;
#   - commits screenshot.png and README.md (docs/releases/README.md) to chop-releases only when they changed, as the
#     account's no-reply address.
set -euo pipefail

ART="${1:?usage: ci_publish.sh <artifacts-folder>}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
REPO="nyfiction/chop-releases"
SOURCE_REPO="nyfiction/NY"
PRODUCT="Chop"
DRY="${CHOP_PUBLISH_DRY_RUN:-}"
DRY_DIR="$PWD/publish-dry-run"
[[ -z "$DRY" ]] || mkdir -p "$DRY_DIR"

VERSION="$(sed -n 's/^project(Chop VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[[ -n "$VERSION" ]] || { echo "error: no version in Chop/CMakeLists.txt" >&2; exit 1; }
[[ "${TAG:-}" == "chop-v$VERSION" ]] || { echo "error: tag '${TAG:-}' doesn't match Chop/CMakeLists.txt ($VERSION): tag chop-v$VERSION" >&2; exit 1; }
[[ -n "$DRY" || -n "${GH_TOKEN:-}" ]] || { echo "error: no CHOP_RELEASES_TOKEN secret (see .github/workflows/chop.yml)" >&2; exit 1; }

MAC_PKG="$(find "$ART" -name "$PRODUCT-$VERSION-macOS-AppleSilicon.pkg" | head -1)"
SHOT="$(find "$ART" -name screenshot.png | head -1)"
WIN_ZIP="$(find "$ART" -name "$PRODUCT-$VERSION-Windows.zip" | head -1)"   # (2.20.0: the VST3 for Windows)
[[ -n "$MAC_PKG" ]] || { echo "error: no macOS installer (.pkg) for $VERSION in $ART" >&2; exit 1; }
[[ -n "$SHOT" ]] || { echo "error: no screenshot in $ART" >&2; exit 1; }

# Release notes, for users: never paths, e-mail addresses, private recording names, internal tools or tests.
NOTES_FILE="$ROOT/docs/releases/$VERSION.md"
[[ -f "$NOTES_FILE" ]] || { echo "error: no release notes: Chop/docs/releases/$VERSION.md" >&2; exit 1; }
if grep -Eiq '(/Users|~/|[A-Za-z]:\\|DEV/|Builds/|Downloads|Library/|@|ChopTool|ChopTests|au-check|auval|snapshot|unit test|Fodera|Spector|Nir Voice|Voice Samples|Recording 20|\.(wav|aif|aiff|flac|mp3|mid)\b)' "$NOTES_FILE"; then
    echo "error: the release notes mention something private or internal; fix Chop/docs/releases/$VERSION.md" >&2
    exit 1
fi
NOTES="$(cat "$NOTES_FILE")"
NOTES+=$'\n\n'"**macOS:** requires macOS 12 or later on a Mac with Apple Silicon. Download the .pkg file below"
NOTES+=" and double-click it. It is signed with an Apple developer certificate and checked by Apple. It also installs the"
NOTES+=" Getting Started guide: the ? in Chop's window opens it."
if [[ -n "$WIN_ZIP" ]]; then
    NOTES+=$'\n\n'"**Windows (VST3):** requires Windows 10 or 11 (64-bit, Intel / AMD or Arm) and a music app that loads VST3"
    NOTES+=" instruments. Download the Windows zip below, open it and run the installer; if Windows SmartScreen stops it,"
    NOTES+=" click More info > Run anyway (the zip's READ ME FIRST explains each step)."
fi
NOTES+=$'\n\n'"Source code: https://github.com/$SOURCE_REPO (MIT licence)."

NAME="nyfiction"
NOREPLY="365631886+nyfiction@users.noreply.github.com"

# Puts a local file into chop-releases (one commit) unless it is already identical; prints the commit that last
# changed that file. GitHub's contents API: no clone needed.
put_file()   # repo path, local file, commit message
{
    local path="$1" file="$2" message="$3" remote body
    remote="$(gh api "repos/$REPO/contents/$path" -q .sha 2>/dev/null || true)"
    if [[ -n "$DRY" ]]; then
        cp "$file" "$DRY_DIR/$path"
        [[ "$remote" == "$(git hash-object "$file")" ]] && echo "dry run: $path unchanged" >&2 || echo "dry run: would update $path" >&2
        gh api "repos/$REPO/commits?path=$path&per_page=1" -q '.[0].sha' 2>/dev/null || echo main
        return
    fi
    if [[ "$remote" != "$(git hash-object "$file")" ]]; then
        body="$(mktemp)"
        python3 -I -c 'import base64, json, sys
who = {"name": sys.argv[5], "email": sys.argv[6]}
d = {"message": sys.argv[2], "content": base64.b64encode(open(sys.argv[1], "rb").read()).decode(),
     "author": who, "committer": who}
if sys.argv[3]: d["sha"] = sys.argv[3]
json.dump(d, open(sys.argv[4], "w"))' "$file" "$message" "$remote" "$body" "$NAME" "$NOREPLY"
        gh api -X PUT "repos/$REPO/contents/$path" --input "$body" >/dev/null
        rm -f "$body"
        echo "updated $path" >&2
    fi
    gh api "repos/$REPO/commits?path=$path&per_page=1" -q '.[0].sha'
}

SHOT_COMMIT="$(put_file screenshot.png "$SHOT" "Screenshot of $PRODUCT $VERSION")"
put_file README.md "$ROOT/docs/releases/README.md" "README" >/dev/null
put_file LICENSE "$ROOT/../LICENSE" "Licence" >/dev/null

BODY="![$PRODUCT $VERSION](https://raw.githubusercontent.com/$REPO/$SHOT_COMMIT/screenshot.png)

$NOTES"
REL="v$VERSION"
if [[ -n "$DRY" ]]; then
    printf '%s\n' "$BODY" > "$DRY_DIR/release-notes.md"
    echo "dry run: would publish $REL with ${MAC_PKG##*/}${WIN_ZIP:+ and ${WIN_ZIP##*/}}"; exit 0
fi
if gh release view "$REL" -R "$REPO" >/dev/null 2>&1; then
    gh release upload "$REL" "$MAC_PKG" ${WIN_ZIP:+"$WIN_ZIP"} -R "$REPO" --clobber >/dev/null
    gh release edit "$REL" -R "$REPO" --title "$PRODUCT $VERSION" --notes "$BODY" --latest >/dev/null
    echo "updated $REL"
else
    gh release create "$REL" "$MAC_PKG" ${WIN_ZIP:+"$WIN_ZIP"} -R "$REPO" --title "$PRODUCT $VERSION" --notes "$BODY" --latest >/dev/null
    echo "created $REL"
fi
echo "https://github.com/$REPO/releases/tag/$REL"
