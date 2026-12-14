#!/bin/bash
# Copies the released Windows installer of Ox and OxLite into DEV/INSTALLERS/Windows. Windows installers are
# built only by the release pipeline (.github/workflows/ox.yml), so this downloads the zip from the release on
# nyfiction/ox-releases.
#
#   Tools/fetch_windows_installer.sh [version]        (default: the version in CMakeLists.txt)
#
# Output: DEV/INSTALLERS/Windows/Ox-<version>-Windows.zip. Once the new zip is in place and is a valid zip, every
# other Ox-*-Windows.zip in that folder goes to the Trash (OX_TRASH_DIR overrides it for one run). Other apps' zips
# are never touched. Needs the GitHub CLI (gh), signed in.

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSION="${1:-$(sed -n 's/^project(Ox VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")}"
[[ -n "$VERSION" ]] || { echo "error: no version found" >&2; exit 1; }
[[ -d "$ROOT/../INSTALLERS" ]] || { echo "error: DEV/INSTALLERS not found" >&2; exit 1; }
DIST="$(cd "$ROOT/../INSTALLERS" && pwd)/Windows"
mkdir -p "$DIST"
TRASH="${OX_TRASH_DIR:-$HOME/.Trash}"
NAME="Ox-$VERSION-Windows.zip"

# Downloaded outside Drive first, so a failed download never leaves half a file in INSTALLERS.
TMP="$(mktemp -d "${TMPDIR:-/tmp}/ox-win.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
gh release download "v$VERSION" -R nyfiction/ox-releases -p "$NAME" -D "$TMP"
unzip -tq "$TMP/$NAME" > /dev/null || { echo "error: $NAME is not a valid zip" >&2; exit 1; }
LISTING="$(unzip -l "$TMP/$NAME")"   # (not piped into grep -q: with pipefail its early exit fails the pipe)
grep -q "Setup.exe" <<<"$LISTING" || { echo "error: $NAME has no Setup.exe" >&2; exit 1; }
mv -f "$TMP/$NAME" "$DIST/$NAME"
echo "Copied $NAME to $DIST"

for old in "$DIST"/Ox-*-Windows.zip; do
    [[ -e "$old" ]] || continue
    name="$(basename "$old")"
    [[ "$name" == "$NAME" ]] && continue
    dest="$TRASH/$name"
    [[ -e "$dest" ]] && dest="$TRASH/${name%.zip} $(date +%H.%M.%S).zip"
    mv "$old" "$dest"
    echo "Moved $name to the Trash"
done
