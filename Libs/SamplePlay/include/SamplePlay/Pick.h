// Which zone a note plays ("note decision"). Each instrument has its own rule; they share the turn hash.

#pragma once

#include "BassSample.h"
#include "Zones.h"
#include <cstdint>

namespace sampleplay
{
// Among `count` equal candidates, the one whose turn it is: a hash of `when` (64 apart = the next in turn). Jung's.
inline int turnIndex (int64_t when, int count)
{
    return (int) (((uint64_t) (when / 64) * 0x9E3779B97F4A7C15ull >> 40) % (uint64_t) (count > 0 ? count : 1));
}

namespace pick
{
    // Sample Cutter's (the general instrument): the nearest zone tagged `tag` (its kind; chords and single notes never
    // mix, as they are different kinds), pitch-shifted; equal ones in turn. -1 = missing: none within missingSemitones.
    constexpr float missingSemitones = 24.0f;
    int byKind (const ZoneSetView&, float note, int tag, int64_t when);
    // 1.18.0: the nearest zone of any kind (equal ones in turn; none within two octaves: -1)
    int anyKind (const ZoneSetView&, float note, int64_t when);

    // Jung's bass voice's (BassVoice::pickZone, Jung 0.100.0, copied unchanged; the bass instrument's rule): the
    // nearest root; a sustained note (a beat or more) prefers the held takes (tag 1), a short one the short takes, if
    // that zone is at most `reach` semitones farther than the nearest of any kind (the sample's articulationReach, else
    // 2); with kinds (zone scheme 2) ordinary notes play only long / short / vibrato zones, and a note may ask for a
    // special kind (fall, rise, slide, harmonic, chord; a chord of an interval) which plays the nearest zone of that
    // kind if the sample has one; equal ones in turn (turnIndex of `when`, the note's song position).
    constexpr float maxExtraShift = 2.0f;
    constexpr int maxZones = 256;
    int jungBass (const BassSample&, float note, bool sustained, int64_t when, int kind = zonekind::none, int chordInterval = 0);
}
} // namespace sampleplay
