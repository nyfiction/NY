#!/bin/bash
# Runs Apple's Audio Unit validator on the INSTALLED Jung and saves the report in the build folder
# (~/Library/Caches/NY Builds/Jung/auval-report.txt: nothing temporary goes into Google Drive).
#
#   Tools/validate.sh             (run from anywhere, after Tools/install_local.sh)
#
# The exact command is:  auval -strict -v aumu Jung NYsy
# Never use `auval -a`: it opens every AU on the system and is slow.

set -uo pipefail

source "$(dirname "$0")/paths.sh"
REPORT="$JUNG_BUILD/auval-report.txt"
jung_guard_temp "$REPORT" "the auval report"

auval -strict -v aumu Jung NYsy > "$REPORT" 2>&1
status=$?
grep -E "AU VALIDATION (SUCCEEDED|FAILED)|WARNING|FAIL" "$REPORT" | sort | uniq -c
echo "Report: $REPORT (exit $status)"
exit $status
