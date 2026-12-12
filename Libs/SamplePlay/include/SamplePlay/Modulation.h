// Jung's modulation matrix (copied from Jung 0.100.0's Engine/VoiceSettings.h and ModMatrix.h, unchanged in what it
// computes): four slots, each a SOURCE (LFO, the hit's envelope, velocity, random, aftertouch) times an amount into a
// DESTINATION (pitch, cutoff, level, pan, decay, start). The drum instrument uses pitch (every 32 samples of song
// position), decay and start (when a hit starts); cutoff, level and pan are processing: it hands them to the caller at
// each control tick (DrumInstrument::TickListener). No JUCE.

#pragma once

#include "BassSample.h"   // LfoShape, mod::lfoValue, mod::hashToBipolar, dsp::
#include <array>

namespace sampleplay
{
inline constexpr int numModSlots = 4;
enum class ModSource { off = 0, lfo, envelope, velocity, random, aftertouch };
enum class ModDest   { pitch = 0, cutoff, level, pan, decay, start };

struct ModSlot
{
    ModSource source = ModSource::off;
    ModDest dest = ModDest::pitch;
    float amount = 0.0f;   // -1..1
};

inline constexpr float sampleHoldInfinite = 9999.0f;   // a sample hit's hold this long or more: play to the slice's end

namespace mod
{
    inline float randomForHit (int voice, int64_t hitSample)
    {
        return hashToBipolar ((uint64_t) hitSample * 31ull + (uint64_t) voice * 0x51ED27Full);
    }

    // Envelope value `age` samples after the hit: linear attack, then decay to -60 dB.
    inline float envelopeValue (int64_t age, float attackMs, float decayMs, double sampleRate)
    {
        const double a = attackMs * 0.001 * sampleRate;
        if ((double) age < a)
            return (float) ((double) age / a);
        const double d = std::max (1.0, decayMs * 0.001 * sampleRate);
        return (float) std::pow (0.001, ((double) age - a) / d);
    }

    struct Values   // the sum of all slots per destination (before scaling)
    {
        float pitch = 0, cutoff = 0, level = 0, pan = 0, decay = 0, start = 0;
    };

    struct Sources
    {
        float lfo = 0, envelope = 0, velocity = 0, random = 0, aftertouch = 0;

        float get (ModSource s) const
        {
            switch (s)
            {
                case ModSource::lfo:        return lfo;
                case ModSource::envelope:   return envelope;
                case ModSource::velocity:   return velocity;
                case ModSource::random:     return random;
                case ModSource::aftertouch: return aftertouch;
                case ModSource::off:        break;
            }
            return 0.0f;
        }
    };

    inline Values evaluate (const std::array<ModSlot, numModSlots>& mods, const Sources& src)
    {
        Values v;
        for (const auto& slot : mods)
        {
            if (slot.source == ModSource::off || ! (slot.amount < 0.0f || slot.amount > 0.0f))   // (amount == 0)
                continue;
            const float x = slot.amount * src.get (slot.source);
            switch (slot.dest)
            {
                case ModDest::pitch:  v.pitch += x; break;
                case ModDest::cutoff: v.cutoff += x; break;
                case ModDest::level:  v.level += x; break;
                case ModDest::pan:    v.pan += x; break;
                case ModDest::decay:  v.decay += x; break;
                case ModDest::start:  v.start += x; break;
            }
        }
        return v;
    }

    inline bool uses (const std::array<ModSlot, numModSlots>& mods, ModSource source)
    {
        for (const auto& slot : mods)
            if (slot.source == source && (slot.amount < 0.0f || slot.amount > 0.0f))
                return true;
        return false;
    }
}
} // namespace sampleplay
