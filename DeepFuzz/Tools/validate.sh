#!/bin/bash
# Apple's strict AU validation of the installed DeepFuzz; the report stays in the build folder
set -euo pipefail
. "$(dirname "$0")/paths.sh"
check_build_dir
REPORT="$BUILD_DIR/auval-report.txt"
auval -strict -v aufx Fuz1 NYsy > "$REPORT" 2>&1 || true
if grep -q "AU VALIDATION SUCCEEDED" "$REPORT"; then echo "AU VALIDATION SUCCEEDED (report: $REPORT)"
else echo "AU VALIDATION FAILED - see $REPORT" >&2; exit 1; fi
