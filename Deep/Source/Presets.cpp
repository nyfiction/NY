#include "Presets.h"

namespace deep
{
const std::vector<std::string>& presetCategoryNames()
{
    static const std::vector<std::string> names { "GUITAR", "NATURAL", "DEEP", "CLEAR", "OCTAVE", "FIX" };
    return names;
}

const std::vector<Preset>& factoryPresets()
{
    using C = PresetCategory;
    static const std::vector<Preset> list {
        { "Init", C::none, "the starting point for bass guitar: fuller lows, even notes", bassStart() },
        // bass guitar: a string has no octaver's buzz to take away, so Smooth is off and the top left open
        { "Guitar - Fuller Lows", C::guitar, "lifts weak low notes, leaves the string sound as it is",
          { .sub = 67, .boom = 50, .harmonics = 0, .smooth = 0, .lowCut = 30, .mud = 0, .highs = 0, .even = 25, .output = 0.8f } },
        { "Guitar - Even & Tight", C::guitar, "every note alike, the lows short, the boxy range down",
          { .sub = 60, .boom = 85, .harmonics = 20, .smooth = 0, .lowCut = 38, .mud = -2, .highs = 0, .even = 70, .output = -1.2f } },
        { "Guitar - Forward", C::guitar, "more harmonics and mids: the line steps out of the mix",
          { .sub = 55, .boom = 75, .harmonics = 70, .smooth = 0, .tone = 2, .mud = 0, .highs = 1, .even = 50, .output = -0.1f } },
        { "Natural - Gentle", C::natural, "a light touch: the bass keeps its character",
          { .sub = 56, .boom = 60, .harmonics = 25, .smooth = 35, .mud = -1, .highs = -3, .even = 30, .output = 0.9f } },
        { "Natural - Walking", C::natural, "jazz: warm, every note clear, moderately evened",
          { .sub = 60, .boom = 70, .harmonics = 50, .smooth = 50, .mud = -2, .highs = -4, .even = 40, .output = 0.5f } },
        // (0.9.2: Init until then; a song that kept "Init" with these settings shows this one)
        { "Natural - Sung Start", C::natural, "Deep's first starting point, for sung bass: fuller, smoother", {} },
        { "Deep - Round", C::deep, "more low end, darker on top",
          { .sub = 80, .boom = 55, .harmonics = 25, .smooth = 70, .tone = -3, .highs = -9, .even = 60, .output = -1.3f } },
        { "Deep - Smoothest", C::deep, "as little buzz in the mids as can be",
          { .harmonics = 50, .smooth = 100, .highs = -9, .output = 0.1f } },
        { "Clear - Tight", C::clear, "fast songs: short lows, notes all alike",
          { .sub = 60, .boom = 100, .harmonics = 50, .lowCut = 42, .mud = -3, .even = 80, .output = -2.2f } },
        { "Clear - Small Speakers", C::clear, "more mids: the line is heard on a phone too",
          { .sub = 50, .boom = 85, .harmonics = 90, .smooth = 45, .tone = 3, .highs = -3, .even = 60, .output = -0.9f } },
        { "Octave - Under High Notes", C::octave, "a high part: an octave below, from E2 up",
          { .harmonics = 50, .octave = 45, .output = -0.2f } },
        { "Octave - Strong", C::octave, "the octave nearly as loud as the note",
          { .harmonics = 50, .smooth = 70, .octave = 80, .tone = 1, .even = 60, .output = -0.7f } },
        { "Fix - Boomy", C::fix, "too much low end: holds it down",
          { .sub = 40, .boom = 100, .harmonics = 55, .tone = 2, .lowCut = 42, .mud = -3, .output = 0.6f } },
        { "Fix - Breathy", C::fix, "breath and noise on top well down",
          { .smooth = 75, .mud = -3, .highs = -13, .output = 0.4f } },
        { "Fix - Uneven", C::fix, "a part that jumps in loudness: strongly evened",
          { .boom = 85, .even = 100, .output = -4.0f } },
    };
    return list;
}
} // namespace deep
