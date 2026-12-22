#!/bin/bash
# Publishes this version's installer zip to GitHub Releases (the owner's rule, 2026-12-06): the public repository
# nyfiction/jung-releases holds only a README and the releases - never source code or anything else.
#
#   Tools/publish_release.sh        (run by hand, only when the owner chooses "Publish" after a passing build and
#                                    installer; nothing runs it automatically.)
#   On GitHub (.github/workflows/jung.yml, a pushed tag jung-v<version>): the same script in the pipeline's release job,
#   with gh on PATH, GH_TOKEN = the JUNG_RELEASES_TOKEN secret, JUNG_PUBLISH_DIST = the folder holding both zips,
#   JUNG_TAG = the tag, JUNG_VERSION = the version in CMakeLists.txt, JUNG_SCREENSHOT = the macOS job's screenshot,
#   JUNG_REQUIRE_WINDOWS=1 (the Windows zip must be there).
#
# - The version: from the built plug-in's Info.plist, as make_installer.sh reads it (or $JUNG_VERSION). The zips:
#   DEV/INSTALLERS/Jung-<version>-macOS-AppleSilicon.zip and, when it is there (1.3.0: downloaded from the pipeline into
#   DEV/INSTALLERS/Windows, or in the pipeline itself), Jung-<version>-Windows.zip: both go into the same release.
# - A release tagged v<version>, titled "Jung <version>", notes from docs/releases/<version>.md (written for users;
#   without one, a short generic note). An existing tag: its zip is replaced (--clobber) and its notes updated, never a
#   duplicate release. Older releases are never deleted.
# - Other zips (content packs): list them in PACKS below ("<pack-name>|<its version>|<zip file name>"): each gets its own
#   release tagged <pack-name>-v<its version>, never marked Latest, so Jung stays "Latest".
#   **The Jungle OG pack is NEVER published** (a private pack): it is not in PACKS,
#   and any zip with "Jungle-OG" in its name is refused even if someone adds it.
# - The notes are checked before publishing: no file paths, e-mail addresses, private recording names or internal tools
#   or tests; if they hold any, the generic note is used instead (and a warning printed).
# - The README (docs/releases/README.md) is put in the repository once, when it is created, under the account's
#   GitHub no-reply address (not the owner's e-mail).
# - The screenshot (the owner's rule, 2026-12-06): this build's test-output/release/screenshot.png (made by the "Docs"
#   tests: the main window at its normal size, 1120 x 637 points at 2x, a factory preset of Jung's own generated drums
#   and a synth bass, the installed library path in the footer: demo content only, checked by that test) is committed
#   to the repository as screenshot.png (replacing the old one), shown near the top of the README and in the release's
#   notes (by the commit that holds it, so every release keeps its own picture). Never attached as a download. It must
#   be 2240 x 1274 and made after this build's plug-in, else the release goes out without it (a warning).
# - README.md and screenshot.png are written through the contents API only when they changed. Every commit sets author
#   AND committer to the owner's no-reply address (365631886+nyfiction@users.noreply.github.com), is read back, and the
#   script stops with an error if either recorded address is anything else (the owner's rule, 2026-12-06).
# - GitHub: the gh CLI at /opt/homebrew/bin/gh, signed in to nyfiction. This script never handles tokens.
set -euo pipefail

source "$(dirname "$0")/paths.sh"   # JUNG_ROOT, JUNG_BUILD (~/Library/Caches/NY Builds/Jung, never in Drive), jung_guard_temp
ROOT="$JUNG_ROOT"
BUILD="$JUNG_BUILD"
COMPONENT="$BUILD/AU/Jung.component"
GH=/opt/homebrew/bin/gh
[[ -x "$GH" ]] || GH="$(command -v gh || true)"   # (the GitHub build machine: gh on PATH, GH_TOKEN set)
OWNER=nyfiction
REPO="$OWNER/jung-releases"
PRODUCT=Jung
DIST="${JUNG_PUBLISH_DIST:-$ROOT/../INSTALLERS/GitHub Installers}"   # the pipeline passes its own output folder (1.7.1: the downloads' zip's own folder on this Mac)
PACKS=()   # e.g. ("jung-presets|1.0|Jung-Presets-Pack-1.0-macOS.zip"). Never the Jungle OG pack.

[[ -n "$GH" && -x "$GH" ]] || { echo "publish: gh not found" >&2; exit 1; }
"$GH" auth status >/dev/null 2>&1 || { echo "publish: gh is not signed in (gh auth status failed): nothing published" >&2; exit 1; }
if [[ -n "${JUNG_VERSION:-}" ]]; then
    VERSION="$JUNG_VERSION"
else
    [[ -d "$COMPONENT" ]] || { echo "publish: the built plug-in was not found: run Tools/build.sh" >&2; exit 1; }
    VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"
fi
[[ -n "$VERSION" ]] || { echo "publish: no version in the plug-in" >&2; exit 1; }
ZIP="$DIST/Jung-$VERSION-macOS-AppleSilicon.pkg"   # 1.7.1: the Mac download is the signed installer itself
# from the pipeline (.github/workflows/jung.yml): the pushed tag must be jung-v<this version>
if [[ -n "${JUNG_TAG:-}" && "$JUNG_TAG" != "jung-v$VERSION" ]]; then
    echo "publish: the tag '$JUNG_TAG' doesn't match the built version ($VERSION): tag jung-v$VERSION" >&2; exit 1
fi
[[ -f "$ZIP" ]] || { echo "publish: $(basename "$ZIP") not found in $DIST: run Tools/make_installer.sh with JUNG_PUBLIC=1" >&2; exit 1; }
# (1.7.1) only an installer Apple approved goes out: signed, notarized, its ticket stapled
spctl --assess --type install "$ZIP" 2>/dev/null || [[ -n "${JUNG_PUBLISH_DIST:-}" ]] \
    || { echo "publish: $(basename "$ZIP") is not signed and approved by Apple: nothing published" >&2; exit 1; }
ZIPS=("$ZIP")
# (1.3.0) the Windows VST3, made by the pipeline: in DEV/INSTALLERS/Windows on this Mac (the owner's rule, 2026-12-13:
# every non-macOS installer in INSTALLERS/<OS name>), beside the macOS zip in the pipeline's own folder
WINZIP="$ROOT/../INSTALLERS/Windows/Jung-$VERSION-Windows.zip"   # (1.7.1: DIST is INSTALLERS/GitHub Installers here)
[[ -f "$WINZIP" ]] || WINZIP="$DIST/Windows/Jung-$VERSION-Windows.zip"
[[ -f "$WINZIP" ]] || WINZIP="$DIST/Jung-$VERSION-Windows.zip"
if [[ -f "$WINZIP" ]]; then
    ZIPS+=("$WINZIP")
elif [[ "${JUNG_REQUIRE_WINDOWS:-0}" == 1 ]]; then
    echo "publish: $(basename "$WINZIP") not found: nothing published" >&2; exit 1
else
    echo "publish: note: no $(basename "$WINZIP") here: the release gets the macOS zip only" >&2
fi

TMP="$(mktemp -d "${TMPDIR:-/tmp}/jung-publish.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
NOTES="$TMP/notes.md"

# the repository: created once, public, holding only the README and the screenshot
if ! "$GH" repo view "$REPO" >/dev/null 2>&1; then
    "$GH" repo create "$REPO" --public --description "$PRODUCT (by NY): installers for macOS (Apple Silicon)" >/dev/null
    echo "publish: created https://github.com/$REPO"
fi
# Every commit this script makes (the contents API) carries the owner's GitHub no-reply address as author AND committer,
# never the account's real e-mail; each commit is read back and the script stops if either address is anything else.
NOREPLY="365631886+nyfiction@users.noreply.github.com"

put_file () {   # $1 path in the repository, $2 local file, $3 commit message: only when the content changed
    local remote local_sha
    remote="$("$GH" api "repos/$REPO/contents/$1" --jq .sha 2>/dev/null || true)"
    local_sha="$(/usr/bin/git hash-object "$2")"
    [[ "$remote" == "$local_sha" ]] && return 0
    /usr/bin/python3 - "$2" "$3" "$OWNER" "$NOREPLY" "$remote" > "$TMP/put.json" <<'PY'
import base64, json, sys
path, message, name, email, sha = sys.argv[1:6]
body = {"message": message, "content": base64.b64encode(open(path, "rb").read()).decode(),
        "author": {"name": name, "email": email}, "committer": {"name": name, "email": email}}
if sha:
    body["sha"] = sha
print(json.dumps(body))
PY
    local commit recorded
    commit="$("$GH" api -X PUT "repos/$REPO/contents/$1" --input "$TMP/put.json" --jq .commit.sha)"
    recorded="$("$GH" api "repos/$REPO/commits/$commit" --jq '.commit.author.email + " " + .commit.committer.email')"
    if [[ "$recorded" != "$NOREPLY $NOREPLY" ]]; then
        echo "publish: ERROR: commit ${commit:0:7} ($1) was recorded with author / committer '$recorded', not the no-reply address. Stopping: nothing more is published. Tell the owner." >&2
        exit 2
    fi
    echo "publish: $1 updated in the repository (commit ${commit:0:7}, no-reply address checked)"
}

# the screenshot: this build's, checked (size, made after this build's plug-in)
SHOT="${JUNG_SCREENSHOT:-$BUILD/test-output/release/screenshot.png}"
SHOT_URL=""
png_size () { /usr/bin/python3 -c 'import struct,sys; d=open(sys.argv[1],"rb").read(24); print("%dx%d" % struct.unpack(">II", d[16:24]) if d[:8]==b"\x89PNG\r\n\x1a\n" else "")' "$1" 2>/dev/null; }
if [[ -f "$SHOT" && ( -n "${JUNG_SCREENSHOT:-}" || "$SHOT" -nt "$COMPONENT/Contents/Info.plist" ) ]] \
   && [[ "$(png_size "$SHOT")" == "2240x1274" ]]; then
    put_file screenshot.png "$SHOT" "Screenshot of $PRODUCT $VERSION"
    SHOT_COMMIT="$("$GH" api "repos/$REPO/commits?path=screenshot.png&per_page=1" --jq '.[0].sha')"
    SHOT_URL="https://raw.githubusercontent.com/$REPO/$SHOT_COMMIT/screenshot.png"
else
    echo "publish: warning: no screenshot from this build (run Tools/build.sh): the release goes out without one" >&2
fi
put_file README.md "$ROOT/docs/releases/README.md" "README"
# 1.7.0: the licences beside the README (the repository's MIT licence; the libraries' notices, also in every installer)
put_file LICENSE "$ROOT/../LICENSE" "Licence"
put_file THIRD-PARTY-LICENCES.txt "$ROOT/docs/licenses.txt" "The libraries' licences"

generic () {
    if [[ -f "$WINZIP" ]]; then
        printf '%s %s for macOS (Apple Silicon, macOS 12 or later: the Audio Unit) and Windows 10 / 11 (64-bit, Intel / AMD or Arm: the VST3).\n\nOn the Mac, double-click the installer. On Windows, see the README for SmartScreen ("More info", then "Run anyway").\n' "$PRODUCT" "$1" > "$NOTES"
    else
        printf '%s %s for macOS (Apple Silicon, macOS 12 or later).\n\nDouble-click the installer.\n' "$PRODUCT" "$1" > "$NOTES"
    fi
}
notes_for () {   # $1 version, $2 notes file (may be missing)
    if [[ -f "$2" ]]; then
        # never: paths, e-mail addresses, private recording / sample-source names, internal tools or tests
        # 1.7.0: names of sources are kept out of this public script: the owner's private list, when present, adds them
        local private="$ROOT/Content/Private/notes-blocklist.txt" extra=""
        [[ -f "$private" ]] && extra="|$(grep -v '^#' "$private" | grep -v '^$' | paste -sd '|' -)"
        if grep -Eiq "(/Users|~/|[A-Za-z]:\\\\|DEV/|Builds/|Downloads|Library/|Content/|Tools/|Source/|\\.wav|\\.json|\\.sh|@|JungTool|JungTests|auval|unit test|\\btests?\\b|SampleCore|SamplePlay|PerKeyPressure|Chop|Sample Cutter|SAMPLES ALL|Flats|Voice Samples|Recording 20|Jungle OG|Nir $extra)" "$2"; then
            echo "publish: warning: $(basename "$2") mentions something private or internal: using the generic note" >&2
            generic "$1"
        else
            cp "$2" "$NOTES"
        fi
    else
        generic "$1"
    fi
}

publish () {   # $1 tag, $2 title, $3 notes source, $4 latest (true / false), $5 screenshot URL (or ""), then the zip(s)
    local tag="$1" title="$2" notesSource="$3" latest="$4" shot="$5"
    shift 5
    local z
    for z in "$@"; do
        case "$(basename "$z")" in
            *LOCAL*) echo "publish: refused: $(basename "$z") (the owner's own build is never published)" >&2; return 1 ;;
            *Jungle-OG*|*jungle-og*) echo "publish: refused: $(basename "$z") (the Jungle OG pack is never published)" >&2; return 1 ;;
        esac
    done
    set -- "$tag" "$title" "$notesSource" "$latest" "$shot" "$@"
    notes_for "$(echo "$title" | awk '{print $NF}')" "$notesSource"
    printf '\nSource code: https://github.com/nyfiction/NY (MIT licence).\n' >> "$NOTES"
    [[ -z "$shot" ]] || printf '\n![%s](%s)\n' "$title" "$shot" >> "$NOTES"   # the screenshot, shown in the notes (not a download)
    shift 5
    if "$GH" release view "$tag" --repo "$REPO" >/dev/null 2>&1; then
        "$GH" release upload "$tag" "$@" --repo "$REPO" --clobber
        "$GH" release edit "$tag" --repo "$REPO" --title "$title" --notes-file "$NOTES" >/dev/null
        echo "publish: $tag updated (zips replaced)"
    else
        "$GH" release create "$tag" "$@" --repo "$REPO" --title "$title" --notes-file "$NOTES" --latest="$latest" >/dev/null
        echo "publish: $tag released"
    fi
    echo "publish: https://github.com/$REPO/releases/tag/$tag"
}

publish "v$VERSION" "$PRODUCT $VERSION" "$ROOT/docs/releases/$VERSION.md" true "$SHOT_URL" "${ZIPS[@]}"
for p in ${PACKS[@]+"${PACKS[@]}"}; do
    IFS='|' read -r name pv file <<< "$p"
    [[ -f "$DIST/$file" ]] || { echo "publish: $file not found: skipped" >&2; continue; }
    publish "$name-v$pv" "$PRODUCT $name $pv" "$ROOT/docs/releases/$name-$pv.md" false "" "$DIST/$file" || true
done
echo "publish: download link https://github.com/$REPO/releases/latest"
