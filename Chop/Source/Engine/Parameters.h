// Chop's host parameters (one table; the plug-in shell builds its host parameters from it).
//
// The order is the hosts' numbering and never changes; ids are what songs, automation and presets store (0.16.0 on:
// "instrument", "kind" ...). New parameters go at the end. Every value is "plain" (dB, seconds, an index...); a host
// sees it normalised 0..1 by `toNormal` - for a curved range (skew under 1: more room for small values) the
// normalised value is ((plain - min) / (max - min)) ^ skew, as Chop's songs have stored it since 0.16.0.

#pragma once

#include "../Play/Effects.h"
#include "../Play/EnvelopeKits.h"
#include <SampleCore/Analyser.h>
#include <cmath>
#include <string>
#include <vector>

namespace sc::params
{
enum Id
{
    instrument, kind, pitch, loop, poly, octaveUp, volume, limiter,
    envOn, envAttack, envDecay, envSustain, envRelease, envKit,
    fxReverb, fxDrive, fxChorus, fxDelay, fxTone,
    count
};

struct Info
{
    enum Kind { choice, toggle, number };
    const char* id;
    const char* name;
    Kind kind;
    float min = 0, max = 1, def = 0;
    float skew = 1;                    // number: the curve (1 = straight)
    std::vector<std::string> choices;  // choice: the items (the value is the index)
    const char* unit = "";             // number: "dB", "%" (shown 0..100), "" (seconds or a plain number)
    bool percent = false;              // shown as a whole percentage of 0..1

    float toNormal (float plain) const
    {
        if (kind == choice) return choices.size() > 1 ? std::clamp (plain, 0.0f, (float) (choices.size() - 1)) / (float) (choices.size() - 1) : 0.0f;
        if (kind == toggle) return plain >= 0.5f ? 1.0f : 0.0f;
        const float p = std::clamp ((plain - min) / (max - min), 0.0f, 1.0f);
        return skew == 1.0f ? p : std::pow (p, skew);
    }
    float fromNormal (float normal) const
    {
        normal = std::clamp (normal, 0.0f, 1.0f);
        if (kind == choice) return std::round (normal * (float) std::max<size_t> (1, choices.size() - 1));
        if (kind == toggle) return normal >= 0.5f ? 1.0f : 0.0f;
        const float p = skew == 1.0f ? normal : std::exp (std::log (normal) / skew);
        return min + (max - min) * p;
    }
};

// Dynamic (Play's last item) follows the kinds: Processor::dynamicPlay
inline constexpr int dynamicPlay = 8;

inline const std::vector<Info>& table()
{
    static const std::vector<Info> t = []
    {
        std::vector<std::string> kinds;
        for (const auto* k : samplecore::allKinds)
        {
            std::string s (k);
            s[0] = (char) std::toupper ((unsigned char) s[0]);
            kinds.push_back (s);
        }
        kinds.push_back ("Dynamic");
        std::vector<std::string> kits;
        for (const auto& k : envelopeKits)
            kits.push_back (k.name);
        kits.push_back ("Custom");
        const auto& first = envelopeKits[0];
        std::vector<Info> v;
        v.push_back ({ "instrument", "Instrument", Info::choice, 0, 3, 0, 1, { "General", "Bass", "Drums", "Chords" } });   // 0.37.0: Chords
        v.push_back ({ "kind", "Play", Info::choice, 0, (float) kinds.size() - 1, (float) dynamicPlay, 1, kinds });
        v.push_back ({ "pitch", "Pitch", Info::choice, 0, 1, 1, 1, { "Speed", "Keep length" } });   // 0.22.0: Keep length
        v.push_back ({ "loop", "Loop", Info::toggle, 0, 1, 1 });                                     // and Loop (the owner)
        v.push_back ({ "poly", "Voices", Info::choice, 0, 1, 1, 1, { "Monophonic", "Polyphonic" } });
        v.push_back ({ "octaveUp", "Keys an octave above", Info::toggle, 0, 1, 1 });
        // 0.34.0 (the owner): Volume (top = 0 dB, never louder) and a brickwall Limiter at that level (off by default)
        v.push_back ({ "volume", "Volume", Info::number, -60, 0, 0, 2.5f, {}, "dB" });
        v.push_back ({ "limiter", "Limiter", Info::toggle, 0, 1, 0 });
        // 0.25.0: the Envelope (General with Loop): off by default; A D S R start as the first kit's
        v.push_back ({ "envOn", "Envelope", Info::toggle, 0, 1, 0 });
        v.push_back ({ "envAttack", "Envelope attack", Info::number, 0.001f, 5.0f, first.attack, 0.3f });
        v.push_back ({ "envDecay", "Envelope decay", Info::number, 0.005f, 5.0f, first.decay, 0.3f });
        v.push_back ({ "envSustain", "Envelope sustain", Info::number, 0.0f, 1.0f, first.sustain, 1 });
        v.push_back ({ "envRelease", "Envelope release", Info::number, 0.005f, 8.0f, first.release, 0.3f });
        v.push_back ({ "envKit", "Envelope kit", Info::choice, 0, (float) kits.size() - 1, 0, 1, kits });
        // 0.48.0 (the owner): the effects, one knob each (0 = off, the default), one set for every instrument; added last
        // so songs and automation made before keep their parameters' places
        v.push_back ({ "fxReverb", "Reverb", Info::number, 0, 1, 0, 1, {}, "%", true });
        v.push_back ({ "fxDrive", "Drive", Info::number, 0, 1, 0, 1, {}, "%", true });
        v.push_back ({ "fxChorus", "Chorus", Info::number, 0, 1, 0, 1, {}, "%", true });
        v.push_back ({ "fxDelay", "Delay", Info::number, 0, 1, 0, 1, {}, "%", true });
        // 0.48.1 (the owner: tame the drive's highs): Drive's Tone, 0 dark .. 50 % its own voicing (the default) .. bright
        v.push_back ({ "fxTone", "Drive tone", Info::number, 0, 1, 0.5f, 1, {}, "%", true });
        return v;
    }();
    return t;
}

inline const Info& info (Id p) { return table()[(size_t) p]; }

// The effects' parameters by Effects::Which (reverb, drive, chorus, delay)
inline Id effect (int which) { static const Id ids[Effects::count] { fxReverb, fxDrive, fxChorus, fxDelay }; return ids[which]; }
} // namespace sc::params
