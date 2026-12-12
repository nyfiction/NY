// The ready-made envelopes of the General instrument's Envelope (0.25.0, the owner: "several ready-made ADSR envelopes
// ... NOT plugin-presets, their position is similar to what drum kits are in Jung"): picking one sets the four sliders;
// moving a slider afterwards makes it "Custom". Times in seconds, sustain 0..1.

#pragma once

namespace sc
{
struct EnvelopeKit
{
    const char* name;
    float attack, decay, sustain, release;
    const char* about;
};

inline constexpr EnvelopeKit envelopeKits[] {
    { "Soft",    0.080f, 0.30f, 0.85f, 0.40f, "a gentle start, a little settling, a short tail" },
    { "Pluck",   0.003f, 0.40f, 0.00f, 0.20f, "a quick hit that dies away" },
    { "Pad",     0.600f, 1.00f, 0.80f, 1.50f, "slow in, slow out" },
    { "Swell",   1.500f, 0.20f, 1.00f, 1.00f, "grows for a second and a half" },
    { "Strings", 0.250f, 0.40f, 0.90f, 0.60f, "a bowed start and tail" },
    { "Organ",   0.005f, 0.02f, 1.00f, 0.03f, "on and off, nothing in between" },
    { "Breath",  0.350f, 0.80f, 0.60f, 0.90f, "a breathy rise that eases back" },
    { "Fading",  0.010f, 1.80f, 0.25f, 0.50f, "starts full, fades under the held key" },
};
inline constexpr int envelopeKitCount = (int) (sizeof (envelopeKits) / sizeof (envelopeKits[0]));   // then "Custom"
} // namespace sc
