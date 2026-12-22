# Jung's paths, sourced by every script in Tools/ (`source "$(dirname "$0")/paths.sh"`). The one place they are defined.
#
# The owner's rule (2026-12-07): nothing temporary goes into Google Drive. Build folders, compiler output, test output,
# logs, validation reports, installer staging and generated docs working files live in
#     ~/Library/Caches/NY Builds/Jung
# (regenerable, not synced by Drive, not backed up by Time Machine). The only things a build writes into Drive are the
# deliverables (the installer zips in DEV/INSTALLERS) and the source and docs edits made by hand.
#
#   JUNG_ROOT        the project (found from this file's own location: nothing hard-codes it)
#   JUNG_BUILD       the build folder ($JUNG_BUILD_DIR overrides it; never inside Google Drive)
#   JUNG_DELIVERY    DEV/INSTALLERS, next to the project (the deliverables)
#   jung_guard_temp <path> <what>   stops with an error if <path> is inside Google Drive

JUNG_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
JUNG_BUILD="${JUNG_BUILD_DIR:-$HOME/Library/Caches/NY Builds/Jung}"
JUNG_DELIVERY="$(cd "$JUNG_ROOT/.." && pwd)/INSTALLERS"
# 1.7.1 (the owner's rule, 2026-12-21): the downloads' Mac installer (Jung has a separate local one) goes to its own folder
JUNG_DELIVERY_PUBLIC="$JUNG_DELIVERY/GitHub Installers"

jung_guard_temp ()
{
    local path="$1" what="${2:-temporary output}"
    case "$path" in
        *"/Library/CloudStorage/"* | *"/Google Drive/"*)
            echo "error: $what would be written inside Google Drive:" >&2
            echo "       $path" >&2
            echo "       Temporary output belongs in ~/Library/Caches/NY Builds/Jung (or set JUNG_BUILD_DIR outside Drive)." >&2
            exit 1 ;;
    esac
}

jung_guard_temp "$JUNG_BUILD" "the build folder"
mkdir -p "$JUNG_BUILD"

# The owner's rule (2026-12-10): after a new installer is built and checked, the older ones matching `pattern` go to the
# Trash: those in the output folder (but `keep`) and those in DEV/Misc/Older Installers. Usage:
#   jung_trash_old_zips <output folder> <glob pattern> <file name to keep>
jung_trash_old_zips() {
    local dist="$1" pattern="$2" keep="$3" older f
    older="$(cd "$JUNG_ROOT/.." && pwd)/Misc/Older Installers"
    for f in "$dist"/$pattern "$older"/$pattern; do
        [[ -e "$f" ]] || continue
        [[ "$f" == "$dist/$keep" ]] && continue
        local name; name="$(basename "$f")"
        local target="$HOME/.Trash/$name"
        [[ -e "$target" ]] && target="$HOME/.Trash/${name%.zip} $(date +%H%M%S).zip"
        mv "$f" "$target" && echo "Moved the old installer $name to the Trash"
    done
}
