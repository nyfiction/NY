#!/bin/bash
# Runs Apple's Audio Unit validator on the INSTALLED Jung and JungBass and saves the reports in the build folder
# (~/Library/Caches/NY Builds/Jung/auval-report.txt, auval-report-jungbass.txt: nothing temporary goes into Google Drive).
#
#   Tools/validate.sh             (run from anywhere, after Tools/install_local.sh)
#
# The exact command is:  auval -strict -v aumu Jung NYsy
# Never use `auval -a`: it opens every AU on the system and is slow.

set -uo pipefail

source "$(dirname "$0")/paths.sh"
REPORT="$JUNG_BUILD/auval-report.txt"
jung_guard_temp "$REPORT" "the auval report"

BASS_REPORT="$JUNG_BUILD/auval-report-jungbass.txt"
auval -strict -v aumu JnBs NYsy > "$BASS_REPORT" 2>&1 &   # (side by side)
BASS=$!
auval -strict -v aumu Jung NYsy > "$REPORT" 2>&1
status=$?
wait $BASS || status=$?
for r in "$REPORT" "$BASS_REPORT"; do
    grep -E "AU VALIDATION (SUCCEEDED|FAILED)|WARNING|FAIL" "$r" | sort | uniq -c
    echo "Report: $r"
done
exit $status
