// Loop points for playing a take in a loop (from Sample Cutter 0.13.0, the owner: "playing the sample in a loop, but in
// a smart way, cross-fading the loop's end with its beginning to achieve smooth playback").
//
// Per zone (frames from the zone's start):
//   start  after the attack (the envelope's peak + 100 ms, at least 3 periods): the pluck plays once, not every turn
//   end    the last point the note (its envelope smoothed over 100 ms) is still within 12 dB of its level at `start`,
//          then searched back 2 periods for where the waveform best matches the waveform before `start`, compared over
//          the whole fade, so the seam joins in phase
//   fade   the crossfade before the end (up to 250 ms, at most 30 % of the loop; `start` moves later if needed so the
//          fade fits before it): the end fades into the same stretch before `start`, then playback jumps to `start`
//          (continuous); its shape follows `match` (LoopPoints::fadeGains), so the loudness stays steady
//   gain   while looping, the level is held where the loop starts: a gain curve (10 ms steps, from the smoothed
//          envelope, at most +12 dB) evens out the decay, so the seam doesn't jump back up in level
// A zone too short for that loops (almost) whole; one under ~60 ms doesn't loop (valid() false: it plays once).
//
// period: the zone's period in frames (tuned to its root; a chord: the period of its common series).

#pragma once

#include "Zones.h"

namespace sampleplay
{
double zonePeriod (const ZoneSetView&, int zone);

// 1.15.0: how loops are chosen (the defaults: as above, for single notes). A take that DECAYS (a strummed chord: Chop's
// Chords) loops better later and longer, with long crossfades: its first second changes fast (brightness, the strings'
// beating), and a short loop there brings that moment back at every turn, a "bump".
struct LoopOptions
{
    double startAfter = 0.05;                     // s after the attack settles (`steady`) that the loop may start
    double rangeDb = 12.0;                        // the loop ends where the note has fallen this far from its start
    double fades[3] { 0.25, 0.15, 0.08 };         // s: the crossfades tried, longest first
    double fadeShare = 0.3;                       // a fade is at most this share of the loop
    double maxGainDb = 12.0;                      // the gain curve holding the level: at most this much
    // 1.16.0: a take whose pitch spreads 50 c+ is looped as a wide vibrato (whole cycles, crossfades of 150 ms and less).
    // A chord's pitch reading is a tangle of its notes and looks like one: off for chords, so their long fades stand.
    bool vibratoLoops = true;
};
LoopPoints findLoop (const ZoneSetView&, int zone, const LoopOptions& = {});
} // namespace sampleplay
