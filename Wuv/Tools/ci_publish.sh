#!/bin/bash
# Publishes a Wuv release on https://github.com/nyfiction/wuv-releases from the GitHub build (.github/workflows/wuv.yml).
# Replaces Tools/publish_release.sh: the installers are now built by GitHub, not on a Mac here.
#
#   Wuv/Tools/ci_publish.sh <artifacts-folder>
#
# Needs: TAG = "wuv-v<version>" (the pushed tag; it must match Wuv/CMakeLists.txt), GH_TOKEN = a token that may write
# to nyfiction/wuv-releases. WUV_PUBLISH_DRY_RUN=1 writes nothing to GitHub: README and notes go to ./publish-dry-run.
#
# What it does:
#   - creates (or updates) release v<version> on wuv-releases with every installer zip found in the artifacts
#     (Wuv-<version>-macOS-AppleSilicon.zip, Wuv-<version>-Windows.zip), as Latest;
#   - the notes: the screenshot, Wuv/docs/release-notes/<version>.md and a line per platform;
#   - commits screenshot.png and README.md to wuv-releases (only when they changed), as the account's no-reply address.
set -euo pipefail

ART="${1:?usage: ci_publish.sh <artifacts-folder>}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
REPO="nyfiction/wuv-releases"
SOURCE_REPO="nyfiction/NY"
PRODUCT="Wuv"
DRY="${WUV_PUBLISH_DRY_RUN:-}"
DRY_DIR="$PWD/publish-dry-run"
[[ -z "$DRY" ]] || mkdir -p "$DRY_DIR"
say() { echo "$*"; }

VERSION="$(sed -n 's/^project(Wuv VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[[ -n "$VERSION" ]] || { say "error: no version in Wuv/CMakeLists.txt" >&2; exit 1; }
[[ "${TAG:-}" == "wuv-v$VERSION" ]] || { say "error: tag '${TAG:-}' doesn't match Wuv/CMakeLists.txt ($VERSION): tag wuv-v$VERSION" >&2; exit 1; }
[[ -n "$DRY" || -n "${GH_TOKEN:-}" ]] || { say "error: no WUV_RELEASES_TOKEN secret (see .github/workflows/wuv.yml)" >&2; exit 1; }

MAC_ZIP="$(find "$ART" -name "$PRODUCT-$VERSION-macOS-AppleSilicon.zip" | head -1)"
WIN_ZIP="$(find "$ART" -name "$PRODUCT-$VERSION-Windows.zip" | head -1)"
SHOT="$(find "$ART" -name screenshot.png | head -1)"
[[ -n "$MAC_ZIP" || -n "$WIN_ZIP" ]] || { say "error: no installer zip for $VERSION in $ART" >&2; exit 1; }
[[ -n "$SHOT" ]] || { say "error: no screenshot in $ART" >&2; exit 1; }

# Release notes, for users. Refuse anything that looks like a path, an address or a recording.
NOTES_FILE="$ROOT/docs/release-notes/$VERSION.md"
[[ -f "$NOTES_FILE" ]] || { say "error: no release notes: Wuv/docs/release-notes/$VERSION.md" >&2; exit 1; }
NOTES="$(cat "$NOTES_FILE")"
if [[ -n "$MAC_ZIP" ]]; then
    NOTES+=$'\n\n'"**macOS:** requires macOS 12 or later on a Mac with Apple Silicon. Download the macOS zip below, open it and"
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

# Puts a local file into wuv-releases (one commit) unless it is already identical; prints the commit that last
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

$PRODUCT is an audio file editor. Open WAV, AIFF, FLAC, MP3 and AAC files, each in its own tab; select, cut, copy,
paste, fade and normalize; clean up recordings (noise reduction, click and mouth-click removal, breath reduction,
de-essing), apply effects with a live preview, chain them, and save as WAV, AIFF, FLAC, MP3 or AAC. It records too.
It is made for voice (podcasts, audiobooks, voice-over) and for mastering songs and vocals: ready-made chains bring a
recording to the loudness and peak levels distributors ask for.

**[Download the latest version](https://github.com/$REPO/releases/latest)** and pick the zip for your system under
"Assets". Each zip holds the installer, a READ ME FIRST and an illustrated Getting Started guide (PDF).
There is also a browser version: https://nyfiction.com/wuv/

$PRODUCT is open source (MIT licence): its code is in https://github.com/$SOURCE_REPO, with the libraries it shares
with the other NY audio apps.

## macOS

**Requirements**: macOS 12 or later, on a Mac with Apple Silicon (M1 or later). Download
\`$PRODUCT-<version>-macOS-AppleSilicon.zip\`.

**Installing the first time ("Open Anyway")**: the installer isn't signed with a paid Apple developer certificate,
so macOS stops it the first time:

1. Double-click the installer (.pkg). macOS says it "can't be opened" or that Apple "could not verify" it.
   Click **Done** (not "Move to Trash").
2. Open **System Settings > Privacy & Security** and scroll down to the **Security** section. Next to a
   note about the installer, click **Open Anyway**.
3. Confirm with your password or Touch ID, then click **Open Anyway** again.
4. Follow the installer. It asks for your Mac's password because it installs into the Applications folder.

$PRODUCT is then in your Applications folder. The first time you record, macOS asks whether $PRODUCT may use the
microphone: allow it (System Settings > Privacy & Security > Microphone changes it later). Audio Units are macOS only.

## Windows

**Requirements**: Windows 10 or 11, 64-bit (Intel / AMD, or Arm). Download \`$PRODUCT-<version>-Windows.zip\`; one
installer covers both kinds of PC.

The installer isn't signed with a paid certificate, so Windows SmartScreen may stop it the first time: click
**More info**, then **Run anyway**. The first time you record, allow microphone access if Windows asks
(Settings > Privacy & security > Microphone changes it later).

## Licence and trademarks

Wuv is free and open source, under the MIT licence: see [LICENSE](LICENSE). The libraries inside keep their own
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
