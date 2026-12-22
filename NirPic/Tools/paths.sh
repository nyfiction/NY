# Shared locations for NirPic's scripts. Sourced (". paths.sh"), not run.
#
#   ROOT       the project folder (found from this file's own location; never hard-coded)
#   BUILD_DIR  build output, deliberately OUTSIDE Google Drive (regenerable, not synced).
#              Override for one command with:  IR_BUILD_DIR=/some/folder Tools/build.sh
#   APP        the built app inside BUILD_DIR
#   VERSION    the app version (bump it in Tools/VERSION before sending an update)
#
# Rule (user's, 2026-12-07): nothing temporary goes into Google Drive. Build, test, log and
# staging output live in BUILD_DIR (~/Library/Caches/NY Builds/NirPic: regenerable, not synced,
# not backed up by Time Machine). Every script sources this file and gets its paths from here;
# `refuse_drive <path> <what>` stops a script that would write temporary output into Drive.
# The only things a build writes into Drive are the deliverables: the installer in
# "Utilities Inst" beside the project (and source/doc edits made by hand).

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${IR_BUILD_DIR:-$HOME/Library/Caches/NY Builds/NirPic}"
APP="$BUILD_DIR/NirPic.app"
VERSION="$(tr -d '[:space:]' < "$ROOT/Tools/VERSION")"

# refuse_drive <path> <what>: exit with a clear error if <path> is inside Google Drive (or any
# other cloud-synced folder under ~/Library/CloudStorage).
refuse_drive() {
    case "$1" in
        *"/Library/CloudStorage/"*|*"/Google Drive/"*)
            echo "error: refusing to write $2 into Google Drive: $1" >&2
            echo "       Temporary output belongs in ~/Library/Caches/NY Builds/NirPic (see Tools/paths.sh)." >&2
            exit 1 ;;
    esac
}
refuse_drive "$BUILD_DIR/" "build output (BUILD_DIR / IR_BUILD_DIR)"
