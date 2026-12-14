#!/bin/bash
# The ONE place that says where Wuvi's tools write (as Wuv's). Nothing temporary goes into Google Drive: build, test
# and log output live in ~/Library/Caches/NY Builds/Wuvi.
WUVI_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export WUVI_BUILD_DIR="${WUVI_BUILD_DIR:-$HOME/Library/Caches/NY Builds/Wuvi}"
WUVI_APP="$WUVI_BUILD_DIR/Wuvi_artefacts/Release/Wuvi.app"
WUVI_TESTS="$WUVI_BUILD_DIR/WuviTests_artefacts/Release/WuviTests"
WUVI_TEST_OUTPUT="$WUVI_BUILD_DIR/test-output"
WUVI_SNAPS="$WUVI_BUILD_DIR/snaps"
WUVI_PLATFORM="macOS-AppleSilicon"                              # (the installer zip: Wuvi-<version>-macOS-AppleSilicon.zip)
WUVI_INSTALLER_WORK="$WUVI_BUILD_DIR/installer"                 # installer staging (never in Drive)
WUVI_GUIDE_WORK="$WUVI_BUILD_DIR/guide"                         # the guide's pictures and page
WUVI_INSTALLERS="${WUVI_INSTALLERS:-$WUVI_ROOT/../INSTALLERS}"  # where the installer zip goes (the GitHub build sets its own)
WUVI_VERSION="$(sed -n 's/^project(Wuvi VERSION \([0-9.]*\).*/\1/p' "$WUVI_ROOT/CMakeLists.txt")"
wuvi_refuse_drive() {
    case "$1" in
        *"/Library/CloudStorage/"*|*"/Google Drive/"*|*"/My Drive/"*)
            echo "error: refusing to write temporary output into Google Drive: $1" >&2; exit 1 ;;
    esac
}
wuvi_refuse_drive "$WUVI_BUILD_DIR"
# Signing: the "NY Local Signing" certificate in the login keychain when there is one (self-made, this Mac only). macOS
# keeps its permissions (screen, camera, microphone) for "com.ny.wuvi signed by that certificate", so they survive
# rebuilds; ad-hoc signing ("-") ties them to one build's fingerprint and they're asked again after every build.
WUVI_SIGN_ID="-"
if security find-identity -p codesigning 2>/dev/null | grep -q '"NY Local Signing"'; then
    WUVI_SIGN_ID="$(security find-identity -p codesigning | awk -F'"' '/"NY Local Signing"/ { split($0, a, " "); print a[2]; exit }')"
fi
wuvi_sign() { codesign --force --deep --sign "$WUVI_SIGN_ID" "$1"; }
