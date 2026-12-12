// The effects (0.48.0, the owner: "a small effects panel ... reverb level (one that's good for guitars),
// overdrive/distortion level, chorus level" + Delay; one knob each, one set for every instrument; 0.48.1: Drive's Tone).
//
// Since 1.1.0 the sound itself comes from the shared library EffectsCore (DEV/Libs/EffectsCore, plain C++): its Guitar
// Drive (Amount, Tone), Guitar Chorus, Guitar Delay and Plate Reverb are Chop's own effects, moved there. This class keeps
// Chop's side as it was: a knob per effect (0..1, 0 = off), Tone (0 dark .. 0.5 its own voicing .. 1 bright), the
// chain's order Drive -> Chorus -> Delay -> Reverb, and "all at 0 = the sound untouched" (each effect fades out and
// stops on its own, so a buffer with nothing on comes back bit for bit). No allocation while playing.
#pragma once

#include <algorithm>
#include <array>
#include <memory>

namespace fx { class Effect; }

namespace sc
{
class Effects
{
public:
    enum Which { reverb, drive, chorus, delay, count };
    static constexpr double tailSeconds = 6.0;   // the longest a delay / reverb tail rings (for the host)

    Effects();
    ~Effects();
    void prepare (double rate, int maxBlock = 4096);
    void reset();                                 // silence: every tail dropped
    void setAmount (int which, float amount) { target[(size_t) which] = std::clamp (amount, 0.0f, 1.0f); }
    void setTone (float t) { toneTarget = std::clamp (t, 0.0f, 1.0f); }
    float amount (int which) const { return target[(size_t) which]; }
    // in place; numChannels 1 (mono) or 2
    void process (float* const* channels, int numChannels, int numFrames);

private:
    std::array<float, count> target {};
    float toneTarget = 0.5f;
    std::array<std::unique_ptr<fx::Effect>, count> units;   // by Which
};
} // namespace sc
