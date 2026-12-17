// Resonance EQ (EffectsCore 1.11.0, 2026-12-16; made for Eeq, the owner's resonance-taming plug-in): eight narrow
// bands for ringing, whistling, boxiness and muddy resonances; each cuts or boosts (its "cut", -24 .. +24 dB, 0 in
// the middle: the owner, 2026-12-16), though what they are for is cutting. Each band is Static (always cuts) or Dynamic
// (cuts only while its frequency stands out of the sound around it), so a snare's ring or a booming note is tamed
// when it sounds and left alone otherwise. Listen plays one band alone (narrow), the "hear it" step of EQ sweeping.
//
// Found by name like every effect ("Resonance EQ"), listed by resonanceEffects() and kept out of builtInEffects()
// (the apps' menus). It also derives from BandView (each band's cut as set, for drawing) and ResonanceView (what each
// band cuts now, and how far its frequency stands out: for a live curve and meters). No delay; nothing allocates while
// the sound plays.
//
// Where the sound comes from (written for this library):
//  - each band is a bell (the usual analog second-order prototype) made digital with the matched design Channel EQ
//    uses (src/Matched.h: poles mapped exactly), but with the third matched point at the band's own frequency, in
//    closed form, so the depth at the centre is exact and a band can be re-designed every 16 samples while it moves;
//    a cut is the inverse of the boost by as much. Double precision: a Q of 40 at 30 Hz stays exact.
//  - the dynamic detector compares the power of a narrow band-pass (the band's own Q) with the power of the sound
//    around it: a wide band-pass (about an octave) at the same frequency, less the narrow one. For an evenly spread
//    sound that ratio follows from the two bandwidths alone; how far above it the narrow band is, in dB, is how far
//    the frequency stands out (a pure tone in noise: 20-40 dB; noise: 0). The cut grows from nothing
//    at Threshold to all of it 6 dB above, with attack and release.
#pragma once

#include "EffectsCore/Effect.h"

namespace fx
{
const std::vector<EffectInfo>& resonanceEffects();
std::unique_ptr<Effect> createResonanceEffect (const std::string& name);   // nullptr: not one of them

class ResonanceView
{
public:
    virtual ~ResonanceView() = default;
    static constexpr int bands = 12;   // (2026-12-16, the owner: 12, was 8: a snare used all 8)
    virtual float cutNowDb (int band) const = 0;       // what the band cuts (< 0) or boosts (> 0) at this moment
    virtual float standOutDb (int band) const = 0;     // how far its frequency stands out now (dB; dynamic bands)
    // the whole response as it is at this moment (dynamic bands at their cut now), for a live curve
    virtual double liveMagnitudeAt (double freq, double rate) const = 0;
};

// Parameter indices of Resonance EQ, for an app that sets them by number (names are what presets store):
// band k (0..11) has its six at bandParam (k, ...); the global ones follow the bands
namespace resonance
{
enum BandParam { on, frequency, cut, q, mode, threshold, perBand };
constexpr int bandParam (int band, BandParam p) { return band * perBand + p; }
enum Global { depth = ResonanceView::bands * perBand, attack, release, listen, output, count };
}
} // namespace fx
