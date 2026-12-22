#!/bin/bash
# Publishes the current NirPic installer to GitHub Releases (user's rule, 2026-12-06):
# repo nyfiction/nirpic-releases, tag v<version>, title "NirPic <version>", with the
# "NirPic <version>.pkg" from the "Utilities Inst" folder beside the project attached exactly as built. Nothing else is
# uploaded (never source code on the download page; the source is in nyfiction/NY, folder NirPic). If the tag already exists, its .pkg is replaced (--clobber)
# instead of making a duplicate release. Older releases are never deleted.
#
# Screenshot (user's rule, 2026-12-06): every publish takes a fresh picture of the main window with
# the app's own snapshot mode (demo pictures and factory settings only), checks it
# (Tools/check_screenshot.swift reads its text and refuses anything that isn't demo content),
# commits it to the repo as screenshot.png (replacing the old one; the README shows it) and puts
# it in the release notes (linked to that commit, so each release keeps its own picture). It is
# never attached to the release as a download. If the snapshot or the check fails, the release is
# still published, without a new picture, and a warning is printed.
#
# Release notes: Tools/release_notes/<version>.md if present, else a short generic text.
# They are public: only user-facing text, no file paths, e-mail addresses, personal file names
# or internal tools.
#
# Uses the GitHub CLI's own sign-in; this script never handles tokens. Exits non-zero on any
# problem (make_installer.sh reports it and carries on).
set -euo pipefail
. "$(dirname "$0")/paths.sh"

GH=/opt/homebrew/bin/gh
REPO="nyfiction/nirpic-releases"
DIST="$(cd "$ROOT/.." && pwd)/Utilities Inst"
PKG="$DIST/NirPic $VERSION.pkg"
TAG="v$VERSION"
TITLE="NirPic $VERSION"

[[ -x "$GH" ]] || { echo "publish: GitHub CLI not found at $GH" >&2; exit 1; }
"$GH" auth status >/dev/null 2>&1 || { echo "publish: GitHub CLI is not signed in (run: gh auth login)" >&2; exit 1; }
[[ -f "$PKG" ]] || { echo "publish: installer not found: NirPic $VERSION.pkg" >&2; exit 1; }
xcrun stapler validate -q "$PKG" && spctl -a -t install "$PKG" || { echo "publish: the installer isn't signed and approved by Apple" >&2; exit 1; }   # (the page says it is)

NOTES_FILE="$ROOT/Tools/release_notes/$VERSION.md"
if [[ -f "$NOTES_FILE" ]]; then
    NOTES="$(cat "$NOTES_FILE")"
else
    NOTES="NirPic resizes, rotates and renames batches of JPEG, PNG and HEIC pictures into new JPEG files, and turns Photoshop (PSD) drawings into PNG and Illustrator (AI) files.

Requires macOS 13 or later on Apple Silicon.

Download the \`.pkg\` below and double-click it. It is signed with an Apple developer certificate and checked by Apple."
fi

# --- Commits to the repo (privacy rule, 2026-12-06) ----------------------------------------
# Every commit this script makes names the account's GitHub no-reply address as author AND
# committer (GitHub's API would otherwise record the account's real e-mail publicly). After each
# commit both e-mails are read back; anything else stops the script with an error.
NOREPLY_NAME="nyfiction"
NOREPLY_EMAIL="365631886+nyfiction@users.noreply.github.com"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# commit_file <path in repo> <local file> <message>: sets LAST_COMMIT to the new commit's sha
# ("" = file unchanged, nothing committed); returns 1 on an API failure. Runs in this shell, so
# a wrong e-mail really stops the whole script (exit 3).
LAST_COMMIT=""
commit_file() {
    LAST_COMMIT=""
    local path="$1" file="$2" msg="$3" old_sha commit emails
    old_sha="$("$GH" api "repos/$REPO/contents/$path" --jq .sha 2>/dev/null || true)"
    # Unchanged (same git blob) → no commit.
    if [[ -n "$old_sha" && "$old_sha" == "$(git hash-object "$file")" ]]; then return 0; fi
    python3 - "$file" "$msg" "$old_sha" "$NOREPLY_NAME" "$NOREPLY_EMAIL" > "$WORK/body.json" <<'PY'
import base64, json, sys
file, msg, sha, name, email = sys.argv[1:6]
who = {"name": name, "email": email}
body = {"message": msg, "content": base64.b64encode(open(file, "rb").read()).decode(),
        "author": who, "committer": who}
if sha: body["sha"] = sha
print(json.dumps(body))
PY
    commit="$("$GH" api -X PUT "repos/$REPO/contents/$path" --input "$WORK/body.json" --jq .commit.sha)" || return 1
    emails="$("$GH" api "repos/$REPO/commits/$commit" --jq '.commit.author.email + " " + .commit.committer.email')"
    if [[ "$emails" != "$NOREPLY_EMAIL $NOREPLY_EMAIL" ]]; then
        echo "error: commit $commit was recorded with e-mails other than the no-reply address. STOPPED." >&2
        exit 3
    fi
    LAST_COMMIT="$commit"
}

# README (source: Tools/releases_repo/README.md), only when it changed.
if commit_file README.md "$ROOT/Tools/releases_repo/README.md" "Update README"; then
    [[ -n "$LAST_COMMIT" ]] && echo "README updated in the repo"
else
    echo "warning: couldn't update the README in the repo" >&2
fi

# --- Screenshot --------------------------------------------------------------------------
SHOT="$WORK/screenshot.png"
SHOT_URL=""
if NIRPIC_SNAPSHOT="$SHOT" "$APP/Contents/MacOS/NirPic" -ApplePersistenceIgnoreState YES >/dev/null 2>&1 \
   && [[ -s "$SHOT" ]]; then
    if swift "$ROOT/Tools/check_screenshot.swift" "$SHOT"; then
        if commit_file screenshot.png "$SHOT" "Screenshot of NirPic $VERSION"; then
            COMMIT="$LAST_COMMIT"
            if [[ -z "$COMMIT" ]]; then
                COMMIT="$("$GH" api "repos/$REPO/commits?path=screenshot.png&per_page=1" --jq '.[0].sha')"
            fi
            SHOT_URL="https://raw.githubusercontent.com/$REPO/$COMMIT/screenshot.png"
            echo "Screenshot committed to the repo"
        else
            echo "warning: couldn't commit the screenshot; publishing without it" >&2
        fi
    else
        echo "warning: the screenshot didn't pass the check; publishing without it" >&2
    fi
else
    echo "warning: couldn't take the screenshot; publishing without it" >&2
fi
if [[ -n "$SHOT_URL" ]]; then
    NOTES="![NirPic $VERSION]($SHOT_URL)

$NOTES"
fi

# --- Release ---------------------------------------------------------------------------
# GitHub turns spaces in asset names into dots; the label keeps the readable name.
ASSET="$PKG#NirPic $VERSION.pkg"

if "$GH" release view "$TAG" --repo "$REPO" >/dev/null 2>&1; then
    "$GH" release upload "$TAG" "$ASSET" --repo "$REPO" --clobber
    "$GH" release edit "$TAG" --repo "$REPO" --title "$TITLE" --notes "$NOTES" >/dev/null
    echo "Updated release $TITLE (installer replaced)"
else
    "$GH" release create "$TAG" "$ASSET" --repo "$REPO" --title "$TITLE" --notes "$NOTES" --latest
    echo "Published release $TITLE"
fi
echo "https://github.com/$REPO/releases/tag/$TAG"
