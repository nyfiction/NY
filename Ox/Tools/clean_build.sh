#!/bin/bash
# Deletes Ox's build folder (outside Google Drive) to free disk space. The next Tools/build.sh recreates it.
set -euo pipefail
. "$(dirname "$0")/paths.sh"
check_build_dir
if [[ -d "$BUILD_DIR" ]]; then size="$(du -sh "$BUILD_DIR" | cut -f1)"; rm -rf "$BUILD_DIR"; echo "Deleted $BUILD_DIR ($size freed)."
else echo "Nothing to clean: $BUILD_DIR does not exist."; fi
