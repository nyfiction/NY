// What a good sound measures, per instrument: for each region of the spectrum (a group of third-octave bands) the range
// its level should fall in, relative to the whole sound (Profile::regionDb). Basses only so far, in three kinds (an
// upright is far brighter than a flatwound electric, and both are right); the code around them asks for an Instrument,
// so other kinds can be added later.
//
// The ranges come from basses the owner approved by ear, measured as Jung plays them (see Targets.cpp for each
// number's source). They are a guide, not a law: the owner's ears decide. A synth bass (a sine sub, a Reese) has no
// target: its sound is designed, not recorded.

#pragma once

#include "Profile.h"
#include <string>
#include <vector>

namespace tonecore
{
enum class Instrument { electricBass, fretlessBass, uprightBass };

const char* instrumentName (Instrument);                 // "Electric bass"
Instrument guessInstrument (const std::string& name);    // from a file or sample name: "Fretless", "Upright"... else electric
inline constexpr Instrument allInstruments[] { Instrument::electricBass, Instrument::fretlessBass, Instrument::uprightBass };

enum class RegionId { sub, bass, mud, lowMid, presence, twang, top };

struct Region
{
    RegionId id;
    const char* name;        // for people: "mud (low mids)"
    double lowHz, highHz;    // band centres in [lowHz, highHz)
    double minDb, maxDb;     // the target range, relative to the whole sound
};

// A target: the regions' ranges, and the shape a good sound has band by band (relative to the whole: used to find
// which band in a region stands out, and drawn by ToneDoctor).
struct TargetSet
{
    std::vector<Region> regions;
    std::array<double, numBands> shape {};
    const Region& region (RegionId) const;
};

const TargetSet& targets (Instrument);
const Region& region (Instrument, RegionId);

// A target set centred on a reference sound: each region of `reference` +- halfWidthDb, its shape the reference's
// ("sound like this one").
TargetSet targetsAround (const Profile& reference, Instrument, double halfWidthDb = 1.5);

// Pitch clarity (harmonics 2..6 against the fundamental, Profile::clarityDb): below this the pitch is hard to hear.
double clarityMinDb (Instrument);

enum class Status { low, ok, high };
struct RegionCheck
{
    RegionId id;
    std::string name;
    double db = 0.0, minDb = 0.0, maxDb = 0.0;
    Status status = Status::ok;
    double offBy = 0.0;   // dB outside the range (+ above max, - below min), 0 inside
};
std::vector<RegionCheck> check (const Profile&, Instrument);
std::vector<RegionCheck> check (const Profile&, const TargetSet&);
} // namespace tonecore
