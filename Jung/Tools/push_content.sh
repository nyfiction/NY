#!/bin/bash
# Sends Jung's sample sources (Content/Imported) to the PRIVATE repository nyfiction/jung-content, which the GitHub
# pipeline (.github/workflows/jung.yml) fetches to build, test and make the installer. Content/Imported holds the
# owner's own recordings and one-shots from commercial libraries: it is never in the public NY repository.
#
#   Tools/push_content.sh "<what changed>"      (after adding, renaming or removing files in Content/Imported)
#
# The repository's git folder lives outside Google Drive, in ~/Library/Caches/NY Builds/jung-content.git, with
# Content/Imported as its working folder (nothing is copied). If that folder is gone (caches cleared), the script makes
# it again from GitHub. Commits carry the account's no-reply address. gh must be signed in (gh auth status).
set -euo pipefail

source "$(dirname "$0")/paths.sh"
MESSAGE="${1:?usage: push_content.sh \"<what changed>\"}"
WORK="$JUNG_ROOT/Content/Imported"
GD="$HOME/Library/Caches/NY Builds/jung-content.git"
URL="https://github.com/nyfiction/jung-content.git"
G() { /usr/bin/git --git-dir="$GD" --work-tree="$WORK" -c user.name=nyfiction \
        -c user.email=365631886+nyfiction@users.noreply.github.com "$@"; }

if [[ ! -d "$GD" ]]; then
    /usr/bin/git clone -q --bare "$URL" "$GD"
    G config core.bare false
    G config core.autocrlf false
    G config remote.origin.fetch '+refs/heads/*:refs/remotes/origin/*'
    G fetch -q origin
    G reset -q origin/main          # the index from GitHub; the files themselves stay as they are
fi
printf '.DS_Store\n' > "$GD/info/exclude"
G pull -q --rebase origin main 2>/dev/null || true
G add -A .
if G diff --cached --quiet; then
    echo "push_content: nothing changed in Content/Imported"
    exit 0
fi
G status --short
G commit -q -m "$MESSAGE"
G push -q origin HEAD:main
echo "push_content: sent ($(G log -1 --format=%h))"
