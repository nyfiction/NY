#!/bin/bash
# The ONE place that says where Wuv's tools write. Every script in Tools/ sources it:   source "$(dirname "$0")/paths.sh"
#
# Rule (the owner, 2026-12-07): nothing temporary goes into Google Drive. Build, test, log and staging output live in
# ~/Library/Caches/NY Builds/Wuv (regenerable, not synced, not backed up by Time Machine). The only things a build
# writes into Drive are the deliverables: the installer zip in DEV/INSTALLERS (plus source / docs edits by hand).
#
#   WUV_ROOT         the project (found from this file's location, never hard-coded)
#   WUV_BUILD_DIR    the build folder (override by setting it before running a script; it must not be in Drive)
#   WUV_APP          the built app;  WUV_TEST_OUTPUT, WUV_SNAPS, WUV_LAB, WUV_INSTALLER_WORK: tool output in the build folder
#   WUV_INSTALLERS   where the installer zip goes (DEV/INSTALLERS, next to the project)

WUV_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# macOS only (the owner, 2026-12-08: the Mac project has no platform switches; Windows is its own project,
# DEV/Windows/Wuv). The name in the installer zip: Wuv-<version>-macOS-AppleSilicon.zip.
WUV_PLATFORM="macOS-AppleSilicon"
export WUV_BUILD_DIR="${WUV_BUILD_DIR:-$HOME/Library/Caches/NY Builds/Wuv}"
WUV_APP="$WUV_BUILD_DIR/Wuv_artefacts/Release/Wuv.app"
WUV_TEST_OUTPUT="$WUV_BUILD_DIR/test-output"
WUV_SNAPS="$WUV_BUILD_DIR/snaps"
WUV_LAB="$WUV_BUILD_DIR/lab"
WUV_INSTALLER_WORK="$WUV_BUILD_DIR/installer"
WUV_INSTALLERS="${WUV_INSTALLERS:-$WUV_ROOT/../INSTALLERS}"   # (the GitHub build sets its own)
WUV_RELEASE_SHOT="$WUV_TEST_OUTPUT/release/screenshot.png"   # the GitHub screenshot (demo content only)
WUV_TESTS_PASSED="$WUV_BUILD_DIR/.wuv-tests-passed-$WUV_PLATFORM"   # "<version> <sha256 of the zip>": the publisher's check

# The guard: temporary output never goes into Google Drive.
wuv_refuse_drive() {
    case "$1" in
        *"/Library/CloudStorage/"*|*"/Google Drive/"*|*"/My Drive/"*)
            echo "error: refusing to write temporary output into Google Drive: $1" >&2
            echo "       (build, test, log and staging output belong in ~/Library/Caches/NY Builds/Wuv - see Tools/paths.sh)" >&2
            exit 1 ;;
    esac
}
wuv_refuse_drive "$WUV_BUILD_DIR"
