#!/bin/bash
# Publishes a Mug Synth release on https://github.com/nyfiction/mugsynth-releases from the GitHub build
# (.github/workflows/mug.yml, on a tag "mug-v<version>"). Does what Tools/publish_release.sh does on a Mac, with the
# installer, screenshot and notes the GitHub build made and tested.
#
#   "Mug Synth/Tools/ci_publish.sh" <artifacts-folder>
#
# Needs: TAG = "mug-v<version>" (the pushed tag; it must match CMakeLists.txt), GH_TOKEN = a token that may write to
# nyfiction/mugsynth-releases. MUG_PUBLISH_DRY_RUN=1 writes nothing to GitHub: README and notes go to ./publish-dry-run.
#
# What it does:
#   - creates (or updates) release v<version> on mugsynth-releases with MugSynth-<version>-macOS-AppleSilicon.zip, as
#     Latest (an existing release gets its zip and notes replaced, never a duplicate; older releases are never deleted);
#   - the notes: the screenshot, docs/release-notes/<version>.md, the requirements, the credits and the source link;
#     refused if they contain a path, an e-mail address or a recording / project file name;
#   - commits screenshot.png and README.md to mugsynth-releases (only when they changed), as the account's no-reply
#     address. The screenshot is never attached to a release as a download.
set -euo pipefail

ART="${1:?usage: ci_publish.sh <artifacts-folder>}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
REPO="nyfiction/mugsynth-releases"
SOURCE_REPO="nyfiction/NY"
PRODUCT="Mug Synth"
DRY="${MUG_PUBLISH_DRY_RUN:-}"
DRY_DIR="$PWD/publish-dry-run"
[[ -z "$DRY" ]] || mkdir -p "$DRY_DIR"
say() { echo "$*"; }

VERSION="$(sed -n 's/^project(MugSynth VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[[ -n "$VERSION" ]] || { say "error: no version in Mug Synth/CMakeLists.txt" >&2; exit 1; }
[[ "${TAG:-}" == "mug-v$VERSION" ]] || { say "error: tag '${TAG:-}' doesn't match CMakeLists.txt ($VERSION): tag mug-v$VERSION" >&2; exit 1; }
[[ -n "$DRY" || -n "${GH_TOKEN:-}" ]] || { say "error: no MUG_RELEASES_TOKEN secret (see .github/workflows/mug.yml)" >&2; exit 1; }

ZIP="$(find "$ART" -name "MugSynth-$VERSION-macOS-AppleSilicon.zip" | head -1)"
SHOT="$(find "$ART" -name screenshot.png | head -1)"
[[ -n "$ZIP" ]] || { say "error: no installer zip for $VERSION in $ART" >&2; exit 1; }
[[ -n "$SHOT" ]] || { say "error: no screenshot in $ART" >&2; exit 1; }

# Release notes, for users. Refuse anything that looks like a path, an address or a recording.
NOTES_FILE="$ROOT/docs/release-notes/$VERSION.md"
[[ -f "$NOTES_FILE" ]] || { say "error: no release notes: Mug Synth/docs/release-notes/$VERSION.md" >&2; exit 1; }
NOTES="$(cat "$NOTES_FILE")"
NOTES+=$'\n\n'"Requires macOS 12 or later on a Mac with Apple Silicon. Download the zip below, open it and"
NOTES+=" double-click the installer; the first time, approve it in System Settings > Privacy & Security >"
NOTES+=" Open Anyway (the zip's READ ME FIRST explains each step)."
NOTES+=$'\n\n'"Mug Synth was created by Nir Yaniv. It is built with MakeASound, the audio plug-in library by Eyal Amir,"
NOTES+=" and his libraries eacp, Miro, EADataStructures, ESIMD and ResEmbed (MIT licence); Apple's AudioUnitSDK"
NOTES+=" (Apache License 2.0); and NY's own EffectsCore and PerKeyPressure. The zip's Licenses.txt holds their licences."
NOTES+=$'\n\n'"Source code: https://github.com/$SOURCE_REPO (MIT licence)."
if grep -Eqi '(/Users/|~/|My Drive|[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[a-z]{2,}|\.(wav|aif|aiff|mid|logicx)\b)' <<<"$NOTES"; then
    say "error: the release notes contain a path, an address or a file name; fix $NOTES_FILE" >&2
    exit 1
fi

# Commits are made in the name of the account's GitHub no-reply address, never a real e-mail.
NAME="nyfiction"
NOREPLY="365631886+nyfiction@users.noreply.github.com"

# Puts a local file into mugsynth-releases (one commit) unless it is already identical; prints the commit that last
# changed that file. GitHub's contents API: no clone needed.
put_file()   # repo path, local file, commit message
{
    local path="$1" file="$2" message="$3" remote body emails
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
        emails="$(gh api -X PUT "repos/$REPO/contents/$path" --input "$body" -q '.commit.author.email + " " + .commit.committer.email')"
        rm -f "$body"
        [[ "$emails" == "$NOREPLY $NOREPLY" ]] || { say "error: GitHub recorded another e-mail on the $path commit" >&2; exit 1; }
        say "updated $path" >&2
    fi
    gh api "repos/$REPO/commits?path=$path&per_page=1" -q '.[0].sha'
}

SHOT_COMMIT="$(put_file screenshot.png "$SHOT" "Screenshot: $PRODUCT $VERSION")"

README_FILE="$(mktemp)"
cat > "$README_FILE" <<EOF
# $PRODUCT

![The $PRODUCT window](screenshot.png)

$PRODUCT is a polyphonic, analog-style synthesizer: an Audio Unit plug-in for the Mac. Every note plays through two complete sound chains, one for the left side and one for the
right, so pads, brass and strings can breathe and drift across the stereo field while basses stay
solid in the centre. It has three stackable oscillators, a Moog-style ladder and a brighter CS-style
filter, a modulation matrix, expressive velocity, aftertouch (including MPE) and ribbon control,
a hall reverb, and dozens of ready-to-play presets.

## Requirements

- macOS 12 or later
- A Mac with Apple Silicon (M1 or later)
- A music app that loads Audio Unit instrument plug-ins

## Download

**[Download the latest version](https://github.com/$REPO/releases/latest)** and open the zip. It contains
the installer, a READ ME FIRST, a Getting Started guide and the licences of the libraries it uses.

## Installing the first time ("Open Anyway")

The installer isn't signed with a paid Apple developer certificate, so macOS stops it the first time:

1. Double-click the installer (.pkg). macOS says it "can't be opened" or that Apple "could not verify" it.
   Click **Done** (not "Move to Trash").
2. Open **System Settings > Privacy & Security** and scroll down to the **Security** section. Next to a
   note about the installer, click **Open Anyway**.
3. Confirm with your password or Touch ID, then click **Open Anyway** again.
4. Follow the installer. It asks for your Mac's password because it installs for all users.
5. If your music app was open, quit it completely (Cmd-Q) and open it again.

Then load **$PRODUCT** as an Audio Unit instrument; it is listed under **NY > $PRODUCT**.

## Source code

$PRODUCT is open source (MIT licence): its code is in https://github.com/$SOURCE_REPO, with the libraries it
shares with the other NY audio apps.

## Credits

$PRODUCT was created by **Nir Yaniv**. It is built with **MakeASound**, the audio plug-in library by
**Eyal Amir**, and his libraries eacp (the window and its graphics), Miro, EADataStructures, ESIMD and
ResEmbed (MIT licence); Apple's AudioUnitSDK (Apache License 2.0); and NY's own EffectsCore (filters and
stereo effects) and PerKeyPressure (per-key aftertouch) libraries. Their licence texts are in the zip's
Licenses.txt.
EOF
put_file README.md "$README_FILE" "README: $PRODUCT $VERSION" >/dev/null
rm -f "$README_FILE"

BODY="![The $PRODUCT $VERSION window](https://raw.githubusercontent.com/$REPO/$SHOT_COMMIT/screenshot.png)

$NOTES"
REL="v$VERSION"
if [[ -n "$DRY" ]]; then
    printf '%s\n' "$BODY" > "$DRY_DIR/release-notes.md"
    say "dry run: would publish $REL with ${ZIP##*/}"; exit 0
fi
if gh release view "$REL" -R "$REPO" >/dev/null 2>&1; then
    gh release upload "$REL" "$ZIP" -R "$REPO" --clobber >/dev/null
    gh release edit "$REL" -R "$REPO" --notes "$BODY" --latest >/dev/null
    say "updated $REL"
else
    gh release create "$REL" "$ZIP" -R "$REPO" --title "$PRODUCT $VERSION" --notes "$BODY" --latest >/dev/null
    say "created $REL"
fi
say "https://github.com/$REPO/releases/tag/$REL"
