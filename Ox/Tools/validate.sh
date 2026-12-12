#!/bin/bash
# Apple's strict AU validation of the installed Ox; the report stays in the build folder:   Tools/validate.sh
set -euo pipefail
. "$(dirname "$0")/paths.sh"
check_build_dir
mkdir -p "$BUILD_DIR"
REPORT="$BUILD_DIR/auval-report.txt"
# Ox, then OxLite (0.9.0): auval -strict, then every bus layout
for sub in Oxst OxLt; do
    REPORT="$BUILD_DIR/auval-report-$sub.txt"
    auval -strict -v aufx $sub NYsy > "$REPORT" 2>&1 || true
    if grep -q "AU VALIDATION SUCCEEDED" "$REPORT"; then
        echo "AU VALIDATION SUCCEEDED: $sub (report: $REPORT)"
        "$(dirname "$0")/check_au_buses.sh" $sub
    else
        echo "AU VALIDATION FAILED: $sub - see $REPORT" >&2
        exit 1
    fi
done
