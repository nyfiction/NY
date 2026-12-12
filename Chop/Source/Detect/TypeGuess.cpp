#include "TypeGuess.h"
#include <algorithm>
#include <array>

namespace sc
{
namespace
{
    constexpr double drumsFrom = 0.5, chordsFrom = 0.4, pitchedSeries = 0.9, chordFit = 0.9;
    constexpr int bassBelow = 45;   // A2: a bass recording's notes sit mostly under it
    constexpr int bassLowC = 36;    // C2: a 4-string bass's lowest C (2.17.0)

    // Semitones from a note to its partials 1-16 (rounded): a single note's spectrum has peaks only there
    bool harmonicInterval (int semis)
    {
        static const std::array<int, 16> partials { 0, 12, 19, 24, 28, 31, 34, 36, 38, 40, 42, 43, 44, 46, 47, 48 };
        return std::find (partials.begin(), partials.end(), semis) != partials.end();
    }
}

const char* instrumentName (int i)
{
    static const char* names[] { "General", "Bass", "Drums", "Chords" };
    return names[std::clamp (i, 0, 3)];
}

TypeGuess guessType (const Audio& audio, const Analysis& original)
{
    TypeGuess g;
    std::vector<double> roots;
    int unpitched = 0, chordNotes = 0;
    for (const auto& n : original.notes)
    {
        if (n.reason.rfind ("too quiet", 0) == 0)
            continue;
        ++g.sounds;
        if (n.root < 0)
            ++unpitched;
        else if (n.label != Label::chord)
        {
            roots.push_back (n.root);
            g.belowLowC += n.root < bassLowC;
        }
        else
            ++chordNotes;
    }
    if (g.sounds == 0)
    {
        g.reason = "no notes";
        return g;
    }
    g.drumShare = (double) unpitched / g.sounds;
    if (! roots.empty())
    {
        std::sort (roots.begin(), roots.end());
        g.medianRoot = roots[roots.size() / 2];
    }
    const auto chords = chordAnalysis (audio, original);
    int takes = 0, chordLike = 0;
    std::vector<double> one, all, foreign;
    for (const auto& n : chords.notes)
    {
        if (n.excluded || ! n.chord.valid())
            continue;
        ++takes;
        // a chord take: a good fit, two or more notes off the lowest one's partials, the bass a chord tone, and not a
        // smear (a sung vibrato reads as neighbouring semitones at the bottom: D#3 + E3)
        const auto& c = n.chord;
        chordLike += c.confidence >= chordFit && c.foreignNotes >= 2 && c.inversion >= 0
                     && ! (c.notes.size() >= 2 && c.notes[1] - c.notes[0] == 1);
        one.push_back (n.chord.oneSeries);
        all.push_back (n.chord.allNotes);
        foreign.push_back (n.chord.foreignNotes);
    }
    g.chords = chordLike + chordNotes;
    g.chordShare = takes > 0 ? (double) chordLike / takes : 0.0;
    auto med = [] (std::vector<double> v) { if (v.empty()) return 0.0; std::sort (v.begin(), v.end()); return v[v.size() / 2]; };
    g.oneSeries = med (one);
    g.allNotes = med (all);
    g.foreign = med (foreign);

    if (g.chordShare >= chordsFrom)
    {
        g.instrument = 3;
        g.reason = "most takes are chords";
    }
    else if (g.drumShare >= drumsFrom && g.oneSeries < pitchedSeries)   // (a synth note YIN can't follow is still one series)
    {
        g.instrument = 2;
        g.reason = "most sounds have no pitch (hits)";
    }
    else if (g.chords == 0 && g.belowLowC > 2)   // 2.17.0 (the owner)
    {
        g.instrument = 1;
        g.reason = std::to_string (g.belowLowC) + " notes under C2, no chords";
    }
    else if (g.medianRoot >= 0.0 && g.medianRoot < bassBelow)
    {
        g.instrument = 1;
        g.reason = "low single notes (around " + std::string (noteName ((int) g.medianRoot).text()) + ")";
    }
    else
    {
        g.instrument = 0;
        g.reason = g.medianRoot >= 0.0 ? "single notes around " + std::string (noteName ((int) g.medianRoot).text()) : std::string ("single notes");
    }
    return g;
}
} // namespace sc
