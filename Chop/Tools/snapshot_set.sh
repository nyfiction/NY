#!/bin/bash
# Every snapshot mode of the built app into one folder (2.1.0: to compare the window before / after a change).
# Usage: Tools/snapshot_set.sh <out folder>      (a relative folder goes into the build folder)
# Demo content only: the factory presets, built into a scratch data folder, and copies of the test recordings.
set -uo pipefail
source "$(cd "$(dirname "$0")" && pwd)/paths.sh"
OUT="${1:?usage: snapshot_set.sh <out folder>}"
[[ "$OUT" == /* ]] || OUT="$BUILD/$OUT"
refuse_drive "$OUT" "the snapshots"
rm -rf "$OUT"
mkdir -p "$OUT/data" "$OUT/rec"
export CHOP_DATA_DIR="$OUT/data"
"$TOOL" factory-presets "$ROOT/Content/Factory Presets" "$OUT/data/Factory Presets" >/dev/null
VOICE="$OUT/data/Factory Presets/Nir Voice/Nir Voice Multi.wav"
BASS="$OUT/data/Factory Presets/Spector/Spector Multi.wav"
CHORDS=""   # the guitar chords test recording (a copy: snapshots may write a review beside it)
[[ -f "$ROOT/../Misc/Examples/Guitar Chords.wav" ]] && { cp "$ROOT/../Misc/Examples/Guitar Chords.wav" "$OUT/rec/chords.wav"; CHORDS="$OUT/rec/chords.wav"; }
BIN="$APP/Contents/MacOS/Chop"
shot () { perl -e 'alarm 90; exec @ARGV' "$BIN" "$@" > "$OUT/log-$(basename "$2" .png).txt" 2>&1 || echo "snapshot_set: $2 failed" >&2; }

shot --snapshot - "$OUT/empty.png"
shot --snapshot "$VOICE" "$OUT/main.png" 3 --fx "0.35,0,0.2,0" --play "60:0.05,64:0.45,67:0.8"
shot --snapshot "$BASS" "$OUT/bass.png" 2 --instrument bass --play "40:0.7"
shot --snapshot "$VOICE" "$OUT/env.png" 2 --envelope --fx "0.4,0.3,0.3,0.25,0.35" --play "60:0.3" --sheet
shot --snapshot "$VOICE" "$OUT/drums.png" 1 --instrument drums
shot --snapshot "$VOICE" "$OUT/about.png" --about
shot --snapshot "$VOICE" "$OUT/clear.png" --clear
cp "$VOICE" "$OUT/rec/voice.wav"
shot --snapshot "$OUT/rec/voice.wav" "$OUT/chosen.png" --chosen bass
[[ -n "$CHORDS" ]] && shot --snapshot "$CHORDS" "$OUT/chords.png" 4 --instrument chords --play "62:0.2,65:0.2,69:0.2"
[[ -n "$CHORDS" ]] && shot --progress-snapshot "$CHORDS" "$OUT/progress.png" 400
perl -e 'alarm 40; exec @ARGV' "$BIN" --preset-menu-check > "$OUT/preset-menu-check.txt" 2>&1 || echo "snapshot_set: the preset menu check failed" >&2
perl -e 'alarm 30; exec @ARGV' "$BIN" --record-panel "$OUT/record.png" --folder "$OUT/rec" > "$OUT/log-record.txt" 2>&1 \
    || echo "snapshot_set: the record panel snapshot failed (the microphone permission?)" >&2
ls "$OUT"/*.png | wc -l | xargs echo "snapshot_set: pictures:"
