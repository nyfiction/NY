#!/bin/bash
# Runs Apple's strict AU validation on the installed Mug Synth and keeps the report in the build folder
# (outside Google Drive), not in the current folder:   Tools/validate.sh
set -euo pipefail
. "$(dirname "$0")/paths.sh"
check_build_dir
mkdir -p "$BUILD_DIR"
REPORT="$BUILD_DIR/auval-report.txt"
auval -strict -v aumu Mug1 NYsy > "$REPORT" 2>&1 || true
if grep -q "AU VALIDATION SUCCEEDED" "$REPORT"; then
    echo "AU VALIDATION SUCCEEDED (report: $REPORT)"
else
    echo "AU VALIDATION FAILED - see $REPORT" >&2
    exit 1
fi
