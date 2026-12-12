#!/bin/bash
# Publishes this version's installer zip to GitHub Releases (the user's standing rule, 2026-12-06).
#
#   Tools/publish_release.sh            (make_installer.sh runs it at its end)
#
# What it publishes: ONLY the zip(s) this project's own scripts made for this version, found in
# DEV/INSTALLERS. Never source code or anything else. Today that is one file:
#     MugSynth-<version>-macOS-AppleSilicon.zip  ->  release "v<version>", titled "Mug Synth <version>"
# (A future content pack zip would get its own release, tagged "<pack>-v<its version>", so the
# main product stays "Latest". There is none yet: PACKS below is empty.)
#
# Where: the public repository nyfiction/mugsynth-releases (created here with only a README.md
# if it doesn't exist). Uses the GitHub CLI's own sign-in; this script never handles tokens.
#
# Safety:
#   - publishes only a build that passed Tools/build.sh --test: the plug-in in the zip must be
#     the exact binary the tests passed (fingerprint written by build.sh)
#   - an existing tag gets its zip replaced (--clobber), never a duplicate release; older
#     releases are never deleted
#   - release notes come from docs/release-notes/<version>.md (written for users) and are
#     refused if they contain a file path, an e-mail address or a recording file name
#   - MUG_NO_PUBLISH=1 skips it for one run (e.g. a test installer)
#   - screenshot.png (the window, demo content only, from the tested build's run) is committed to the
#     repo and shown in the README and the notes, never attached to a release

set -euo pipefail
. "$(dirname "$0")/paths.sh"

GH=/opt/homebrew/bin/gh
OWNER=nyfiction
REPO="$OWNER/mugsynth-releases"
PRODUCT="Mug Synth"
INSTALLERS="$(cd "$ROOT/.." && pwd)/INSTALLERS"
PACKS=()   # extra zips this project makes, as "pack-name|zip file name|version" (none yet)

say() { echo "publish: $*"; }

if [[ "${MUG_NO_PUBLISH:-}" == 1 ]]; then say "skipped (MUG_NO_PUBLISH=1)"; exit 0; fi

# The version, read as make_installer.sh does: the built plug-in's, which must match CMakeLists.txt.
VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$COMPONENT/Contents/Info.plist")"
SOURCE_VERSION="$(sed -n 's/^project(MugSynth VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[[ "$VERSION" == "$SOURCE_VERSION" ]] || { say "error: built $VERSION but CMakeLists.txt says $SOURCE_VERSION" >&2; exit 1; }
ZIP="$INSTALLERS/MugSynth-$VERSION-macOS-AppleSilicon.zip"
[[ -f "$ZIP" ]] || { say "error: $(basename "$ZIP") is not in INSTALLERS - run Tools/make_installer.sh" >&2; exit 1; }

# Only a build whose tests passed (build.sh --test writes this after "ALL CHECKS PASSED").
PASSED="$BUILD_DIR/.mugsynth-tests-passed"
FINGERPRINT="$VERSION $(shasum -a 256 "$COMPONENT/Contents/MacOS/Mug Synth" | cut -d' ' -f1)"
if [[ ! -f "$PASSED" || "$(cat "$PASSED")" != "$FINGERPRINT" ]]; then
    say "not published: this build has not passed Tools/build.sh --test" >&2
    exit 1
fi

"$GH" auth status >/dev/null 2>&1 || { say "error: the GitHub CLI is not signed in (gh auth status)" >&2; exit 1; }

# Release notes, for users. Refuse anything that looks like a path, an address or a recording.
NOTES_FILE="$ROOT/docs/release-notes/$VERSION.md"
if [[ -f "$NOTES_FILE" ]]; then NOTES="$(cat "$NOTES_FILE")"; else NOTES="$PRODUCT $VERSION."; fi
NOTES+=$'\n\n'"Requires macOS 12 or later on a Mac with Apple Silicon. Download the zip below, open it and"
NOTES+=" double-click the installer; the first time, approve it in System Settings > Privacy & Security >"
NOTES+=" Open Anyway (the zip's READ ME FIRST explains each step)."
NOTES+=$'\n\n'"Mug Synth was created by Nir Yaniv. It is built with MakeASound, the audio plug-in library by Eyal Amir,"
NOTES+=" and his libraries eacp, Miro, EADataStructures, ESIMD and ResEmbed (MIT licence); Apple's AudioUnitSDK"
NOTES+=" (Apache License 2.0); and NY's own EffectsCore and PerKeyPressure. The zip's Licenses.txt holds their licences."
if grep -Eqi '(/Users/|~/|My Drive|[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[a-z]{2,}|\.(wav|aif|aiff|mid|logicx)\b)' <<<"$NOTES"; then
    say "error: the release notes contain a path, an address or a file name; fix $NOTES_FILE" >&2
    exit 1
fi

# The screenshot (user's rule): the window at its normal size, from the same test run that cleared
# this build (MugSynthTool writes it with the guide pictures: a factory preset and a played chord,
# demo content only). It is committed to the repo as screenshot.png and shown in the README and the
# release notes; it is never attached to a release as a download.
SHOT="$BUILD_DIR/test-output/release/screenshot.png"
BINARY="$COMPONENT/Contents/MacOS/Mug Synth"
[[ -f "$SHOT" && "$SHOT" -nt "$BINARY" && ! "$SHOT" -nt "$PASSED" ]] \
    || { say "error: no screenshot from this build's test run - run Tools/build.sh --test" >&2; exit 1; }
[[ "$(sips -g pixelWidth -g pixelHeight "$SHOT" | awk '/pixel/ {printf "%s ", $2}')" == "1438 628 " ]] \
    || { say "error: the screenshot is not the window's normal size (1438 x 628)" >&2; exit 1; }

# The repository: create it once (public, no source, ever). Its files are README.md and screenshot.png.
if ! "$GH" repo view "$REPO" >/dev/null 2>&1; then
    say "creating $REPO"
    "$GH" repo create "$REPO" --public --description "Installers for $PRODUCT, an Audio Unit synthesizer for macOS" >/dev/null
fi

# Commits are made in the name of the account's GitHub no-reply address, never its real e-mail
# (privacy, 2026-12-06: without this the API used the account's primary e-mail, visible in every commit).
GH_LOGIN="$("$GH" api user -q .login)"
NOREPLY="$("$GH" api user -q .id)+$GH_LOGIN@users.noreply.github.com"

# Puts a local file into the repo (one commit) unless it is already identical; prints the commit that
# last changed that file. Uses GitHub's contents API (no clone, no git credentials here).
put_file()   # repo path, local file, commit message
{
    local path="$1" file="$2" message="$3" remote body
    remote="$("$GH" api "repos/$REPO/contents/$path" -q .sha 2>/dev/null || true)"
    if [[ "$remote" != "$(/usr/bin/git hash-object "$file")" ]]; then
        body="$(mktemp)"
        /usr/bin/python3 -I -c 'import base64, json, sys
who = {"name": sys.argv[5], "email": sys.argv[6]}
d = {"message": sys.argv[2], "content": base64.b64encode(open(sys.argv[1], "rb").read()).decode(),
     "author": who, "committer": who}
if sys.argv[3]: d["sha"] = sys.argv[3]
json.dump(d, open(sys.argv[4], "w"))' "$file" "$message" "$remote" "$body" "$GH_LOGIN" "$NOREPLY"
        local emails
        emails="$("$GH" api -X PUT "repos/$REPO/contents/$path" --input "$body" -q '.commit.author.email + " " + .commit.committer.email')"
        rm -f "$body"
        [[ "$emails" == "$NOREPLY $NOREPLY" ]] || { say "error: GitHub recorded another e-mail on the $path commit" >&2; exit 1; }
        say "updated $path" >&2
    fi
    "$GH" api "repos/$REPO/commits?path=$path&per_page=1" -q '.[0].sha'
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

## Credits

$PRODUCT was created by **Nir Yaniv**. It is built with **MakeASound**, the audio plug-in library by
**Eyal Amir**, and his libraries eacp (the window and its graphics), Miro, EADataStructures, ESIMD and
ResEmbed (MIT licence); Apple's AudioUnitSDK (Apache License 2.0); and NY's own EffectsCore (filters and
stereo effects) and PerKeyPressure (per-key aftertouch) libraries. Their licence texts are in the zip's
Licenses.txt.
EOF
put_file README.md "$README_FILE" "README" >/dev/null
rm -f "$README_FILE"

# The release notes show this version's screenshot, pinned to the commit that holds it (so an old
# release keeps its own picture after newer ones replace screenshot.png).
NOTES="![The $PRODUCT $VERSION window](https://raw.githubusercontent.com/$REPO/$SHOT_COMMIT/screenshot.png)"$'\n\n'"$NOTES"

# One release per zip: replace the zip if the tag exists, otherwise create the release.
publish()   # tag, title, zip, notes, latest (true / false)
{
    local tag="$1" title="$2" zip="$3" notes="$4"
    if "$GH" release view "$tag" -R "$REPO" >/dev/null 2>&1; then
        "$GH" release upload "$tag" "$zip" -R "$REPO" --clobber >/dev/null
        "$GH" release edit "$tag" -R "$REPO" --notes "$notes" >/dev/null
        say "replaced the zip and notes of $tag"
    else
        "$GH" release create "$tag" "$zip" -R "$REPO" --title "$title" --notes "$notes" --latest="$5" >/dev/null
        say "created release $tag"
    fi
    say "https://github.com/$REPO/releases/tag/$tag"
}

publish "v$VERSION" "$PRODUCT $VERSION" "$ZIP" "$NOTES" true
for pack in "${PACKS[@]+"${PACKS[@]}"}"; do
    IFS='|' read -r name file ver <<<"$pack"
    [[ -f "$INSTALLERS/$file" ]] || continue
    publish "$name-v$ver" "$PRODUCT $name $ver" "$INSTALLERS/$file" "$PRODUCT $name $ver." false
done
