#!/bin/bash
# Publishes a Wuvi release on https://github.com/nyfiction/wuvi-releases from the GitHub build (.github/workflows/wuvi.yml),
# as Wuv's. macOS only for now (the owner, 2026-12-13).
#
#   Wuvi/Tools/ci_publish.sh <artifacts-folder>
#
# Needs: TAG = "wuvi-v<version>" (the pushed tag; it must match Wuvi/CMakeLists.txt), GH_TOKEN = a token that may write
# to nyfiction/wuvi-releases. WUVI_PUBLISH_DRY_RUN=1 writes nothing to GitHub: README and notes go to ./publish-dry-run.
#
# What it does:
#   - creates (or updates) release v<version> on wuvi-releases with the installer zip found in the artifacts
#     (Wuvi-<version>-macOS-AppleSilicon.zip), as Latest;
#   - the notes: the screenshot, Wuvi/docs/release-notes/<version>.md and the requirements;
#   - commits screenshot.png and README.md to wuvi-releases (only when they changed), as the account's no-reply address.
set -euo pipefail

ART="${1:?usage: ci_publish.sh <artifacts-folder>}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
REPO="nyfiction/wuvi-releases"
SOURCE_REPO="nyfiction/NY"
PRODUCT="Wuvi"
DRY="${WUVI_PUBLISH_DRY_RUN:-}"
DRY_DIR="$PWD/publish-dry-run"
[[ -z "$DRY" ]] || mkdir -p "$DRY_DIR"
say() { echo "$*"; }

VERSION="$(sed -n 's/^project(Wuvi VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[[ -n "$VERSION" ]] || { say "error: no version in Wuvi/CMakeLists.txt" >&2; exit 1; }
[[ "${TAG:-}" == "wuvi-v$VERSION" ]] || { say "error: tag '${TAG:-}' doesn't match Wuvi/CMakeLists.txt ($VERSION): tag wuvi-v$VERSION" >&2; exit 1; }
[[ -n "$DRY" || -n "${GH_TOKEN:-}" ]] || { say "error: no WUVI_RELEASES_TOKEN secret (see .github/workflows/wuvi.yml)" >&2; exit 1; }

MAC_ZIP="$(find "$ART" -name "$PRODUCT-$VERSION-macOS-AppleSilicon.zip" | head -1)"
WIN_ZIP="$(find "$ART" -name "$PRODUCT-$VERSION-Windows.zip" | head -1)"
SHOT="$(find "$ART" -name screenshot.png | head -1)"
[[ -n "$MAC_ZIP" || -n "$WIN_ZIP" ]] || { say "error: no installer zip for $VERSION in $ART" >&2; exit 1; }
[[ -n "$SHOT" ]] || { say "error: no screenshot in $ART" >&2; exit 1; }

# Release notes, for users. Refuse anything that looks like a path, an address or a recording.
NOTES_FILE="$ROOT/docs/release-notes/$VERSION.md"
[[ -f "$NOTES_FILE" ]] || { say "error: no release notes: Wuvi/docs/release-notes/$VERSION.md" >&2; exit 1; }
NOTES="$(cat "$NOTES_FILE")"
if [[ -n "$MAC_ZIP" ]]; then
    NOTES+=$'\n\n'"**macOS:** requires macOS 13 or later on a Mac with Apple Silicon. Download the macOS zip below, open it and"
    NOTES+=" double-click the installer; the first time, approve it in System Settings > Privacy & Security > Open Anyway"
    NOTES+=" (the zip's READ ME FIRST explains each step)."
fi
if [[ -n "$WIN_ZIP" ]]; then
    NOTES+=$'\n\n'"**Windows:** requires Windows 10 or 11 (64-bit, Intel / AMD or Arm). Download the Windows zip below, open it"
    NOTES+=" and run the installer; if Windows SmartScreen stops it, click More info > Run anyway."
fi
NOTES+=$'\n\n'"Source code: https://github.com/$SOURCE_REPO (MIT licence)."
if grep -Eqi '(/Users/|~/|My Drive|[A-Za-z]:\\|[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[a-z]{2,}|\.(wav|aif|aiff|flac|mp3|m4a|mid)\b)' <<<"$NOTES"; then
    say "error: the release notes contain a path, an address or a file name; fix $NOTES_FILE" >&2
    exit 1
fi

# Commits are made in the name of the account's GitHub no-reply address, never a real e-mail.
NAME="nyfiction"
NOREPLY="365631886+nyfiction@users.noreply.github.com"

# Puts a local file into wuvi-releases (one commit) unless it is already identical; prints the commit that last
# changed that file. GitHub's contents API: no clone needed.
put_file()   # repo path, local file, commit message
{
    local path="$1" file="$2" message="$3" remote body
    remote="$(gh api "repos/$REPO/contents/$path" -q .sha 2>/dev/null || true)"
    if [[ -n "$DRY" ]]; then
        cp "$file" "$DRY_DIR/$path"
        [[ "$remote" == "$(git hash-object "$file")" ]] && say "dry run: $path unchanged" >&2 || say "dry run: would update $path" >&2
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
        say "updated $path" >&2
    fi
    gh api "repos/$REPO/commits?path=$path&per_page=1" -q '.[0].sha'
}

SHOT_COMMIT="$(put_file screenshot.png "$SHOT" "Screenshot: $PRODUCT $VERSION")"

README_FILE="$(mktemp)"
cat > "$README_FILE" <<EOF
# $PRODUCT

![The $PRODUCT window](screenshot.png)

$PRODUCT records video and sound in **shots**. A shot is one picture with its own size (landscape, vertical or any
other): your screen, one app or one window, your cameras and titles on it, and the sounds that go with it
(microphones and audio interfaces, the Mac's sound, one app's sound). Every active shot records its own file at the
same time, with one Record button: a landscape and a vertical version of the same take, say. Auto Arrange lays the
pictures out; each sound can be its own track in the file; the audio inputs are lined up with each other; a Look
fixes and matches the cameras' colour.

**[Download the latest version](https://github.com/$REPO/releases/latest)** and pick the zip under "Assets". It holds
the installer, a READ ME FIRST and an illustrated Getting Started guide (PDF).

$PRODUCT is open source (MIT licence): its code is in https://github.com/$SOURCE_REPO, with the libraries it shares
with the other NY apps.

## macOS

**Requirements**: macOS 13 or later, on a Mac with Apple Silicon (M1 or later). Download
\`$PRODUCT-<version>-macOS-AppleSilicon.zip\`.

**Installing the first time ("Open Anyway")**: the installer isn't signed with a paid Apple developer certificate,
so macOS stops it the first time:

1. Double-click the installer (.pkg). macOS says it "can't be opened" or that Apple "could not verify" it.
   Click **Done** (not "Move to Trash").
2. Open **System Settings > Privacy & Security** and scroll down to the **Security** section. Next to a
   note about the installer, click **Open Anyway**.
3. Confirm with your password or Touch ID, then click **Open Anyway** again.
4. Follow the installer. It asks for your Mac's password because it installs into the Applications folder.

$PRODUCT is then in your Applications folder. The first time it records, macOS asks whether it may record the screen
and the Mac's sound, use the camera and use the microphone: allow them (System Settings > Privacy & Security changes
them later; after turning on Screen & System Audio Recording, quit and reopen $PRODUCT).

## Licence and trademarks

Wuvi is free and open source, under the MIT licence: see [LICENSE](LICENSE). The libraries inside keep their own
licences: see [THIRD-PARTY-LICENCES.txt](THIRD-PARTY-LICENCES.txt).

All product and company names (macOS, Windows, Logic Pro, VST and others) are trademarks of their owners. They are named
only to say what the software works with; NY isn't affiliated with those companies or endorsed by them.
EOF
put_file README.md "$README_FILE" "README: $PRODUCT $VERSION" >/dev/null
put_file LICENSE "$ROOT/../LICENSE" "Licence" >/dev/null
put_file THIRD-PARTY-LICENCES.txt "$ROOT/Resources/Licences.txt" "The libraries' licences" >/dev/null
rm -f "$README_FILE"

BODY="![The $PRODUCT $VERSION window](https://raw.githubusercontent.com/$REPO/$SHOT_COMMIT/screenshot.png)

$NOTES"
REL="v$VERSION"
ZIPS=()
[[ -z "$MAC_ZIP" ]] || ZIPS+=("$MAC_ZIP")
[[ -z "$WIN_ZIP" ]] || ZIPS+=("$WIN_ZIP")
if [[ -n "$DRY" ]]; then
    printf '%s\n' "$BODY" > "$DRY_DIR/release-notes.md"
    say "dry run: would publish $REL with ${ZIPS[*]##*/}"; exit 0
fi
if gh release view "$REL" -R "$REPO" >/dev/null 2>&1; then
    gh release upload "$REL" "${ZIPS[@]}" -R "$REPO" --clobber >/dev/null
    gh release edit "$REL" -R "$REPO" --notes "$BODY" --latest >/dev/null
    say "updated $REL"
else
    gh release create "$REL" "${ZIPS[@]}" -R "$REPO" --title "$PRODUCT $VERSION" --notes "$BODY" --latest >/dev/null
    say "created $REL"
fi
say "https://github.com/$REPO/releases/tag/$REL"
