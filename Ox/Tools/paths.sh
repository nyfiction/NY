# Shared locations for Ox's scripts. Sourced (". paths.sh"), not run.
#
#   ROOT       the project folder (found from this file's own location; never hard-coded)
#   BUILD_DIR  where CMake builds: OUTSIDE Google Drive (the owner's rule: nothing temporary in Drive).
#              Override for one command with:  OX_BUILD_DIR=/some/folder Tools/build.sh
#   COMPONENT  the built plug-in;  TESTS  the offline test program

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${OX_BUILD_DIR:-$HOME/Library/Caches/NY Builds/Ox}"
COMPONENT="$BUILD_DIR/AU/Ox.component"
LITE_COMPONENT="$BUILD_DIR/AU/OxLite.component"   # OxLite (0.9.0)
TESTS="$BUILD_DIR/OxTests"
CMAKE="/Applications/CMake.app/Contents/bin/cmake"   # (the /usr/local one is Intel-only)
[[ -x "$CMAKE" ]] || CMAKE="$(command -v cmake)"     # (the GitHub build machines: cmake on PATH)

# Refuse anything but a dedicated build folder, since scripts may delete it.
check_build_dir()
{
    case "$BUILD_DIR" in
        ""|"/"|"$HOME"|"$HOME/"|"$ROOT"|"$ROOT/"*|*"/Library/CloudStorage/"*|*"/Google Drive/"*)
            echo "error: refusing to use '$BUILD_DIR' as the build folder" >&2
            return 1 ;;
    esac
    case "$ROOT" in
        "$BUILD_DIR"/*) echo "error: the build folder must not contain the project" >&2; return 1 ;;
    esac
    return 0
}
