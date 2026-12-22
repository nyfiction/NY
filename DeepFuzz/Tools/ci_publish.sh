#!/bin/bash
# Publishes an DeepFuzz release on https://github.com/nyfiction/deepfuzz-releases from the GitHub build (.github/workflows/deepfuzz.yml,
# on a tag "deepfuzz-v<version>"), with the installers, screenshot and notes that build made and tested. (Modelled on Ox's
# Tools/ci_publish.sh.)
#
#   DeepFuzz/Tools/ci_publish.sh <artifacts-folder>
#
# Needs: TAG = "deepfuzz-v<version>" (the pushed tag; it must match CMakeLists.txt), GH_TOKEN = a token that may write to
# nyfiction/deepfuzz-releases. DEEPFUZZ_PUBLISH_DRY_RUN=1 writes nothing to GitHub: README and notes go to ./publish-dry-run.
#
# What it does:
#   - creates (or updates) release v<version> on deepfuzz-releases with DeepFuzz-<version>-macOS-AppleSilicon.zip and
#     DeepFuzz-<version>-Windows.zip, as Latest (an existing release gets its zips and notes replaced, never a duplicate;
#     older releases are never deleted);
#   - the notes: the screenshot, docs/release-notes/<version>.md, the requirements, the credits and the source link;
#     refused if they contain a path, an e-mail address or a recording / project file name;
#   - commits screenshot.png, icon.png and README.md to deepfuzz-releases (only when they changed), as the account's
#     no-reply address. The pictures are never attached to a release as downloads.

set -euo pipefail

ART="${1:?usage: ci_publish.sh <artifacts-folder>}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
REPO="nyfiction/deepfuzz-releases"
SOURCE_REPO="nyfiction/NY"
PRODUCT="DeepFuzz"
DRY="${DEEPFUZZ_PUBLISH_DRY_RUN:-}"
DRY_DIR="$PWD/publish-dry-run"
[[ -z "$DRY" ]] || mkdir -p "$DRY_DIR"
say() { echo "$*"; }

VERSION="$(sed -n 's/^project(DeepFuzz VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[[ -n "$VERSION" ]] || { say "error: no version in DeepFuzz/CMakeLists.txt" >&2; exit 1; }
[[ "${TAG:-}" == "deepfuzz-v$VERSION" ]] || { say "error: tag '${TAG:-}' doesn't match CMakeLists.txt ($VERSION): tag deepfuzz-v$VERSION" >&2; exit 1; }
[[ -n "$DRY" || -n "${GH_TOKEN:-}" ]] || { say "error: no DEEPFUZZ_RELEASES_TOKEN secret (see .github/workflows/deepfuzz.yml)" >&2; exit 1; }

ZIP="$(find "$ART" -name "DeepFuzz-$VERSION-macOS-AppleSilicon.zip" | head -1)"
WIN_ZIP="$(find "$ART" -name "DeepFuzz-$VERSION-Windows.zip" | head -1)"
ICON="$ROOT/docs/icon/deepfuzz-icon-128.png"
SHOT="$(find "$ART" -name screenshot.png | head -1)"
[[ -n "$ZIP" ]] || { say "error: no macOS installer zip for $VERSION in $ART" >&2; exit 1; }
[[ -n "$WIN_ZIP" ]] || { say "error: no Windows installer zip for $VERSION in $ART" >&2; exit 1; }
[[ -n "$SHOT" ]] || { say "error: no screenshot.png in $ART" >&2; exit 1; }
[[ -f "$ICON" ]] || { say "error: no icon: DeepFuzz/docs/icon/deepfuzz-icon-128.png" >&2; exit 1; }

# Release notes, for users. Refuse anything that looks like a path, an address or a recording.
NOTES_FILE="$ROOT/docs/release-notes/$VERSION.md"
[[ -f "$NOTES_FILE" ]] || { say "error: no release notes: DeepFuzz/docs/release-notes/$VERSION.md" >&2; exit 1; }
NOTES="$(cat "$NOTES_FILE")"
NOTES+=$'\n\n'"**Mac (Audio Unit):** requires macOS 12 or later on a Mac with Apple Silicon. Download the macOS zip below, open it"
NOTES+=" and double-click the installer; the first time, approve it in System Settings > Privacy & Security > Open Anyway"
NOTES+=" (the zip's READ ME FIRST explains each step)."
NOTES+=$'\n\n'"**Windows (VST3):** requires Windows 10 or 11 (64-bit, Intel / AMD or Arm) and a music app that loads VST3"
NOTES+=" effects. Download the Windows zip below, open it and run the installer; if Windows SmartScreen stops it, click"
NOTES+=" More info > Run anyway."
NOTES+=$'\n\n'"DeepFuzz was created by Nir Yaniv. It is built with MakeASound, the audio plug-in library by Eyal Amir, and his"
NOTES+=" libraries eacp, Miro, EADataStructures, ESIMD and ResEmbed (MIT licence); Apple's AudioUnitSDK (Apache License"
NOTES+=" 2.0); Steinberg's VST 3 SDK (MIT licence); and NY's own EffectsCore, MeterViews and PresetViews."
NOTES+=" Each zip's Licenses.txt holds their licences. VST is a trademark of Steinberg Media Technologies GmbH."
NOTES+=$'\n\n'"Source code: https://github.com/$SOURCE_REPO (MIT licence)."
if grep -Eqi '(/Users/|~/|My Drive|[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[a-z]{2,}|\.(wav|aif|aiff|mid|logicx)\b)' <<<"$NOTES"; then
    say "error: the release notes contain a path, an address or a file name; fix $NOTES_FILE" >&2
    exit 1
fi

# Commits are made in the name of the account's GitHub no-reply address, never a real e-mail.
NAME="nyfiction"
NOREPLY="365631886+nyfiction@users.noreply.github.com"

# Puts a local file into deepfuzz-releases (one commit) unless it is already identical; prints the commit that last
# changed that file. GitHub's contents API: no clone needed.
put_file()   # repo path, local file, commit message
{
    local path="$1" file="$2" message="$3" remote body emails
    remote="$(gh api "repos/$REPO/contents/$path" -q .sha 2>/dev/null || true)"
    [[ "$remote" =~ ^[0-9a-f]{40}$ ]] || remote=""   # (a missing file answers with an error body, not a sha)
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

SHOT_COMMIT="$(put_file screenshot.png "$SHOT" "Screenshot: DeepFuzz $VERSION")"
put_file icon.png "$ICON" "Icon: DeepFuzz" >/dev/null

README_FILE="$(mktemp)"
cat > "$README_FILE" <<EOF
# <img src="icon.png" width="64" align="center" alt=""> DeepFuzz

![DeepFuzz](screenshot.png)

**DeepFuzz** is a live synth fuzz for bass guitar, for the Mac (Audio Unit) and Windows (VST3). It mixes three layers: your
**clean** bass, for weight; a **synth** that plays your notes along, in step with the string; and a **fuzz**, from gritty mids
to a thin fizz with one knob. A **leveler** makes soft notes take as well as hard ones, a gate keeps the silences silent, and the
notes you play scroll by, bends and two-note chords included. It adds no delay.

## Download

**[Download the latest version](https://github.com/$REPO/releases/latest)**: one zip for the Mac and one for Windows.
Each holds the installer, a READ ME FIRST, the Getting Started guide and the licences of the libraries DeepFuzz uses.

## Mac (Audio Unit)

**Requirements**: macOS 12 or later, a Mac with Apple Silicon (M1 or later), and a music app that loads Audio Unit
effect plug-ins. Download \`DeepFuzz-<version>-macOS-AppleSilicon.zip\`.

### Installing the first time ("Open Anyway")

The installer isn't signed with a paid Apple developer certificate, so macOS stops it the first time:

1. Double-click the installer (.pkg). macOS says it "can't be opened" or that Apple "could not verify" it.
   Click **Done** (not "Move to Trash").
2. Open **System Settings > Privacy & Security** and scroll down to the **Security** section. Next to a
   note about the installer, click **Open Anyway**.
3. Confirm with your password or Touch ID, then click **Open Anyway** again.
4. Follow the installer. It asks for your Mac's password because it installs for all users.
5. If your music app was open, quit it completely (Cmd-Q) and open it again.

Then load **DeepFuzz** as an Audio Unit effect; it is listed under **NY**.

## Windows (VST3)

**Requirements**: Windows 10 or 11, 64-bit (Intel / AMD, or Arm), and a music app that loads VST3 effect plug-ins.
Download \`DeepFuzz-<version>-Windows.zip\`; one installer covers both kinds of PC.

The installer isn't signed with a paid certificate, so Windows SmartScreen may stop it the first time: click
**More info**, then **Run anyway**. It installs DeepFuzz into C:\\Program Files\\Common Files\\VST3. If your music app was
open, close it and open it again, then insert **DeepFuzz** as an effect; it is listed under **NY**.

## Source code

DeepFuzz is open source (MIT licence): its code is in https://github.com/$SOURCE_REPO, with the libraries it shares with
the other NY audio apps.

## Credits

DeepFuzz was created by **Nir Yaniv**. It is built with **MakeASound**, the audio plug-in library by **Eyal Amir**, and
his libraries eacp (the window and its graphics), Miro, EADataStructures, ESIMD and ResEmbed (MIT licence); Apple's
AudioUnitSDK (Apache License 2.0); Steinberg's VST 3 SDK (MIT licence); and NY's own EffectsCore (its sound),
MeterViews (its meters) and PresetViews (its preset list) libraries. Their licence texts
are in each zip's Licenses.txt. VST is a trademark of Steinberg Media Technologies GmbH.

## Licence and trademarks

DeepFuzz is free and open source, under the MIT licence: see [LICENSE](LICENSE). The libraries inside keep their own
licences: see [THIRD-PARTY-LICENCES.txt](THIRD-PARTY-LICENCES.txt).

All product and company names (macOS, Windows, Logic Pro, VST and others) are trademarks of their owners. They are named
only to say what the software works with; NY isn't affiliated with those companies or endorsed by them.
EOF
put_file README.md "$README_FILE" "README: DeepFuzz $VERSION" >/dev/null
put_file LICENSE "$ROOT/../LICENSE" "Licence" >/dev/null
put_file THIRD-PARTY-LICENCES.txt "$ROOT/docs/licenses.txt" "The libraries' licences" >/dev/null
rm -f "$README_FILE"

BODY="![DeepFuzz $VERSION](https://raw.githubusercontent.com/$REPO/$SHOT_COMMIT/screenshot.png)

$NOTES"
REL="v$VERSION"
if [[ -n "$DRY" ]]; then
    printf '%s\n' "$BODY" > "$DRY_DIR/release-notes.md"
    say "dry run: would publish $REL with ${ZIP##*/} and ${WIN_ZIP##*/}"; exit 0
fi
if gh release view "$REL" -R "$REPO" >/dev/null 2>&1; then
    gh release upload "$REL" "$ZIP" "$WIN_ZIP" -R "$REPO" --clobber >/dev/null
    gh release edit "$REL" -R "$REPO" --notes "$BODY" --latest >/dev/null
    say "updated $REL"
else
    gh release create "$REL" "$ZIP" "$WIN_ZIP" -R "$REPO" --title "DeepFuzz $VERSION" --notes "$BODY" --latest >/dev/null
    say "created $REL"
fi
say "https://github.com/$REPO/releases/tag/$REL"
