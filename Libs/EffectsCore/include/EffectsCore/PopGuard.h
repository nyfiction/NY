// Pop Guard (EffectsCore 1.12.0, 2026-12-17; made for Eeq's Voice mode, the owner: "vocalists singing B and P sounds
// too close to the mic"): takes the thump out of a plosive and leaves the voice alone between them.
//
// A plosive is a blast of air on the microphone: a short (20-150 ms) burst of low sound that starts suddenly. Pop
// Guard listens for one and, only while it lasts, turns the low end down with a low shelf; between bursts the output
// is the input, bit for bit.
//
// Where the decision comes from (written for this library):
//  - fast envelopes of three bands, the channels heard together: the low part (fourth-order low-pass at Frequency),
//    what is under 60 Hz (no voice's note reaches there; a blast of air does) and the voice (300 Hz - 3 kHz, fourth
//    order at the bottom so a low voice's own fundamental stays out); slow ones of the first two (their recent level)
//    and the singer's loudest of late
//  - a blast of air: the part under 60 Hz jumps 9 dB over its recent level, is at least a quarter of the low part,
//    and within 60 ms is no further than 12 dB under the voice now (or 24 under the singer's loudest: a pop in a
//    pause); it is cut by the whole depth until that share falls under a tenth
//  - a booming B (the lips on the microphone): the low part jumps 9 dB and within 60 ms stands far over the voice
//    (more than the margin + 3 dB); it comes down to the margin over the voice
//  - either at most 150 ms; quieter than -50 dBFS is left alone. Amount narrows the margin (16 dB to 4) and deepens
//    the cut (6 dB to 30); 0 = off.
//  - the cut is two second-order low shelves (the cookbook's, slope 1: no bump) at Frequency, half the depth each,
//    re-designed every 16 samples (1 ms attack, 15 ms release); at 0 dB they are not run at all.
// No delay; nothing allocated in process(); every channel gets the same cut.
#pragma once

#include "EffectsCore/Effect.h"

namespace fx
{
// What Pop Guard is doing, for a meter and for an app that wants to know whether a recording has pops
class PopView
{
public:
    virtual ~PopView() = default;
    virtual float reductionDb() const = 0;   // how far the low part is turned down now (dB, >= 0)
    virtual int popsHeard() const = 0;       // bursts found since prepare() / reset() (Amount above 0)
};

// Found by name ("Pop Guard", listed by resonanceEffects(), kept out of the apps' menus); this makes one directly
std::unique_ptr<Effect> createPopGuard();

namespace pops
{
enum Param { amount, frequency, count };
}
} // namespace fx
