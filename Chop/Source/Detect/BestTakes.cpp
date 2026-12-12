#include "BestTakes.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <tuple>

namespace sc
{
namespace
{
    constexpr double longerBy = 1.25, steadierBy = 5.0, noWiderThan = 3.0, atLeastAsLong = 0.8;

    bool weighed (const Note& n)
    {
        return ! n.excluded && n.root >= 0 && n.isLong && ! n.processed && n.generatedShift == 0;
    }

    // true when `earlier` is clearly better than `later` (else the later one wins: it was played again for a reason)
    bool clearlyBetter (const Note& earlier, const Note& later, bool byPitch, double rate)
    {
        const double ratio = later.seconds > 0.0 ? earlier.seconds / later.seconds : 1.0;
        if (! byPitch)
            return ratio >= longerBy;
        const double se = pitchSpreadCents (earlier, rate), sl = pitchSpreadCents (later, rate);
        if (se < 0.0 || sl < 0.0)
            return ratio >= longerBy;
        return (ratio >= longerBy && se <= sl + noWiderThan) || (se <= sl - steadierBy && ratio >= atLeastAsLong);
    }
}

double pitchSpreadCents (const Note& n, double rate)
{
    if (n.track.empty() || rate <= 0.0)
        return -1.0;
    const double onset = n.onset / rate, from = onset + 0.2 * n.seconds;
    const double until = n.departure >= 0.0 ? onset + n.departure : 1e30;
    double sum = 0.0, sum2 = 0.0;
    int count = 0;
    for (const auto& p : n.track)
        if (p.time >= from && p.time <= until)
        {
            sum += p.note;
            sum2 += p.note * p.note;
            ++count;
        }
    if (count < 4)
        return -1.0;
    const double mean = sum / count;
    return 100.0 * std::sqrt (std::max (0.0, sum2 / count - mean * mean));
}

int leaveOutRepeats (Analysis& a)
{
    // the group: kind, root, a chord's notes (its quality in Chords), a slide's target
    using Key = std::tuple<std::string, int, std::vector<int>, int>;
    std::map<Key, std::vector<int>> groups;
    for (int i = 0; i < (int) a.notes.size(); ++i)
    {
        const auto& n = a.notes[(size_t) i];
        if (weighed (n))
        {
            auto notes = n.chord.valid() ? n.chord.notes : n.chordNotes;
            groups[{ kindOf (n), n.root, notes, n.label == Label::slide ? n.slideTo : -1 }].push_back (i);
        }
    }
    int left = 0;
    for (auto& [key, members] : groups)
    {
        if (members.size() < 2)
            continue;
        std::sort (members.begin(), members.end(), [&] (int x, int y) { return a.notes[(size_t) x].onset < a.notes[(size_t) y].onset; });
        const bool byPitch = std::get<0> (key) == "long";
        int best = members.back();
        for (int k = (int) members.size() - 2; k >= 0; --k)
            if (clearlyBetter (a.notes[(size_t) members[(size_t) k]], a.notes[(size_t) best], byPitch, a.rate))
                best = members[(size_t) k];
        const auto& kept = a.notes[(size_t) best];
        for (int i : members)
            if (i != best)
            {
                auto& n = a.notes[(size_t) i];
                n.excluded = true;
                char at[32];
                std::snprintf (at, sizeof at, "%.1f s", kept.onset / std::max (1.0, a.rate));
                n.reason = std::string (repeatReasonPrefix) + noteText (kept) + " " + typeOf (kept) + " is kept (at " + at + ")";
                ++left;
            }
    }
    return left;
}
} // namespace sc
