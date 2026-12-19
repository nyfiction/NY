// What BASS, TONE or one knob of theirs does to the sound now, as a curve: dB at each frequency, the sound as it is
// against the same sound with that off. SPECTRUM draws the two sections always, and lights the part of the knob in hand
// (the owner, 2026-12-19). It is the sound's own arithmetic,
// not a picture of it: Deep Bass's decision for the note (fx::deep::liftsFor) and the EQs' own curves. (Each
// knob's own work: MUD and HIGHS come before BASS, whose SMOOTH then evens out a part of theirs.)
#pragma once

#include "Chain.h"
#include <array>
#include <string>
#include <vector>

namespace deep
{
// The note now, or the last one (hz 0: none heard yet), as Deep Bass reports it
struct NoteNow
{
    float hz = 0;
    std::array<double, 12> levelsDb {};   // its partials in the input
    float balanceDb = 0;                  // Smooth's shelf
};

class KnobEffect
{
public:
    KnobEffect();
    // path: the parameter ("Bass/Sub"), or the whole section ("Bass", "Tone"). evenDb: the gain Even notes applies now, its make-up included
    void curve (const std::string& path, const Settings&, const NoteNow&, float evenDb, double rate,
                const std::vector<float>& hz, std::vector<float>& db);

private:
    Chain with, without;   // never played: only asked for their EQs' curves
};
} // namespace deep
