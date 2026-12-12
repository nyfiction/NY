// Suggesting tone settings: from a measured profile and the settings it was measured with, new settings that bring each
// region into its target range, with a reason for each change, and the profile they are predicted to give.
//
// The owner's rules (2026-12-06):
//   - mud in the low mids             -> a LoMID cut
//   - too strong a sub or bass        -> a LOW cut (a shelf when it runs down to the lowest notes, a bell on a bump)
//   - too little presence or twang    -> a HiMID boost (what makes the bass's pitch clear)
//   - the filter cutoff when needed   -> raised if it is what hides the twang, lowered if the top is too strong
// Changes are kept to what is needed (a region within 1 dB of its range is left alone), cuts reach at most -9 dB and
// boosts +9 dB per band. A band already used for something else is only replaced with a note saying so.

#pragma once

#include "Eq.h"
#include "Profile.h"
#include "Targets.h"
#include <string>
#include <vector>

namespace tonecore
{
struct ToneSettings
{
    EqSettings eq;
    float cutoffHz = 20000.0f;   // the low-pass (>= 19999 = open: Jung bypasses it)
    float resonance = 0.0f;
};

// The response a change of settings makes at each band (after - before), dB.
std::array<double, numBands> responseChange (const ToneSettings& before, const ToneSettings& after, double sampleRate);

struct Suggestion
{
    ToneSettings before, after;
    std::vector<std::string> reasons;   // one per change, for people
    std::vector<std::string> notes;     // a band that was in use replaced, a limit reached
    Profile predicted;                  // the measured profile reshaped by the change
    std::vector<RegionCheck> checkBefore, checkAfter;
    bool changed = false;

    // Why each control changed (the first part of its reason; the values come from `after`), the bands replaced, the
    // target and kind it was made for: what explain() and refine() need.
    std::string whyLow, whyLoMid, whyHiMid, whyCutoff;
    std::vector<std::string> replaced;
    TargetSet target;
    Instrument instrument = Instrument::electricBass;
};

Suggestion suggest (const Profile& measured, const ToneSettings& current, Instrument, double sampleRate = 48000.0);
// Bands whose place (frequency, shape) must stay: only their gain may change (refine() uses it).
struct Locks { bool low = false, loMid = false, hiMid = false; };

// Against any target set (e.g. targetsAround a reference bass: "sound like this one"); the instrument gives the clarity rule.
Suggestion suggest (const Profile& measured, const ToneSettings& current, const TargetSet& target, Instrument,
                    double sampleRate = 48000.0, const Locks& locks = {});

// The reasons and notes from `before`, `after` and the whys (suggest() calls it; after changing `after` call it again).
void explain (Suggestion&);

// A second round: `measuredAfter` is the sound measured with `first.after` applied (a host that can play it again: the
// prediction can't know everything, e.g. a filter envelope that opens the cutoff on every note). Returns `first` with
// its settings refined from that measurement, the reasons kept.
Suggestion refine (const Suggestion& first, const Profile& measuredAfter, double sampleRate = 48000.0);

// "LoMID -4.5 dB at 250 Hz" etc.
std::string describeBand (const char* name, float gainDb, float hz, const char* shape = nullptr);
} // namespace tonecore
