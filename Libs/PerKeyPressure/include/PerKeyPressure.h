// PerKeyPressure: per-key aftertouch for audio plug-ins (NY). Header-only, C++17 or later,
// no JUCE or other dependency, no allocation, real-time safe. See README.md first.
//
// Two building blocks:
//
//   perkey::KeyRouter       which held key a pressure message belongs to. Understands both kinds
//                           of per-key pressure keyboards send:
//                             - poly aftertouch (An note value): names the key itself
//                             - MPE (e.g. Arturia PolyBrute 12, ROLI Seaboard): every key on its own
//                               MIDI channel, its pressure as CHANNEL pressure (Dn value) there
//                           Rule: channel pressure on a channel with exactly ONE key held is that
//                           key's pressure; with several keys held (a plain keyboard, or a host
//                           that merged the channels) it is shared pressure. The key is the one
//                           STILL held (not the last one pressed).
//
//   perkey::PressureLevels  smoothed pressure -> level 0 / 1 / 2 with two thresholds and
//                           hysteresis. Smoothing is a closed-form one-pole of the song position
//                           (in samples), so it is identical at any host block size (offline
//                           bounce == realtime). Feed it per-key and/or shared pressure; it uses
//                           the max of what its Source selects.
//
// Version 1.0.0 (2026-11-24): extracted from Jung 0.37.1.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace perkey
{
inline constexpr const char* version = "1.0.0";

// ------------------------------------------------------------------------------------------------
class KeyRouter
{
public:
    // What a pressure message turned out to be.
    struct Event
    {
        enum class Kind { none, keyPressure, sharedPressure };
        Kind kind = Kind::none;
        int channel = 0;     // 1..16
        int note = -1;       // keyPressure only
        int value = 0;       // 0..127
    };

    // Channels are 1..16 (as juce::MidiMessage::getChannel() gives them); anything else is ignored.
    void noteOn (int channel, int note)
    {
        if (! valid (channel, note) || held[(size_t) channel][(size_t) note])
            return;   // a repeated note-on without its note-off counts once
        held[(size_t) channel][(size_t) note] = true;
        ++count[(size_t) channel];
    }

    // Also call it for a note-on with velocity 0 (a note-off by the MIDI spec).
    void noteOff (int channel, int note)
    {
        if (! valid (channel, note) || ! held[(size_t) channel][(size_t) note])
            return;
        held[(size_t) channel][(size_t) note] = false;
        --count[(size_t) channel];
    }

    // Poly aftertouch always names its key.
    Event polyPressure (int channel, int note, int value) const
    {
        Event e;
        if (valid (channel, note))
            e = { Event::Kind::keyPressure, channel, note, std::clamp (value, 0, 127) };
        return e;
    }

    // Channel pressure: the key's own pressure when exactly one key is held on that channel (MPE),
    // else shared pressure (several keys, or none).
    Event channelPressure (int channel, int value) const
    {
        Event e;
        if (channel < 1 || channel > 16)
            return e;
        e.channel = channel;
        e.value = std::clamp (value, 0, 127);
        if (count[(size_t) channel] == 1)
            for (int n = 0; n < 128; ++n)
                if (held[(size_t) channel][(size_t) n])
                {
                    e.kind = Event::Kind::keyPressure;
                    e.note = n;
                    return e;
                }
        e.kind = Event::Kind::sharedPressure;
        return e;
    }

    int keysHeldOn (int channel) const { return channel >= 1 && channel <= 16 ? count[(size_t) channel] : 0; }

    // prepareToPlay / transport reset: nothing held.
    void reset()
    {
        count.fill (0);
        for (auto& c : held)
            c.fill (false);
    }

private:
    static bool valid (int channel, int note) { return channel >= 1 && channel <= 16 && note >= 0 && note < 128; }

    std::array<std::array<bool, 128>, 17> held {};   // [channel 1..16][note]
    std::array<int, 17> count {};
};

// ------------------------------------------------------------------------------------------------
class PressureLevels
{
public:
    enum class Source { off = 0, channel, poly, both };   // channel = shared pressure, poly = per-key

    // tauSeconds: the smoothing time constant (60 ms suits a hand on a key).
    void prepare (double sampleRate, double tauSeconds = 0.06)
    {
        tauSamples = std::max (1.0, tauSeconds * sampleRate);
        reset();
    }

    // Everything back to 0 (transport stop).
    void reset()
    {
        s0 = target = 0.0f;
        t0 = 0;
        on1 = on2 = false;
        shared = 0.0f;
        perKey.fill (0.0f);
    }

    // Once per block is fine; a change re-aims the smoothing from song position `when`.
    void setSource (Source s, int64_t when)
    {
        if (s != source)
        {
            source = s;
            retarget (when);
        }
    }

    // Level 1 from threshold, level 2 from threshold2 (0..1). Level 2 wins if set below level 1.
    void setThreshold (float t)  { threshold = std::clamp (t, 0.05f, 0.95f); }
    void setThreshold2 (float t) { threshold2 = std::clamp (t, 0.05f, 0.99f); }
    void setHysteresis (float h) { hysteresis = std::clamp (h, 0.0f, 0.5f); }

    // Pressure events (0..1) at their song position in samples.
    void sharedPressure (float value, int64_t when) { shared = value; retarget (when); }
    void keyPressure (int note, float value, int64_t when)
    {
        perKey[(size_t) (note & 127)] = value;
        retarget (when);
    }
    void keyReleased (int note, int64_t when) { keyPressure (note, 0.0f, when); }

    // The smoothed pressure at song position `when` (a loop back in time holds it).
    float smoothedAt (int64_t when) const
    {
        const double dt = std::max (0.0, (double) (when - t0));
        return target + (s0 - target) * (float) std::exp (-dt / tauSamples);
    }

    // Updates and returns the level (0, 1, 2) at `when`. Call it where a change may take effect
    // (Jung: on every beat), so the result never depends on block sizes.
    int evaluate (int64_t when)
    {
        const float s = smoothedAt (when);
        on1 = on1 ? s >= threshold - hysteresis : s >= threshold;
        on2 = on2 ? s >= threshold2 - hysteresis : s >= threshold2;
        return getLevel();
    }

    int getLevel() const { return on2 ? 2 : on1 ? 1 : 0; }
    float currentTarget() const { return target; }

private:
    float input() const
    {
        const float k = *std::max_element (perKey.begin(), perKey.end());
        switch (source)
        {
            case Source::off:     return 0.0f;
            case Source::channel: return shared;
            case Source::poly:    return k;
            case Source::both:    return std::max (shared, k);
        }
        return 0.0f;
    }

    void retarget (int64_t when)
    {
        s0 = smoothedAt (when);
        t0 = when;
        target = input();
    }

    double tauSamples = 2880.0;
    Source source = Source::both;
    float threshold = 0.4f, threshold2 = 0.8f, hysteresis = 0.1f;
    bool on1 = false, on2 = false;
    float s0 = 0.0f, target = 0.0f, shared = 0.0f;
    int64_t t0 = 0;
    std::array<float, 128> perKey {};
};
} // namespace perkey
