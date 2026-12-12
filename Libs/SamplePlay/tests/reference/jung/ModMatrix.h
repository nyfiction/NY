// The per-voice mod matrix: sources, how a value at each destination is scaled, and the
// timeline the voices use for anything time-based.
//
// Destinations and their full-scale range (amount 1, source value 1):
//   Pitch  +-24 semitones          continuous
//   Cutoff +-5 octaves             continuous
//   Level  gain x (1 + v), 0..2    continuous
//   Pan    +-1 (added)             continuous
//   Decay  time x 2^(3v), /8..x8   when the hit starts (synth tone + noise decay, sample decay)
//   Start  +v of the region        when the hit starts (sample mode)
//
// Determinism (identical realtime playback and offline bounce): every time-based source is a
// closed-form function of the song position in samples (the "timeline"), never of how many
// blocks the host sent:
//   - free LFO   : phase from the timeline (Hz) or from the song position in quarter notes (sync)
//   - retrig LFO : phase from the time since the hit
//   - envelope   : from the time since the hit
//   - random     : a hash of (voice, timeline sample of the hit)
//   - S&H        : a hash of (voice, LFO cycle number)

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "VoiceSettings.h"

namespace jung
{
// Song position at the start of a render segment. When the host transport is stopped, the
// processor supplies its own running position instead.
struct Timeline
{
    int64_t sample = 0;      // song position in samples
    double ppq = 0.0;        // song position in quarter notes
    double bpm = 120.0;
    double sampleRate = 48000.0;
};

namespace mod
{
    inline constexpr int controlInterval = 32;   // samples between control-rate updates

    // splitmix64: a well-mixed hash. Returns a value in [-1, 1).
    inline float hashToBipolar (uint64_t x)
    {
        x += 0x9E3779B97F4A7C15ull;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
        x ^= x >> 31;
        return (float) ((double) (x >> 11) * (2.0 / 9007199254740992.0) - 1.0);
    }

    inline float randomForHit (int voice, int64_t hitSample)
    {
        return hashToBipolar ((uint64_t) hitSample * 31ull + (uint64_t) voice * 0x51ED27Full);
    }

    // phase in cycles (any real number) -> -1..1
    inline float lfoValue (LfoShape shape, double phase, int voice)
    {
        const double cycle = std::floor (phase);
        const float p = (float) (phase - cycle);   // 0..1
        switch (shape)
        {
            case LfoShape::sine:       return std::sin (6.28318530718f * p);
            case LfoShape::triangle:   return p < 0.25f ? 4.0f * p : p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f;
            case LfoShape::saw:        return 1.0f - 2.0f * p;   // falling
            case LfoShape::square:     return p < 0.5f ? 1.0f : -1.0f;
            case LfoShape::sampleHold: return hashToBipolar ((uint64_t) (int64_t) cycle * 977ull + (uint64_t) voice * 0x2545Full + 7ull);
        }
        return 0.0f;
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

    inline Values evaluate (const VoiceSettings& s, const Sources& src)
    {
        Values v;
        for (const auto& slot : s.mods)
        {
            if (slot.source == ModSource::off || slot.amount == 0.0f)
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

    inline bool uses (const VoiceSettings& s, ModSource source)
    {
        for (const auto& slot : s.mods)
            if (slot.source == source && slot.amount != 0.0f)
                return true;
        return false;
    }
} // namespace mod
} // namespace jung
