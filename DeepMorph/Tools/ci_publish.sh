#!/bin/bash
# Publishes a DeepMorph release on https://github.com/nyfiction/deepmorph-releases from the GitHub build (.github/workflows/deepmorph.yml,
# on a tag "deepmorph-v<version>"), with the installers, screenshot and notes that build made and tested. (Modelled on Ox's
# Tools/ci_publish.sh.)
#
#   DeepMorph/Tools/ci_publish.sh <artifacts-folder>
#
# Needs: TAG = "deepmorph-v<version>" (the pushed tag; it must match CMakeLists.txt), GH_TOKEN = a token that may write to
# nyfiction/deepmorph-releases. DEEPMORPH_PUBLISH_DRY_RUN=1 writes nothing to GitHub: README and notes go to ./publish-dry-run.
#
# What it does:
#   - creates (or updates) release v<version> on deepmorph-releases with DeepMorph-<version>-macOS-AppleSilicon.pkg and
#     DeepMorph-<version>-Windows.zip, as Latest (an existing release gets its files and notes replaced, never a duplicate;
#     older releases are never deleted);
#   - the notes: the screenshot, docs/release-notes/<version>.md, the requirements, the credits and the source link;
#     refused if they contain a path, an e-mail address or a recording / project file name;
#   - commits screenshot.png, icon.png and README.md to deepmorph-releases (only when they changed), as the account's
#     no-reply address. The pictures are never attached to a release as downloads.

set -euo pipefail

ART="${1:?usage: ci_publish.sh <artifacts-folder>}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
REPO="nyfiction/deepmorph-releases"
SOURCE_REPO="nyfiction/NY"
PRODUCT="DeepMorph"
DRY="${DEEPMORPH_PUBLISH_DRY_RUN:-}"
DRY_DIR="$PWD/publish-dry-run"
[[ -z "$DRY" ]] || mkdir -p "$DRY_DIR"
say() { echo "$*"; }

VERSION="$(sed -n 's/^project(DeepMorph VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[[ -n "$VERSION" ]] || { say "error: no version in DeepMorph/CMakeLists.txt" >&2; exit 1; }
[[ "${TAG:-}" == "deepmorph-v$VERSION" ]] || { say "error: tag '${TAG:-}' doesn't match CMakeLists.txt ($VERSION): tag deepmorph-v$VERSION" >&2; exit 1; }
[[ -n "$DRY" || -n "${GH_TOKEN:-}" ]] || { say "error: no DEEPMORPH_RELEASES_TOKEN secret (see .github/workflows/deepmorph.yml)" >&2; exit 1; }

MAC_PKG="$(find "$ART" -name "DeepMorph-$VERSION-macOS-AppleSilicon.pkg" | head -1)"
WIN_ZIP="$(find "$ART" -name "DeepMorph-$VERSION-Windows.zip" | head -1)"
ICON="$ROOT/docs/icon/deepmorph-icon-128.png"
SHOT="$(find "$ART" -name screenshot.png | head -1)"
[[ -n "$MAC_PKG" ]] || { say "error: no macOS installer (.pkg) for $VERSION in $ART" >&2; exit 1; }
[[ -n "$WIN_ZIP" ]] || { say "error: no Windows installer zip for $VERSION in $ART" >&2; exit 1; }
[[ -n "$SHOT" ]] || { say "error: no screenshot.png in $ART" >&2; exit 1; }
[[ -f "$ICON" ]] || { say "error: no icon: DeepMorph/docs/icon/deepmorph-icon-128.png" >&2; exit 1; }

# Release notes, for users. Refuse anything that looks like a path, an address or a recording.
NOTES_FILE="$ROOT/docs/release-notes/$VERSION.md"
[[ -f "$NOTES_FILE" ]] || { say "error: no release notes: DeepMorph/docs/release-notes/$VERSION.md" >&2; exit 1; }
NOTES="$(cat "$NOTES_FILE")"
NOTES+=$'\n\n'"**Mac (Audio Unit):** requires macOS 12 or later on a Mac with Apple Silicon. Download the .pkg file"
NOTES+=" below and double-click it. It is signed with an Apple developer certificate and checked by Apple."
NOTES+=" It also installs the Getting Started guide: the ? in DeepMorph's window opens it."
NOTES+=$'\n\n'"**Windows (VST3):** requires Windows 10 or 11 (64-bit, Intel / AMD or Arm) and a music app that loads VST3"
NOTES+=" effects. Download the Windows zip below, open it and run the installer; if Windows SmartScreen stops it, click"
NOTES+=" More info > Run anyway."
NOTES+=$'\n\n'"DeepMorph was created by Nir Yaniv. It is built with MakeASound, the audio plug-in library by Eyal Amir, and his"
NOTES+=" libraries eacp, Miro, EADataStructures, ESIMD and ResEmbed (MIT licence); Apple's AudioUnitSDK (Apache License"
NOTES+=" 2.0); Steinberg's VST 3 SDK (MIT licence); and NY's own EffectsCore, MeterViews and PresetViews."
NOTES+=" Each download includes their licences. VST is a trademark of Steinberg Media Technologies GmbH."
NOTES+=$'\n\n'"Source code: https://github.com/$SOURCE_REPO (MIT licence)."
if grep -Eqi '(/Users/|~/|My Drive|[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[a-z]{2,}|\.(wav|aif|aiff|mid|logicx)\b)' <<<"$NOTES"; then
    say "error: the release notes contain a path, an address or a file name; fix $NOTES_FILE" >&2
    exit 1
fi

# Commits are made in the name of the account's GitHub no-reply address, never a real e-mail.
NAME="nyfiction"
NOREPLY="365631886+nyfiction@users.noreply.github.com"

# Puts a local file into deepmorph-releases (one commit) unless it is already identical; prints the commit that last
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

SHOT_COMMIT="$(put_file screenshot.png "$SHOT" "Screenshot: DeepMorph $VERSION")"
put_file icon.png "$ICON" "Icon: DeepMorph" >/dev/null

README_FILE="$(mktemp)"
cat > "$README_FILE" <<EOF
# <img src="icon.png" width="64" align="center" alt=""> DeepMorph

![DeepMorph](screenshot.png)

**DeepMorph** takes every cycle of a sound as it comes in and draws it again in another **shape**: a saw, a pulse, a triangle, a
sine. For the Mac (Audio Unit) and Windows (VST3). It has no oscillators of its own, so it follows every slide, bend and wobble of
the playing, live, and adds no delay. **OCTAVE DOWN** makes two cycles one: a bass guitar, a melody or a sung line becomes a
**bass synth**. Two voices, each with its own shape, can sound together, one an octave below the other. A filter with its own envelope, which can also follow
the note or the playing, an LFO for the shapes, and 43 presets, are inside.

It is for any instrument that plays one note at a time (bass, guitar lines, wind, strings, a synth) and for the voice. Chords and
full mixes have no single cycle to find.

## Download

**[Download the latest version](https://github.com/$REPO/releases/latest)**: one file for the Mac (.pkg) and one for Windows (.zip).
Each includes the Getting Started guide and the licences of the libraries DeepMorph uses.

## Mac (Audio Unit)

**Requirements**: macOS 12 or later, a Mac with Apple Silicon (M1 or later), and a music app that loads Audio Unit
effect plug-ins. Download \`DeepMorph-<version>-macOS-AppleSilicon.pkg\`.

### Installing

1. Double-click the downloaded file and follow the installer. It is signed with an Apple developer certificate and checked by Apple.
   It asks for your Mac's password because it installs for all users.
2. If your music app was open, quit it completely (Cmd-Q) and open it again.

The Getting Started guide is in **Applications > NY Plug-ins**; the small **?** in the plug-in's window opens it too.

Then load **DeepMorph** as an Audio Unit effect; it is listed under **NY**.

## Windows (VST3)

**Requirements**: Windows 10 or 11, 64-bit (Intel / AMD, or Arm), and a music app that loads VST3 effect plug-ins.
Download \`DeepMorph-<version>-Windows.zip\`; one installer covers both kinds of PC.

The installer isn't signed with a paid certificate, so Windows SmartScreen may stop it the first time: click
**More info**, then **Run anyway**. It installs DeepMorph into C:\\Program Files\\Common Files\\VST3. If your music app was
open, close it and open it again, then insert **DeepMorph** as an effect; it is listed under **NY**.

## Source code

DeepMorph is open source (MIT licence): its code is in https://github.com/$SOURCE_REPO, with the libraries it shares with
the other NY audio apps.

## Credits

DeepMorph was created by **Nir Yaniv**. It is built with **MakeASound**, the audio plug-in library by **Eyal Amir**, and
his libraries eacp (the window and its graphics), Miro, EADataStructures, ESIMD and ResEmbed (MIT licence); Apple's
AudioUnitSDK (Apache License 2.0); Steinberg's VST 3 SDK (MIT licence); and NY's own EffectsCore (its sound),
MeterViews (its meters) and PresetViews (its preset list) libraries. Their licence texts
come with each download. VST is a trademark of Steinberg Media Technologies GmbH.

## Licence and trademarks

DeepMorph is free and open source, under the MIT licence: see [LICENSE](LICENSE). The libraries inside keep their own
licences: see [THIRD-PARTY-LICENCES.txt](THIRD-PARTY-LICENCES.txt).

All product and company names (macOS, Windows, VST and others) are trademarks of their owners. They are named
only to say what the software works with; NY isn't affiliated with those companies or endorsed by them.
EOF
put_file README.md "$README_FILE" "README: DeepMorph $VERSION" >/dev/null
put_file LICENSE "$ROOT/../LICENSE" "Licence" >/dev/null
put_file THIRD-PARTY-LICENCES.txt "$ROOT/docs/licenses.txt" "The libraries' licences" >/dev/null
rm -f "$README_FILE"

BODY="![DeepMorph $VERSION](https://raw.githubusercontent.com/$REPO/$SHOT_COMMIT/screenshot.png)

$NOTES"
REL="v$VERSION"
if [[ -n "$DRY" ]]; then
    printf '%s\n' "$BODY" > "$DRY_DIR/release-notes.md"
    say "dry run: would publish $REL with ${MAC_PKG##*/} and ${WIN_ZIP##*/}"; exit 0
fi
if gh release view "$REL" -R "$REPO" >/dev/null 2>&1; then
    gh release upload "$REL" "$MAC_PKG" "$WIN_ZIP" -R "$REPO" --clobber >/dev/null
    gh release edit "$REL" -R "$REPO" --notes "$BODY" --latest >/dev/null
    say "updated $REL"
else
    gh release create "$REL" "$MAC_PKG" "$WIN_ZIP" -R "$REPO" --title "DeepMorph $VERSION" --notes "$BODY" --latest >/dev/null
    say "created $REL"
fi
say "https://github.com/$REPO/releases/tag/$REL"
