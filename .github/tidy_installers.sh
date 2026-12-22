#!/bin/bash
# Leaves only the newest version of every installer in DEV/INSTALLERS (macOS), its "GitHub Installers" folder (published
# macOS versions that differ from the local ones) and its Windows folder; older ones go to the Trash. Run it after any new installer arrives there (mac_release.sh does).
#   .github/tidy_installers.sh [--dry-run]
# Only files named <App>-<version>-macOS-AppleSilicon.pkg (or .zip) / <App>-<version>-Windows.zip are looked at
# (a version is digits and dots: test builds such as 2026.12-test are left alone).
set -euo pipefail
DRY=; [[ "${1:-}" == "--dry-run" ]] && DRY=1
DIR="$(cd "$(dirname "$0")/.." && pwd)/INSTALLERS"

tidy()   # folder, the end of the file names (macOS installers were zips until 2026-12-22, now they are .pkg files)
{
    local f base app newest version dest ext
    [[ -d "$1" ]] || return 0
    for f in "$1"/*-"$2".zip "$1"/*-"$2".pkg; do
        [[ -e "$f" ]] || continue
        ext="${f##*.}"
        base="$(basename "$f" "-$2.$ext")"
        [[ "$base" =~ ^([A-Za-z][A-Za-z-]*)-([0-9][0-9.]*)$ ]] || continue
        app="${BASH_REMATCH[1]}"; version="${BASH_REMATCH[2]}"
        newest="$(ls "$1" | sed -n -E "s/^$app-([0-9][0-9.]*)-$2\.(zip|pkg)\$/\1/p" | sort -V | tail -1)"
        [[ "$version" != "$newest" ]] || continue
        echo "older than $newest: $(basename "$f")"
        [[ -z "$DRY" ]] || continue
        dest="$HOME/.Trash/$(basename "$f")"
        [[ ! -e "$dest" ]] || dest="${dest%.*} $(date +%H.%M.%S).$ext"
        mv "$f" "$dest"
    done
}
tidy "$DIR" macOS-AppleSilicon
tidy "$DIR/GitHub Installers" macOS-AppleSilicon
tidy "$DIR/Windows" Windows
