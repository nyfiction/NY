// 1.12.0: a factory kit of eight recorded drums, one in each voice (Kits.h), arranged as several sounds in a voice (Sounds.h), the
// same in every kit: 1 kick, 2 snare + ghost notes + a pitched roll snare, 3 hi-hat closed / open / by foot, 4 ride, 6 tom (left) and
// floor tom (right); a break, tambourine or cowbell stays voice 8 itself; the others are free. The patterns keep their eight parts and
// play the same recordings. Done when the kit is loaded. A kit with a synth voice stays as it is (a sound is a recording), and so
// does one whose samples aren't all installed.

#pragma once

#include "Engine/ParamIds.h"
#include "Kits.h"
#include "Text.h"
#include <optional>

namespace jung
{
struct ArrangedKit
{
    std::vector<Sound> sounds;
    std::array<bool, numVoices> own {};      // the voice plays its own sample, as before
};

// What the ride gives back: it isn't cut by its next hit any more but fades under it, so a long wash adds up (measured, per kit)
inline float arrangedRideDb (std::string_view kitId)
{
    if (kitId == "jungle94-acoustic-shuffle") return -2.3f;
    if (kitId == "acoustic") return -2.1f;
    if (kitId == "jungle94-acoustic") return -2.3f;
    if (kitId == "acoustic-jazzstep") return -0.7f;
    if (kitId == "produce" || kitId == "pushy2") return -0.5f;
    return kitId.substr (0, 3) == "og-" ? -0.8f : 0.0f;
}

// samples: each voice's installed sample ("" = none); installed (id): whether the library has it
template <typename Installed>
std::optional<ArrangedKit> arrange (const Kit& kit, const std::array<std::string, numVoices>& samples, Installed&& installed)
{
    for (size_t v = 0; v < numVoices; ++v)
        if (kit.voices[v].sample == nullptr || samples[v].empty())
            return {};
    auto named = [&] (size_t v, const char* word) { return text::containsWord (text::afterLast (samples[v], '/'), word); };
    auto stem = [&] (size_t v, const char* drum) { return named (v, "Break") && text::endsWith (samples[v], std::string (" ") + drum); };   // a break split into its drums (an add-on pack's)

    ArrangedKit out;
    auto fromVoice = [&] (int v, const char* name, int home, SoundStops stops)
    {
        const auto d = defaultVoice (v);
        std::vector<std::pair<std::string, float>> params { { "level", d.levelDb }, { "pan", d.pan }, { "tune", d.tuneSemis }, { "sPitch", d.samplePitchSemis }, { "velSens", d.velSens },
            { "sHold", d.sampleHoldMs }, { "sDecay", d.sampleDecayMs }, { "sLpCut", d.sampleLpHz }, { "sLpRes", d.sampleLpRes }, { "sSlice", 1.0f } };
        for (const auto& [key, value] : kit.voices[(size_t) v].settings)
        {
            const std::string k = key;
            const auto at = std::find_if (params.begin(), params.end(), [&] (const auto& p) { return p.first == k; });
            if (at != params.end()) at->second = value; else params.push_back ({ k, value });
        }
        float slice = 1.0f;
        for (const auto& [k, value] : params)
            if (k == "sSlice") slice = value;
        auto s = soundFromVoice (samples[(size_t) v], home, params);
        s.part = v;
        s.name = name;
        s.stops = stops;
        s.slice = std::max (0, (int) std::lround (slice) - 1);
        return s;
    };
    auto add = [&] (Sound s) { out.sounds.push_back (std::move (s)); };
    // A break's stem holds its stretch of the whole break, other drums' last moments too: nothing but its own next slice ends it
    auto addStem = [&] (int v, const char* name, int home, const char* kind) { auto s = fromVoice (v, name, home, SoundStops::itself); s.kind = kind; add (s); };

    const bool snareStem = stem (1, "Snare"), cymbalStem = stem (2, "Hats") || stem (2, "Ride"), kickStem = stem (7, "Kick");
    if (kickStem)
    {
        add (fromVoice (0, "Kick", 0, SoundStops::itself));
        addStem (7, "Break kick", 0, "");
    }
    else
        out.own[0] = true;

    if (snareStem) addStem (1, "Break snare", 1, "snare");
    else add (fromVoice (1, "Snare", 1, SoundStops::drum));
    add (fromVoice (4, "Ghosts", 1, SoundStops::drum));
    if (named (5, "Snare"))   // a second snare, pitched, for the rolls
    {
        auto roll = fromVoice (5, "Roll snare", 1, SoundStops::drum);
        roll.kind = "roll";
        add (roll);
    }

    if (! cymbalStem) add (fromVoice (2, "Closed", 2, SoundStops::voice));
    else if (stem (2, "Hats")) addStem (2, "Break hats", 2, "hatClosed");
    {
        const auto hatStops = cymbalStem ? SoundStops::drum : SoundStops::voice;   // (beside a stem: only each other)
        auto open = fromVoice (3, "Open", 2, hatStops);
        if (const auto two = openAndFoot (open.sample); ! two[0].empty())
        {   // the pair's two recordings, each in a file of its own (Content/FactoryLibrary, savePair)
            auto foot = open;
            open.sample = two[0];
            foot.sample = two[1];
            if (! installed (open.sample) || ! installed (foot.sample))
                return {};
            foot.name = "By foot";
            foot.kind = "hatPedal";
            foot.from = 1;
            foot.above = 2.0f;   // only where a pattern asks for it
            add (open);
            add (foot);
        }
        else
            add (open);
    }

    auto ride = fromVoice (6, "Ride", 3, SoundStops::drum);
    ride.settings.levelDb += arrangedRideDb (kit.id);
    add (ride);
    if (stem (2, "Ride")) addStem (2, "Break ride", 3, "");

    if (! named (5, "Snare")) add (fromVoice (5, "Tom", 5, SoundStops::drum));
    if (named (7, "Tom")) add (fromVoice (7, "Floor tom", 5, SoundStops::drum));
    else if (! kickStem) out.own[7] = true;
    return out;
}
} // namespace jung
