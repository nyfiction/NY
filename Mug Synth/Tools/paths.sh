# Shared locations for Mug Synth's scripts. Sourced (". paths.sh"), not run.
#
#   ROOT       the project folder (found from this file's own location; never hard-coded)
#   BUILD_DIR  where CMake builds. Deliberately OUTSIDE Google Drive, so compiler output
#              (~170 MB, rewritten on every build) isn't synced or backed up:
#              ~/Library/Caches is meant for regenerable data, and Time Machine skips it.
#              Override for one command with:  MUG_BUILD_DIR=/some/folder Tools/build.sh
#   COMPONENT  the built plug-in inside BUILD_DIR

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${MUG_BUILD_DIR:-$HOME/Library/Caches/NY Builds/Mug Synth}"
COMPONENT="$BUILD_DIR/AU/Mug Synth.component"
TOOL="$BUILD_DIR/MugSynthTool_artefacts/Release/MugSynthTool"
CMAKE="/Applications/CMake.app/Contents/bin/cmake"   # universal build (the /usr/local one is Intel-only)
[[ -x "$CMAKE" ]] || CMAKE="$(command -v cmake)"     # (the GitHub build machines: cmake on PATH)

# Refuse to treat anything but a dedicated build folder as BUILD_DIR, since scripts may delete it.
check_build_dir()
{
    case "$BUILD_DIR" in
        ""|"/"|"$HOME"|"$HOME/"|"$ROOT"|"$ROOT/"*)
            echo "error: refusing to use '$BUILD_DIR' as the build folder" >&2
            return 1 ;;
    esac
    case "$ROOT" in
        "$BUILD_DIR"/*) echo "error: the build folder must not contain the project" >&2; return 1 ;;
    esac
    return 0
}
