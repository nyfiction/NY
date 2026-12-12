#!/bin/bash
# The one place Chop's scripts take their folders from (sourced: `source "$(dirname "$0")/paths.sh"`).
#
# The owner's rule (2026-12-07): nothing temporary goes into Google Drive. Build, test, log and staging output live
# in ~/Library/Caches/NY Builds/Chop (regenerable, not synced, not backed up by Time Machine). The only things a build
# writes into Drive are the deliverables: the installer zip in DEV/INSTALLERS (the latest only: older
# ones are deleted, the owner's rule of 2026-12-10).
#
#   ROOT     the project (found from this file's own location; never hard-coded)
#   BUILD    $CHOP_BUILD_DIR, else ~/Library/Caches/NY Builds/Chop (exported as CHOP_BUILD_DIR, so ChopTool,
#            ChopTests and the app's snapshot modes use the same folder for relative output names)
#   DIST     $CHOP_INSTALLERS, else DEV/INSTALLERS (deliverables; the GitHub build sets its own)
#   APP, AU  the built Standalone app and AU (2.0.0, makeasound: $BUILD/Chop.app, $BUILD/AU/Chop.component)
#   TOOL, TESTS   the built ChopTool and ChopTests
#   refuse_drive <path> <what>   fails with a clear error if <path> is inside Google Drive

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PROJECT_NAME="Chop"
BUILD="${CHOP_BUILD_DIR:-$HOME/Library/Caches/NY Builds/$PROJECT_NAME}"
DIST="${CHOP_INSTALLERS:-$ROOT/../INSTALLERS}"

refuse_drive () {
    case "$1/" in
        *"/Library/CloudStorage/"* | *"/Google Drive/"*)
            echo "error: $2 would go into Google Drive ($1)." >&2
            echo "       Temporary output must stay outside it: ~/Library/Caches/NY Builds/$PROJECT_NAME (or set CHOP_BUILD_DIR elsewhere)." >&2
            return 1 ;;
    esac
    return 0
}

refuse_drive "$BUILD" "the build folder" || exit 1
APP="$BUILD/Chop.app"
AU="$BUILD/AU/Chop.component"
TOOL="$BUILD/ChopTool"
TESTS="$BUILD/ChopTests"
export CHOP_BUILD_DIR="$BUILD"
