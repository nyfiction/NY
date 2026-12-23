# Shared locations for DeepMorph's scripts. Sourced (". paths.sh"), not run.
#   ROOT the project; BUILD_DIR outside Google Drive (override: DEEPMORPH_BUILD_DIR=...); COMPONENT the built AU
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${DEEPMORPH_BUILD_DIR:-$HOME/Library/Caches/NY Builds/DeepMorph}"
COMPONENT="$BUILD_DIR/AU/DeepMorph.component"
VST3="$BUILD_DIR/VST3/DeepMorph.vst3"
TESTS="$BUILD_DIR/DeepMorphTests"
LAB="$BUILD_DIR/DeepMorphLab"
CMAKE="/Applications/CMake.app/Contents/bin/cmake"   # (the /usr/local one is Intel-only)
[[ -x "$CMAKE" ]] || CMAKE="$(command -v cmake)"

# Refuse anything but a dedicated build folder, since scripts may delete it.
check_build_dir()
{
    case "$BUILD_DIR" in
        ""|"/"|"$HOME"|"$HOME/"|"$ROOT"|"$ROOT/"*|*"/Library/CloudStorage/"*|*"/Google Drive/"*)
            echo "error: refusing to use '$BUILD_DIR' as the build folder" >&2; return 1 ;;
    esac
    return 0
}
