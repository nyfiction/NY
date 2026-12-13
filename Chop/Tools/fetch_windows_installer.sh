#!/bin/bash
# Copies Chop's Windows installer into DEV/INSTALLERS/Windows (the owner's rule: non-macOS installers in
# INSTALLERS/<OS>). Windows installers are built only on GitHub (.github/workflows/chop.yml), so this downloads the zip:
# from release v<version> on nyfiction/chop-releases if it exists, else from the newest successful Chop build of main.
#
#   Tools/fetch_windows_installer.sh [version]        (default: the version in CMakeLists.txt)
#
# Output: DEV/INSTALLERS/Windows/Chop-<version>-Windows.zip. Once it is in place and a valid zip, every other
# Chop-*-Windows.zip there is deleted (the owner: older installers are deleted, not kept). Other apps' zips are never
# touched. Needs the GitHub CLI (gh), signed in.
set -euo pipefail
source "$(cd "$(dirname "$0")" && pwd)/paths.sh"
GH=/opt/homebrew/bin/gh; [[ -x "$GH" ]] || GH=gh
VERSION="${1:-$(sed -n 's/^project(Chop VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")}"
[[ -n "$VERSION" ]] || { echo "error: no version found" >&2; exit 1; }
WIN="$DIST/Windows"
mkdir -p "$WIN"
NAME="Chop-$VERSION-Windows.zip"

# Downloaded outside Drive first, so a failed download never leaves half a file in INSTALLERS.
TMP="$(mktemp -d "${TMPDIR:-/tmp}/chop-win.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
if ! "$GH" release download "v$VERSION" -R nyfiction/chop-releases -p "$NAME" -D "$TMP" 2>/dev/null; then
    RUN="$("$GH" run list -R nyfiction/NY --workflow chop.yml --branch main --status success --limit 1 --json databaseId -q '.[0].databaseId')"
    [[ -n "$RUN" ]] || { echo "error: no release v$VERSION and no successful Chop build of main" >&2; exit 1; }
    "$GH" run download "$RUN" -R nyfiction/NY -n chop-windows -D "$TMP"
fi
[[ -f "$TMP/$NAME" ]] || { echo "error: no $NAME (the build made: $(ls "$TMP" | tr '\n' ' '))" >&2; exit 1; }
unzip -tq "$TMP/$NAME" > /dev/null || { echo "error: $NAME is not a valid zip" >&2; exit 1; }
unzip -l "$TMP/$NAME" | grep -q "Setup.exe" || { echo "error: $NAME has no Setup.exe" >&2; exit 1; }
mv -f "$TMP/$NAME" "$WIN/$NAME"
echo "Copied $NAME to $WIN"
for old in "$WIN"/Chop-*-Windows.zip; do
    [[ -e "$old" && "$(basename "$old")" != "$NAME" ]] || continue
    rm -f "$old"
    echo "Deleted the older $(basename "$old")"
done
