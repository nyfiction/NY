#!/bin/bash
# Leaves only the newest version of every installer in DEV/INSTALLERS (macOS), its "GitHub Installers" folder (published
# macOS versions that differ from the local ones) and its Windows folder; older ones go to the Trash. Run it after any new installer zip arrives there (mac_release.sh does).
#   .github/tidy_installers.sh [--dry-run]
# Only files named <App>-<version>-macOS-AppleSilicon.zip / <App>-<version>-Windows.zip are looked at
# (a version is digits and dots: test builds such as 2026.12-test are left alone).
set -euo pipefail
DRY=; [[ "${1:-}" == "--dry-run" ]] && DRY=1
DIR="$(cd "$(dirname "$0")/.." && pwd)/INSTALLERS"

tidy()   # folder, the end of the file names
{
    local f base app newest version dest
    [[ -d "$1" ]] || return 0
    for f in "$1"/*-"$2".zip; do
        [[ -e "$f" ]] || continue
        base="$(basename "$f" "-$2.zip")"
        [[ "$base" =~ ^([A-Za-z][A-Za-z-]*)-([0-9][0-9.]*)$ ]] || continue
        app="${BASH_REMATCH[1]}"; version="${BASH_REMATCH[2]}"
        newest="$(ls "$1" | sed -n "s/^$app-\([0-9][0-9.]*\)-$2\.zip\$/\1/p" | sort -V | tail -1)"
        [[ "$version" != "$newest" ]] || continue
        echo "older than $newest: $(basename "$f")"
        [[ -z "$DRY" ]] || continue
        dest="$HOME/.Trash/$(basename "$f")"
        [[ ! -e "$dest" ]] || dest="${dest%.zip} $(date +%H.%M.%S).zip"
        mv "$f" "$dest"
    done
}
tidy "$DIR" macOS-AppleSilicon
tidy "$DIR/GitHub Installers" macOS-AppleSilicon
tidy "$DIR/Windows" Windows
