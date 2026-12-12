#!/bin/bash
# Publishes this version's installer zip to GitHub Releases (the owner, 2026-12-06): the public repository
# nyfiction/chop-releases holds only a README and the releases - never source code or anything else.
#
#   Tools/publish_release.sh        (build.sh runs it after the installer; a failure here never fails the build)
#
# - The version: from CMakeLists.txt, as make_installer.sh reads it. The zip: DEV/INSTALLERS/Chop-<v>-macOS-AppleSilicon.zip.
# - A release tagged v<version>, titled "Chop <version>", notes from docs/releases/<version>.md (written for users;
#   without one, a short generic note). An existing tag: its zip is replaced (--clobber), never a duplicate release.
#   Older releases are never deleted here. (2026-12-10 the owner had the JUCE-era ones, v0.49.0-v1.0.1, removed by hand.)
# - Other zips (content packs): Chop's scripts make none today. If one is ever added, list it in PACKS below
#   ("<pack-name>|<its version>|<zip file name>"): it gets its own release tagged <pack-name>-v<its version>, never
#   marked Latest, so the app stays "Latest".
# - The notes are checked before publishing: no file paths, e-mail addresses, recording names or internal tools; if
#   they hold any, the generic note is used instead (and a warning printed).
# - The screenshot (the owner, 2026-12-06): every publish takes a fresh one of the main window at its normal size
#   (1280 x 800) with the app's own snapshot mode, on demo content only (the factory preset Specta, built into a
#   scratch data folder: none of the owner's files, presets or settings), with a key held and some effects on. Its
#   text is read back (macOS Vision, Tools/screenshot_text.swift) and the picture is refused if it shows a path, an
#   address, a recording or folder name, or the owner's name, or if the demo preset isn't there. A good one is
#   committed to the releases repo as screenshot.png (only when it changed), shown near the top of its README
#   (docs/releases/README.md, kept in sync on every publish) and at the top of the release notes - pinned to that
#   commit, so each release keeps its own picture. Never attached to a release as a download.
# - GitHub: the gh CLI at /opt/homebrew/bin/gh, signed in to nyfiction. This script never handles tokens.
set -euo pipefail

source "$(dirname "$0")/paths.sh"   # ROOT, BUILD (outside Google Drive), DIST, refuse_drive
GH=/opt/homebrew/bin/gh
OWNER=nyfiction
REPO="$OWNER/chop-releases"
PRODUCT=Chop
VERSION="$(sed -n 's/^project(Chop VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
ZIP="$DIST/Chop-$VERSION-macOS-AppleSilicon.zip"
PACKS=()   # e.g. ("chop-presets|1.0.0|Chop-Presets-1.0.0.zip")

[[ -x "$GH" ]] || { echo "publish: $GH not found" >&2; exit 1; }
"$GH" auth status >/dev/null 2>&1 || { echo "publish: gh is not signed in (gh auth status failed): nothing published" >&2; exit 1; }
[[ -n "$VERSION" ]] || { echo "publish: no version in CMakeLists.txt" >&2; exit 1; }
[[ -f "$ZIP" ]] || { echo "publish: $(basename "$ZIP") not found in INSTALLERS: run Tools/build.sh" >&2; exit 1; }

# the repository: created once, public, holding only the README (docs/releases/README.md)
if ! "$GH" repo view "$REPO" >/dev/null 2>&1; then
    "$GH" repo create "$REPO" --public --description "$PRODUCT (by NY): the sampler that makes its own samples, in minutes. Installers for macOS (Apple Silicon)" >/dev/null
    echo "publish: created https://github.com/$REPO (its README is added below)"
fi

SHOTDIR="$BUILD/release-shot"

# Commits made here are signed with GitHub's private "noreply" address for the account, never its real e-mail (by
# default GitHub would stamp the account's primary e-mail on API commits, visible to anyone in the commit's .patch).
GH_ID="$("$GH" api "users/$OWNER" --jq .id)"
NOREPLY="$GH_ID+$OWNER@users.noreply.github.com"
SIGN=(-f "author[name]=$OWNER" -f "author[email]=$NOREPLY" -f "committer[name]=$OWNER" -f "committer[email]=$NOREPLY")

# a file in the releases repo: its blob sha there ("" if missing), and a put that commits it only when it changed
remote_sha () { "$GH" api "repos/$REPO/contents/$1" --jq .sha 2>/dev/null || true; }
put_file () {   # $1 path in the repo, $2 local file, $3 message; prints the commit that holds this content
    local old new
    old="$(remote_sha "$1")"
    new="$(git hash-object "$2")"
    if [[ "$old" == "$new" ]]; then
        "$GH" api "repos/$REPO/commits?path=$1&per_page=1" --jq '.[0].sha'
        return
    fi
    if [[ -n "$old" ]]; then
        "$GH" api -X PUT "repos/$REPO/contents/$1" -f message="$3" -f sha="$old" -f content="$(base64 -i "$2")" "${SIGN[@]}" --jq .commit.sha
    else
        "$GH" api -X PUT "repos/$REPO/contents/$1" -f message="$3" -f content="$(base64 -i "$2")" "${SIGN[@]}" --jq .commit.sha
    fi
}

# the screenshot: demo content only, its text checked (Tools/make_screenshot.sh); fails = none usable (the old one stays)
make_screenshot () { "$ROOT/Tools/make_screenshot.sh" "$SHOTDIR/screenshot.png"; }

NOTES="$(mktemp -t chop-notes)"
trap 'rm -f "$NOTES"' EXIT
generic () { printf '%s %s for macOS (Apple Silicon, macOS 12 or later).\n\nSee the README for the first-launch "Open Anyway" steps.\n' "$PRODUCT" "$1" > "$NOTES"; }
notes_for () {   # $1 version, $2 notes file (may be missing)
    if [[ -f "$2" ]]; then
        # never: paths, e-mail addresses, private recording names, internal tools or tests
        if grep -Eiq '(/Users|~/|[A-Za-z]:\\|DEV/|Builds/|Downloads|Library/|@|ChopTool|ChopTests|au-check|auval|snapshot|unit test|Boutique|Specta|Nir Voice|Voice Samples|Recording 20)' "$2"; then
            echo "publish: warning: $(basename "$2") mentions something private or internal: using the generic note" >&2
            generic "$1"
        else
            cp "$2" "$NOTES"
        fi
    else
        generic "$1"
    fi
}

publish () {   # $1 tag, $2 title, $3 zip, $4 notes source, $5 latest (true / false)
    notes_for "$(echo "$2" | awk '{print $NF}')" "$4"
    if [[ -n "$IMAGE" ]]; then   # the screenshot at the top (a link to the repo's picture: never an attachment)
        { printf '![%s](%s)\n\n' "$2" "$IMAGE"; cat "$NOTES"; } > "$NOTES.img" && mv "$NOTES.img" "$NOTES"
    fi
    if "$GH" release view "$1" --repo "$REPO" >/dev/null 2>&1; then
        "$GH" release upload "$1" "$3" --repo "$REPO" --clobber
        "$GH" release edit "$1" --repo "$REPO" --title "$2" --notes-file "$NOTES" >/dev/null
        echo "publish: $1 updated (zip replaced)"
    else
        "$GH" release create "$1" "$3" --repo "$REPO" --title "$2" --notes-file "$NOTES" --latest="$5" >/dev/null
        echo "publish: $1 released"
    fi
    echo "publish: https://github.com/$REPO/releases/tag/$1"
}

# the screenshot and the README (with it near the top), then the releases
IMAGE=""
if SHOT="$(make_screenshot)"; then
    if COMMIT="$(put_file screenshot.png "$SHOT" "Screenshot of $PRODUCT $VERSION")" && [[ -n "$COMMIT" ]]; then
        IMAGE="https://raw.githubusercontent.com/$REPO/$COMMIT/screenshot.png"
        echo "publish: screenshot.png up to date"
    fi
fi
if [[ -z "$IMAGE" && -n "$(remote_sha screenshot.png)" ]]; then   # no new one: the last good one
    IMAGE="https://raw.githubusercontent.com/$REPO/$("$GH" api "repos/$REPO/commits?path=screenshot.png&per_page=1" --jq '.[0].sha')/screenshot.png"
fi
put_file README.md "$ROOT/docs/releases/README.md" "README" >/dev/null && echo "publish: README up to date"

publish "v$VERSION" "$PRODUCT $VERSION" "$ZIP" "$ROOT/docs/releases/$VERSION.md" true
for p in ${PACKS[@]+"${PACKS[@]}"}; do
    IFS='|' read -r name pv file <<< "$p"
    [[ -f "$DIST/$file" ]] || { echo "publish: $file not found: skipped" >&2; continue; }
    publish "$name-v$pv" "$PRODUCT $name $pv" "$DIST/$file" "$ROOT/docs/releases/$name-$pv.md" false
done
echo "publish: download link https://github.com/$REPO/releases/latest"
