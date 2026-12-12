#include "ToneCore/Suggest.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

#if defined (__clang__)
 #pragma clang diagnostic ignored "-Wfloat-equal"   // exact settings compared on purpose
#endif

namespace tonecore
{
namespace
{
    constexpr double tolerance = 1.0;          // dB outside a range before anything is done
    constexpr float maxCut = -9.0f, maxBoost = 9.0f;

    bool filterOpen (const ToneSettings& s) { return s.cutoffHz >= 19999.0f && s.resonance <= 0.0f; }

    double responseAt (const ToneSettings& s, double hz, double rate)
    {
        double db = BassEq::magnitudeDb (s.eq, hz, rate);
        if (! filterOpen (s))
            db += Ladder::magnitudeDb (s.cutoffHz, s.resonance, hz, rate);
        return db;
    }

    bool equal (const ToneSettings& x, const ToneSettings& y)
    {
        return x.eq.lowGainDb == y.eq.lowGainDb && x.eq.lowFreqHz == y.eq.lowFreqHz && x.eq.lowBell == y.eq.lowBell
            && x.eq.loMidGainDb == y.eq.loMidGainDb && x.eq.loMidFreqHz == y.eq.loMidFreqHz
            && x.eq.hiMidGainDb == y.eq.hiMidGainDb && x.eq.hiMidFreqHz == y.eq.hiMidFreqHz
            && x.cutoffHz == y.cutoffHz && x.resonance == y.resonance;
    }

    float roundGain (float g) { return std::round (g * 2.0f) / 2.0f; }
    float roundHz (double hz) { return hz < 1000.0 ? (float) (std::round (hz / 10.0) * 10.0) : (float) (std::round (hz / 50.0) * 50.0); }
    bool samePlace (float a, float b) { return a > 0.0f && b > 0.0f && std::abs (std::log2 (a / b)) < 1.0 / 3.0; }

    std::string fmt (const char* f, double a, double b = 0.0, double c = 0.0)
    {
        char buf[256];
        std::snprintf (buf, sizeof buf, f, a, b, c);
        return buf;
    }

    // Each band's distance from the target's shape (Targets.h: targetShape): + = more than a good sound has there. Within
    // a region the region's own mean distance is taken off, so this says which band stands out, not how loud the region is.
    std::array<double, numBands> shapeDistance (const Profile& p, const TargetSet& target)
    {
        const auto& t = target.shape;
        std::array<double, numBands> d {};
        for (int k = 0; k < numBands; ++k)
            d[(size_t) k] = p.bandDb[(size_t) k] - t[(size_t) k];
        return d;
    }

    // The band in [lo, hi) holding the most energy above (sign +1) or missing below (sign -1) the target's shape, the shape
    // scaled so the region sits at its range's edge (maxDb for a cut, minDb for a boost): where a band of EQ moves the
    // region most.
    int energyBand (const Profile& p, const TargetSet& t, const Region& r, int sign)
    {
        double shapeLevel = 0.0;
        for (int k = 0; k < numBands; ++k)
            if (bandCentre (k) >= r.lowHz && bandCentre (k) < r.highHz)
                shapeLevel += std::pow (10.0, t.shape[(size_t) k] / 10.0);
        const double offset = (sign > 0 ? r.maxDb : r.minDb) - 10.0 * std::log10 (shapeLevel + 1.0e-24);
        int best = bandNearest (std::sqrt (r.lowHz * r.highHz));
        double bestV = -1.0e30;
        for (int k = 0; k < numBands; ++k)
            if (bandCentre (k) >= r.lowHz && bandCentre (k) < r.highHz)
            {
                const double have = std::pow (10.0, p.bandDb[(size_t) k] / 10.0), want = std::pow (10.0, (t.shape[(size_t) k] + offset) / 10.0);
                if (const double v = sign * (have - want); v > bestV) { bestV = v; best = k; }
            }
        return best;
    }

    // The band in [lo, hi) furthest above (sign +1) or below (sign -1) the target's shape, and by how much more than
    // the region's mean.
    struct Pick { int band = 0; double standsOut = 0.0; };
    Pick pickBand (const Profile& p, const TargetSet& inst, double lo, double hi, int sign)
    {
        const auto d = shapeDistance (p, inst);
        Pick best { bandNearest (std::sqrt (lo * hi)), -1.0e9 };
        double mean = 0.0;
        int n = 0;
        for (int k = 0; k < numBands; ++k)
            if (bandCentre (k) >= lo && bandCentre (k) < hi)
            {
                mean += d[(size_t) k];
                ++n;
            }
        mean = n > 0 ? mean / n : 0.0;
        for (int k = 0; k < numBands; ++k)
            if (bandCentre (k) >= lo && bandCentre (k) < hi)
                if (const double v = sign * (d[(size_t) k] - mean); v > best.standsOut)
                    best = { k, v };
        return best;
    }
}

std::string describeBand (const char* name, float gainDb, float hz, const char* shape)
{
    char buf[128];
    if (hz >= 1000.0f)
        std::snprintf (buf, sizeof buf, "%s %+.1f dB at %.2f kHz%s%s", name, gainDb, hz / 1000.0f, shape ? " " : "", shape ? shape : "");
    else
        std::snprintf (buf, sizeof buf, "%s %+.1f dB at %.0f Hz%s%s", name, gainDb, hz, shape ? " " : "", shape ? shape : "");
    return buf;
}

std::array<double, numBands> responseChange (const ToneSettings& before, const ToneSettings& after, double rate)
{
    std::array<double, numBands> d {};
    for (int k = 0; k < numBands; ++k)
        d[(size_t) k] = responseAt (after, bandCentre (k), rate) - responseAt (before, bandCentre (k), rate);
    return d;
}

Suggestion suggest (const Profile& measured, const ToneSettings& current, Instrument inst, double rate)
{
    return suggest (measured, current, targets (inst), inst, rate);
}

Suggestion suggest (const Profile& measured, const ToneSettings& current, const TargetSet& regions, Instrument instrument,
                    double rate, const Locks& locks)
{
    const auto& inst = regions;
    auto regionOf = [&] (RegionId id) -> const Region& { return regions.region (id); };
    Suggestion out;
    out.before = current;
    out.checkBefore = check (measured, regions);
    ToneSettings s = current;
    const Region& sub = regionOf (RegionId::sub);
    const Region& bass = regionOf (RegionId::bass);
    const Region& mud = regionOf (RegionId::mud);
    const Region& pres = regionOf (RegionId::presence);
    const Region& twang = regionOf (RegionId::twang);
    const Region& top = regionOf (RegionId::top);
    auto lvl = [] (const Profile& p, const Region& r) { return p.regionDb (r.lowHz, r.highHz); };
    auto predict = [&] { return reshape (measured, responseChange (current, s, rate)); };
    bool lowReplaced = false, loReplaced = false, hiReplaced = false;

    if (measured.empty())
    {
        out.after = s;
        out.predicted = measured;
        out.checkAfter = out.checkBefore;
        return out;
    }

    // Where each band was placed by this suggestion: kept there while its gain is refined, so the cuts add up.
    bool lowPlaced = locks.low && current.eq.lowGainDb != 0.0f, loPlaced = locks.loMid && current.eq.loMidGainDb != 0.0f,
         hiPlaced = locks.hiMid && current.eq.hiMidGainDb != 0.0f;
    enum class LowCase { none, dominant, sub, boom } lowCase = LowCase::none;
    double lowWhy = 0.0;   // the dB that made it (for the reason)
    const Region& lowMid = regionOf (RegionId::lowMid);
    for (int iter = 0; iter < 8; ++iter)
    {
        const ToneSettings was = s;
        Profile p = predict();

        // LOW: a too-strong low end. Three cases, in order:
        //  - the bass dominates: every region above it is under its range together -> a shelf at 120 Hz takes the
        //    whole low end down by what they share (the rest rises with it, as everything is relative to the whole)
        //  - too much sub -> a shelf at 60 Hz
        //  - one boomy band in the bass -> a bell there
        {
            double common = 1.0e9;
            for (const Region* r : { &mud, &lowMid, &pres, &twang })
                common = std::min (common, r->minDb - lvl (p, *r));
            const double subEx = lvl (p, sub) - sub.maxDb;
            const Pick boom = pickBand (p, inst, bass.lowHz, bass.highHz, +1);
            float hz = 0.0f, want = 0.0f;
            bool bell = false;
            // a boomy band: 5 dB or more above both its neighbours too, not just above the target's shape (one held
            // note's harmonics can stand out of the shape; a resonance stands out of the spectrum itself)
            const auto& b = p.bandDb;
            const bool peak = boom.band > 0 && boom.band < numBands - 1
                              && b[(size_t) boom.band] - b[(size_t) boom.band - 1] > 5.0 && b[(size_t) boom.band] - b[(size_t) boom.band + 1] > 5.0;
            LowCase c = LowCase::none;
            if (common > tolerance)                          { hz = 120.0f; want = (float) std::max (common, subEx); c = LowCase::dominant; }
            else if (subEx > tolerance)                      { hz = 60.0f;  want = (float) subEx; c = LowCase::sub; }
            else if (peak && boom.standsOut > 5.0)           { hz = roundHz (bandCentre (boom.band)); want = (float) std::min (6.0, boom.standsOut - 4.0); bell = true; c = LowCase::boom; }
            if (c != LowCase::none && lowCase == LowCase::none)
            {
                lowCase = c;
                lowWhy = c == LowCase::dominant ? common : c == LowCase::sub ? subEx : boom.standsOut;
            }
            if (want > 0.0f)
            {
                if (! lowPlaced)
                {
                    if (current.eq.lowGainDb != 0.0f && ! (current.eq.lowBell == bell && samePlace (current.eq.lowFreqHz, hz)))
                        lowReplaced = true;
                    const bool keep = s.eq.lowGainDb < 0.0f && s.eq.lowBell == bell && samePlace (s.eq.lowFreqHz, hz);
                    if (! keep)
                    {
                        s.eq.lowGainDb = 0.0f;
                        s.eq.lowBell = bell;
                        s.eq.lowFreqHz = std::clamp (hz, 40.0f, 500.0f);
                    }
                    lowPlaced = true;
                }
                s.eq.lowGainDb = std::clamp (roundGain (s.eq.lowGainDb - want), s.eq.lowBell ? -6.0f : maxCut, 0.0f);   // a bell: at most -6
            }
            else if (s.eq.lowGainDb < 0.0f && (lvl (p, sub) < sub.minDb - tolerance || common < -tolerance - 3.0))
                s.eq.lowGainDb = std::min (0.0f, roundGain (s.eq.lowGainDb + 1.0f));   // a cut that went too far: back a little
        }

        p = predict();
        // LoMID: mud.
        {
            const double ex = lvl (p, mud) - mud.maxDb;
            if (ex > tolerance)
            {
                if (! loPlaced)
                {
                    const float hz = std::clamp (roundHz (bandCentre (energyBand (p, inst, mud, +1))), 150.0f, 450.0f);
                    const bool keep = s.eq.loMidGainDb < 0.0f && samePlace (s.eq.loMidFreqHz, hz);
                    if (! keep)
                    {
                        if (current.eq.loMidGainDb != 0.0f)
                            loReplaced = true;
                        s.eq.loMidGainDb = 0.0f;
                        s.eq.loMidFreqHz = hz;
                    }
                    loPlaced = true;
                }
                s.eq.loMidGainDb = std::clamp (roundGain (s.eq.loMidGainDb - (float) ex), maxCut, 0.0f);
            }
            else if (s.eq.loMidGainDb < 0.0f && s.eq.loMidFreqHz < 500.0f && lvl (p, mud) < mud.minDb - tolerance)
                s.eq.loMidGainDb = std::min (0.0f, roundGain (s.eq.loMidGainDb + (float) (mud.minDb - lvl (p, mud))));
        }

        p = predict();
        // The cutoff hiding the twang: open it first.
        {
            const double def = twang.minDb - lvl (p, twang);
            if (def > tolerance && ! filterOpen (s) && s.cutoffHz < 5000.0f)
            {
                s.cutoffHz = std::min (20000.0f, std::max (5000.0f, roundHz (s.cutoffHz * 2.0)));
                p = predict();
            }
        }
        // HiMID: presence and twang (and the pitch's clarity, when notes were measured).
        {
            const double presDef = pres.minDb - lvl (p, pres), twangDef = twang.minDb - lvl (p, twang);
            double def = std::max (presDef, twangDef);
            if (measured.hasClarity && measured.clarityDb < clarityMinDb (instrument) && iter == 0)
                def = std::max (def, (clarityMinDb (instrument) - measured.clarityDb) * 0.5);
            if (def > tolerance)
            {
                if (! hiPlaced)
                {
                    const Region& r = presDef >= twangDef ? pres : twang;
                    const float hz = std::clamp (roundHz (bandCentre (energyBand (p, inst, r, -1))), 700.0f, 2500.0f);
                    const bool keep = s.eq.hiMidGainDb > 0.0f && s.eq.hiMidFreqHz >= 700.0f;   // already boosting the upper mids
                    if (! keep)
                    {
                        if (current.eq.hiMidGainDb != 0.0f)
                            hiReplaced = true;
                        s.eq.hiMidGainDb = 0.0f;
                        s.eq.hiMidFreqHz = hz;
                    }
                    hiPlaced = true;
                }
                s.eq.hiMidGainDb = std::clamp (roundGain (s.eq.hiMidGainDb + (float) def), 0.0f, maxBoost);
            }
            else if (s.eq.hiMidGainDb > 0.0f && (lvl (p, pres) > pres.maxDb + tolerance && lvl (p, twang) > twang.maxDb + tolerance))
            {
                const double ex = std::min (lvl (p, pres) - pres.maxDb, lvl (p, twang) - twang.maxDb);
                s.eq.hiMidGainDb = std::max (0.0f, roundGain (s.eq.hiMidGainDb - (float) ex));
            }
        }

        p = predict();
        // The top too strong (string noise, buzz): lower the cutoff, never so far that the twang goes under its range.
        if (lvl (p, top) - top.maxDb > tolerance)
        {
            const float start = filterOpen (s) ? 20000.0f : s.cutoffHz;
            for (float c : { 12000.0f, 10000.0f, 8000.0f, 6000.0f, 5000.0f, 4000.0f, 3500.0f, 3000.0f })
            {
                if (c >= start)
                    continue;
                ToneSettings t = s;
                t.cutoffHz = c;
                const Profile q = reshape (measured, responseChange (current, t, rate));
                if (lvl (q, twang) < twang.minDb - tolerance)
                    break;
                s.cutoffHz = c;
                if (lvl (q, top) <= top.maxDb)
                    break;
            }
        }

        if (equal (was, s))
            break;
    }

    out.after = s;
    out.predicted = predict();
    out.checkAfter = check (out.predicted, regions);
    out.target = regions;
    out.instrument = instrument;

    const auto& c = current.eq;
    const auto& a = s.eq;
    auto offOf = [&] (RegionId id) { for (const auto& r : out.checkBefore) if (r.id == id) return r.offBy; return 0.0; };
    if (a.lowGainDb != c.lowGainDb || a.lowFreqHz != c.lowFreqHz || a.lowBell != c.lowBell)
        out.whyLow = a.lowGainDb >= 0.0f ? std::string ("The low end is no longer too strong")
                   : lowCase == LowCase::dominant ? fmt ("The bass outweighs everything above it (every region from the low mids up is at least %.1f dB under its range)", lowWhy)
                   : lowCase == LowCase::sub ? fmt ("Too much sub (%.1f dB above its range)", lowWhy)
                   : lowCase == LowCase::boom ? fmt ("One band of the bass booms (%.1f dB above the rest)", lowWhy)
                   : std::string ("The low end");
    if (a.loMidGainDb != c.loMidGainDb || a.loMidFreqHz != c.loMidFreqHz)
        out.whyLoMid = a.loMidGainDb < 0.0f ? fmt ("Mud: the low mids are %.1f dB above their range", std::max (0.0, offOf (RegionId::mud)))
                                            : std::string ("The low mids are not muddy");
    if (a.hiMidGainDb != c.hiMidGainDb || a.hiMidFreqHz != c.hiMidFreqHz)
        out.whyHiMid = a.hiMidGainDb > 0.0f
            ? fmt ("Too little presence and twang (%.1f dB under range), which hides the pitch", -std::min (offOf (RegionId::presence), offOf (RegionId::twang)))
            : std::string ("Enough presence and twang");
    if (s.cutoffHz != current.cutoffHz)
        out.whyCutoff = s.cutoffHz > current.cutoffHz ? std::string ("The filter cut the twang")
                                                      : fmt ("Too much top (string noise, buzz: %.1f dB above range)", offOf (RegionId::top));
    if (lowReplaced)
        out.replaced.push_back (describeBand ("LOW was", c.lowGainDb, c.lowFreqHz, c.lowBell ? "(bell)" : "(shelf)") + ", used for something else: replaced.");
    if (loReplaced)
        out.replaced.push_back (describeBand ("LoMID was", c.loMidGainDb, c.loMidFreqHz) + ", used for something else: replaced.");
    if (hiReplaced)
        out.replaced.push_back (describeBand ("HiMID was", c.hiMidGainDb, c.hiMidFreqHz) + ", used for something else: replaced.");
    explain (out);
    return out;
}
void explain (Suggestion& sg)
{
    const auto& c = sg.before.eq;
    const auto& a = sg.after.eq;
    sg.reasons.clear();
    sg.notes = sg.replaced;
    if (a.lowGainDb != c.lowGainDb || a.lowFreqHz != c.lowFreqHz || a.lowBell != c.lowBell)
        sg.reasons.push_back ((sg.whyLow.empty() ? std::string ("The low end") : sg.whyLow) + ": "
                              + (a.lowGainDb >= 0.0f ? std::string ("LOW back to 0 dB.") : describeBand ("LOW", a.lowGainDb, a.lowFreqHz, a.lowBell ? "(bell)" : "(shelf)") + "."));
    if (a.loMidGainDb != c.loMidGainDb || a.loMidFreqHz != c.loMidFreqHz)
        sg.reasons.push_back ((sg.whyLoMid.empty() ? std::string ("The low mids") : sg.whyLoMid) + ": "
                              + (a.loMidGainDb == 0.0f ? std::string ("LoMID back to 0 dB.") : describeBand ("LoMID", a.loMidGainDb, a.loMidFreqHz) + "."));
    if (a.hiMidGainDb != c.hiMidGainDb || a.hiMidFreqHz != c.hiMidFreqHz)
        sg.reasons.push_back ((sg.whyHiMid.empty() ? std::string ("Presence and twang") : sg.whyHiMid) + ": "
                              + (a.hiMidGainDb == 0.0f ? std::string ("HiMID back to 0 dB.") : describeBand ("HiMID", a.hiMidGainDb, a.hiMidFreqHz) + "."));
    if (sg.after.cutoffHz != sg.before.cutoffHz)
        sg.reasons.push_back ((sg.whyCutoff.empty() ? std::string ("The filter") : sg.whyCutoff) + ": "
                              + fmt (sg.after.cutoffHz > sg.before.cutoffHz ? "CUTOFF up to %.0f Hz." : "CUTOFF down to %.0f Hz.", sg.after.cutoffHz));
    for (const auto& r : sg.checkAfter)
        if (r.status != Status::ok && std::abs (r.offBy) > tolerance)
            sg.notes.push_back (fmt ("Still %.1f dB ", std::abs (r.offBy)) + (r.status == Status::high ? "above " : "under ") + "the range: " + r.name
                                + (r.status == Status::low && (r.id == RegionId::sub || r.id == RegionId::bass) ? " (the sample itself may be thin)" : "") + ".");
    sg.changed = ! sg.reasons.empty();
}

Suggestion refine (const Suggestion& first, const Profile& measuredAfter, double sampleRate)
{
    // The bands the first round placed stay where they are: this round only sets their gains.
    const Locks locks { ! first.whyLow.empty(), ! first.whyLoMid.empty(), ! first.whyHiMid.empty() };
    const auto second = suggest (measuredAfter, first.after, first.target, first.instrument, sampleRate, locks);
    Suggestion out = first;
    out.after = second.after;
    out.predicted = second.predicted;
    out.checkAfter = second.checkAfter;
    if (out.whyLow.empty()) out.whyLow = second.whyLow;
    if (out.whyLoMid.empty()) out.whyLoMid = second.whyLoMid;
    if (out.whyHiMid.empty()) out.whyHiMid = second.whyHiMid;
    if (out.whyCutoff.empty()) out.whyCutoff = second.whyCutoff;
    explain (out);
    return out;
}
} // namespace tonecore
