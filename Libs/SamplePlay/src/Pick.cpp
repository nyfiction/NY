#include <SamplePlay/Pick.h>
#include <array>
#include <algorithm>
#include <cmath>

namespace sampleplay::pick
{
int byKind (const ZoneSetView& set, float note, int tag, int64_t when)
{
    // the nearest zone of this kind; missing (the owner, 2026-11-29) = none within two octaves; else the nearest,
    // pitch-shifted (Sample Cutter 0.9.1)
    float nearestKind = 1.0e9f;
    for (int z = 0; z < set.count; ++z)
        if (set.tags[z] == tag)
            nearestKind = std::min (nearestKind, std::abs ((float) set.roots[z] - note));
    if (nearestKind >= missingSemitones)
        return -1;
    int count = 0;
    std::array<int, 512> candidates {};
    for (int z = 0; z < set.count && count < (int) candidates.size(); ++z)
        if (set.tags[z] == tag && std::abs (std::abs ((float) set.roots[z] - note) - nearestKind) <= 0.01f)
            candidates[(size_t) count++] = z;
    return candidates[(size_t) turnIndex (when, count)];
}
int anyKind (const ZoneSetView& set, float note, int64_t when)
{
    float nearest = 1.0e9f;
    for (int z = 0; z < set.count; ++z)
        nearest = std::min (nearest, std::abs ((float) set.roots[z] - note));
    if (nearest >= missingSemitones)
        return -1;
    int count = 0;
    std::array<int, 512> candidates {};
    for (int z = 0; z < set.count && count < (int) candidates.size(); ++z)
        if (std::abs (std::abs ((float) set.roots[z] - note) - nearest) <= 0.01f)
            candidates[(size_t) count++] = z;
    return candidates[(size_t) turnIndex (when, count)];
}
int jungBass (const BassSample& smp, float note, bool sustained, int64_t when, int kind, int chordInterval)
{
    const int zones = std::min ((int) smp.markers.size(), maxZones);
    const bool kinded = smp.hasKinds();
    std::array<int, maxZones> candidates {};
    auto turn = [&] (int count) { return candidates[(size_t) (((uint64_t) (when / 64) * 0x9E3779B97F4A7C15ull >> 40) % (uint64_t) std::max (1, count))]; };
    if (kinded && zonekind::isSpecial (kind))
    {
        auto intervalOf = [&] (int z) { return z < (int) smp.chordNotes.size() && smp.chordNotes[(size_t) z][0] >= 0
                                                   ? smp.chordNotes[(size_t) z][1] - smp.chordNotes[(size_t) z][0] : 0; };
        bool anyInterval = kind == zonekind::chord && chordInterval > 0;
        if (anyInterval)
        {
            anyInterval = false;
            for (int z = 0; z < zones && ! anyInterval; ++z)
                anyInterval = smp.kinds[(size_t) z] == kind && intervalOf (z) == chordInterval;
        }
        auto fits = [&] (int z) { return smp.kinds[(size_t) z] == kind && (! anyInterval || intervalOf (z) == chordInterval); };
        float best = 1.0e9f;
        for (int z = 0; z < zones; ++z)
            if (fits (z))
                best = std::min (best, std::abs ((float) smp.roots[(size_t) z] - note));
        if (best < 1.0e8f)
        {
            int count = 0;
            for (int z = 0; z < zones; ++z)
                if (fits (z) && std::abs (std::abs ((float) smp.roots[(size_t) z] - note) - best) <= 0.01f)
                    candidates[(size_t) count++] = z;
            return turn (count);
        }
    }
    // ordinary zones: with kinds, long / short / vibrato only (all zones if a sample has none of them)
    bool anyOrdinary = ! kinded;
    for (int z = 0; kinded && z < zones && ! anyOrdinary; ++z)
        anyOrdinary = smp.kinds[(size_t) z] >= 0 && ! zonekind::isSpecial (smp.kinds[(size_t) z]);
    auto usable = [&] (int z) { return ! kinded || ! anyOrdinary || (smp.kinds[(size_t) z] >= 0 && ! zonekind::isSpecial (smp.kinds[(size_t) z])); };
    const bool tagged = (int) smp.articulations.size() >= zones;
    const int wanted = sustained ? 1 : 0;
    auto isWanted = [&] (int z)
    {
        if (kinded && anyOrdinary)
            return sustained ? (tagged && smp.articulations[(size_t) z] == 1) : smp.kinds[(size_t) z] == zonekind::shortNote;
        return tagged && smp.articulations[(size_t) z] == wanted;
    };
    float nearest = 1.0e9f, nearestWanted = 1.0e9f;
    for (int z = 0; z < zones; ++z)
    {
        if (! usable (z))
            continue;
        const float d = std::abs ((float) smp.roots[(size_t) z] - note);
        nearest = std::min (nearest, d);
        if (isWanted (z))
            nearestWanted = std::min (nearestWanted, d);
    }
    const bool useWanted = nearestWanted < 1.0e8f && nearestWanted <= nearest + (smp.articulationReach > 0.0f ? smp.articulationReach : maxExtraShift);
    const float best = useWanted ? nearestWanted : nearest;
    int count = 0;
    for (int z = 0; z < zones; ++z)
    {
        if (! usable (z))
            continue;
        const float d = std::abs ((float) smp.roots[(size_t) z] - note);
        if (std::abs (d - best) <= 0.01f && (! useWanted || isWanted (z)))
            candidates[(size_t) count++] = z;
    }
    return turn (count);
}
} // namespace sampleplay::pick
