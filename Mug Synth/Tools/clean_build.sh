#!/bin/bash
# Deletes Mug Synth's build folder (outside Google Drive, see Tools/paths.sh) to free disk space,
# e.g. when you're done with Mug Synth for a while. Safe: the next Tools/build.sh recreates it
# from scratch (~85 s). The source code, the plug-in installed in Logic and the installer zips
# are not affected.

set -euo pipefail
. "$(dirname "$0")/paths.sh"
check_build_dir

if [[ -d "$BUILD_DIR" ]]; then
    size="$(du -sh "$BUILD_DIR" | cut -f1)"
    rm -rf "$BUILD_DIR"
    echo "Deleted $BUILD_DIR ($size freed)."
else
    echo "Nothing to clean: $BUILD_DIR does not exist."
fi
