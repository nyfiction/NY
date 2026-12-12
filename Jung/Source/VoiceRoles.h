// 0.108.0: the role of each drum voice, and the Multi-Output channel it goes to (the owner's order):
// 1 (Main) kicks, 2 snares (ghost, roll and clap too), 3 hi-hats, 4 ride / cymbals, 6 toms. Anything else (a whole
// break, tambourine, cowbell, shaker...) keeps its own output (voice n on output n). A sample voice's role comes from its
// sample's name ("<Instrument> <Type> <Character>", 0.47.0; a break stem ends with Kick / Snare / Hats / Ride); a synth
// voice's from its slot (the standard layout: 1 kick, 2 snare, 3-4 hats, 5 ghost snare, 6 tom, 7 ride, 8 other).
#pragma once
#include "Text.h"

namespace jung
{
enum class VoiceRole { kick, snare, hats, cymbal, tom, other };

inline VoiceRole slotRole (int voice)
{
    static constexpr VoiceRole roles[] { VoiceRole::kick, VoiceRole::snare, VoiceRole::hats, VoiceRole::hats,
                                         VoiceRole::snare, VoiceRole::tom, VoiceRole::cymbal, VoiceRole::other };
    return voice >= 0 && voice < 8 ? roles[voice] : VoiceRole::other;
}

// sampleId empty = a synth voice
inline VoiceRole voiceRole (int voice, const std::string& sampleId)
{
    if (sampleId.empty())
        return slotRole (voice);
    const auto name = text::afterLast (sampleId, '/');
    auto has = [&name] (const char* word) { return text::containsWord (name, word); };
    if (has ("Break"))
    {
        if (text::endsWith (name, " Kick")) return VoiceRole::kick;
        if (text::endsWith (name, " Snare")) return VoiceRole::snare;
        if (text::endsWith (name, " Hats") || has ("Hihat")) return VoiceRole::hats;
        if (text::endsWith (name, " Ride")) return VoiceRole::cymbal;
        return VoiceRole::other;
    }
    if (has ("Kick") || has ("808")) return VoiceRole::kick;
    if (has ("Snare") || has ("Rim") || has ("Clap")) return VoiceRole::snare;
    if (has ("Hihat") || has ("Hat")) return VoiceRole::hats;
    if (has ("Ride") || has ("Crash") || has ("Cymbal") || has ("China") || has ("Splash")) return VoiceRole::cymbal;
    if (has ("Tom") || has ("Conga")) return VoiceRole::tom;
    return text::startsWith (sampleId, "user:") ? slotRole (voice) : VoiceRole::other;
}

// the output (0 = Main, 1 = Out 2, ...) for a role; other = the voice's own
inline int roleOutput (VoiceRole role, int voice)
{
    switch (role)
    {
        case VoiceRole::kick:   return 0;
        case VoiceRole::snare:  return 1;
        case VoiceRole::hats:   return 2;
        case VoiceRole::cymbal: return 3;
        case VoiceRole::tom:    return 5;
        case VoiceRole::other:  break;
    }
    return voice;
}
} // namespace jung
