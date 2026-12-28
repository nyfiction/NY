// 1.10.3: the longest stretch without audible sound in each of a preset's four breaks, in beats: 10 ms steps, weighted as the
// ear hears (BS.1770's K-weighting), quiet = 30 dB under the loudest moment of its first verse; as written, no variations.

#pragma once

#include "Helpers.h"
#include "../../Source/Presets.h"
#include <array>

namespace jungtest
{
inline std::array<double, 4> breakHoles (int preset, int num, int den, bool bass)
{
    std::string error;
    const auto g = jung::parseGroove (jung::findFactoryGroove (jung::factoryPresets()[(size_t) preset].groove)->json, error);
    Transport head;
    head.bpm = g->bpm;
    head.numerator = num;
    head.denominator = den;
    const double beat = 60.0 / head.bpm, part = 2 * num * 4.0 / den * beat, w = 0.01;   // two bars of each
    TestJung p;
    p.transport = &head;
    p.engine.selectProgram (preset);
    p.set (jung::id::varAmount, 0.0f);
    p.set (jung::id::varFills, 0.0f);
    const int first = jung::JungEngine::firstTestNote;
    std::vector<Hit> keys;
    if (bass)
        keys.push_back ({ 0.0, 40 - first });
    keys.push_back ({ 0.0, 72 - first });
    for (int k = 0; k < 4; ++k)
        keys.push_back ({ (k + 1) * part, 80 - first + k });   // G# A A# B
    auto a = render (p, keys, 5 * part);
    for (int c = 0; c < 2; ++c)
    {
        auto filter = [&] (double b0, double b1, double b2, double a1, double a2)
        {
            double z1 = 0.0, z2 = 0.0;
            for (int n = 0; n < a.frames(); ++n)
            {
                const double x = a.at (c, n), y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2;
                z2 = b2 * x - a2 * y;
                a.at (c, n) = (float) y;
            }
        };
        filter (1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585);   // 48 kHz
        filter (1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621);
    }
    auto level = [&] (double t) { return rmsOf (a, 0, t, t + w) + rmsOf (a, 1, t, t + w); };
    double loud = 0.0;
    for (double t = 0.0; t < part - w; t += w)
        loud = std::max (loud, level (t));
    std::array<double, 4> holes {};
    for (int k = 0; k < 4; ++k)
    {
        double run = 0.0;
        for (double t = 0.0; t < part - w; t += w)
        {
            run = level ((k + 1) * part + t) < loud * 0.0316 ? run + w : 0.0;
            holes[(size_t) k] = std::max (holes[(size_t) k], run / beat);
        }
    }
    return holes;
}

// At least three of the four breaks have no hole of more than 3/4 of a beat, with the drums alone and with the bass
// (the owner, 2026-12-28). Returns what is wrong, or nothing.
inline std::string tooManyHoles (int preset, int num, int den)
{
    const auto a = breakHoles (preset, num, den, false), b = breakHoles (preset, num, den, true);
    int bad = 0;
    std::string s;
    for (size_t k = 0; k < 4; ++k)
    {
        const double h = std::max (a[k], b[k]);
        bad += h > 0.75 ? 1 : 0;
        s += " " + jung::text::fixed (h, 2);
    }
    return bad <= 1 ? std::string() : std::to_string (num) + "/" + std::to_string (den) + ":" + s;
}
// How the breaks lie on the keys (the owner, 2026-12-28): the one that stops on B, and from A# down to G# emptiest to busiest.
// Busy: the drums' strengths a bar as written in 4/4 (hats and ride count half) + half a point for every place a drum plays.
inline double busyness (const jung::Pattern& p)
{
    double hits = 0.0;
    std::vector<int> places;
    for (const auto& s : p.steps)
        if (s.layer == 0)
        {
            hits += s.velocity * (s.voice == 2 || s.voice == 3 || s.voice == 6 ? 0.5 : 1.0);
            places.push_back ((int) std::lround (s.pos * 96.0));
        }
    std::sort (places.begin(), places.end());
    places.erase (std::unique (places.begin(), places.end()), places.end());
    return (hits + 0.5 * (double) places.size()) / p.bars;
}

inline std::string wrongBreakOrder (const jung::Groove& g)   // what is wrong, or nothing
{
    auto stops = [] (const std::string& n) { return n.find ("Stop") != std::string::npos || n.find ("Impact") != std::string::npos || (n.size() > 7 && n.substr (n.size() - 7) == " - Drop"); };
    const auto& p = g.patterns;
    std::string s;
    bool any = false;
    for (int k = 8; k < 12; ++k)
    {
        any = any || stops (p[(size_t) k].name);
        s += " " + p[(size_t) k].name + " " + jung::text::fixed (busyness (p[(size_t) k]), 1);
    }
    bool ok = any ? stops (p[11].name) : busyness (p[11]) <= busyness (p[10]);
    for (int k = 8; k < 10; ++k)   // (Cool Cat's Drumless: as few hits as its neighbour, but no kick at all)
        ok = ok && (busyness (p[(size_t) k]) >= busyness (p[(size_t) k + 1]) - 0.05 || p[(size_t) k + 1].name == "Break - Drumless");
    for (const auto& m : g.otherMeters)
        for (int k = 8; k < 12; ++k)
            ok = ok && m.patterns[(size_t) k].name == p[(size_t) k].name;
    return ok ? std::string() : s;
}
} // namespace jungtest
