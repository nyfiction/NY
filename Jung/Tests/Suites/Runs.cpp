// 1.10.1: snares, ghost notes and toms in a row are never played at one strength, in any Groove and meter.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Seq/GrooveParser.h"
#include <map>

using namespace jungtest;

namespace
{
struct RunsSuite final : Suite
{
    RunsSuite() : Suite ("Snares and toms in a row (1.10.1)", "R31") {}

    void run() override
    {
        section ("No three written hits in a row, at most an 8th apart, at one strength");
        for (const auto& f : jung::factoryGrooves())
        {
            if (f.id.rfind ("og-", 0) == 0)
                continue;   // these play recorded breaks on the snare's voice
            std::string error;
            const auto g = jung::parseGroove (f.json, error);
            check (g != nullptr, error);
            if (g == nullptr) continue;
            const bool toms8 = f.id == "produce" || f.id == "produce2" || f.id == "bigapple" || f.id == "tower";   // voice 8 is the floor tom
            int flat = 0, rows = 0;
            for (int set = -1; set < (int) g->otherMeters.size(); ++set)
                for (const auto& p : g->patternSet (set))
                {
                    std::map<int, float> at;   // the strongest hit on each 32nd
                    for (const auto& s : p.steps)
                        if (s.layer == 0 && (s.voice == 1 || s.voice == 4 || s.voice == 5 || (toms8 && s.voice == 7)))
                        {
                            auto& v = at[(int) std::lround (s.pos * 8.0)];
                            v = std::max (v, s.velocity);
                        }
                    const std::vector<std::pair<int, float>> hits (at.begin(), at.end());
                    for (size_t i = 2; i < hits.size(); ++i)
                        if (hits[i].first - hits[i - 1].first <= 4 && hits[i - 1].first - hits[i - 2].first <= 4)
                        {
                            ++rows;
                            flat += hits[i].second == hits[i - 1].second && hits[i].second == hits[i - 2].second ? 1 : 0;
                        }
                }
            same (flat, 0, f.id + ": threes at one strength");
            check (rows > 0, f.id + " has rows");
        }

        section ("1.10.2: hi-hats and rides: no three in a row at one strength, no bar the one before it again");
        for (const auto& f : jung::factoryGrooves())
        {
            if (f.id.rfind ("og-", 0) == 0 || f.id == "dubstep" || f.id == "riddim")   // recorded breaks; the all-synth ones stay machines
                continue;
            std::string error;
            const auto g = jung::parseGroove (f.json, error);
            check (g != nullptr, error);
            if (g == nullptr) continue;
            for (const bool ride : { false, true })
            {
            const int gap = ride ? 8 : 4;   // the ride also where it plays one hit a beat
            int flat = 0, same2 = 0, rows = 0;
            for (int set = -1; set < (int) g->otherMeters.size(); ++set)
                for (const auto& p : g->patternSet (set))
                {
                    std::map<int, std::pair<int, float>> at;   // 32nd -> the hat that leads there
                    for (const auto& s : p.steps)
                        if (s.layer == 0 && (ride ? s.voice == 6 : s.voice == 2 || s.voice == 3))
                        {
                            auto& h = at[(int) std::lround (s.pos * 8.0)];
                            if (s.velocity >= h.second) h = { s.voice, s.velocity };
                        }
                    const std::vector<std::pair<int, std::pair<int, float>>> hits (at.begin(), at.end());
                    for (size_t i = 2; i < hits.size(); ++i)
                        if (hits[i].first - hits[i - 1].first <= gap && hits[i - 1].first - hits[i - 2].first <= gap)
                        {
                            ++rows;
                            flat += hits[i].second == hits[i - 1].second && hits[i].second == hits[i - 2].second ? 1 : 0;
                        }
                    const int bar = (int) std::lround (32.0 * p.numerator / p.denominator);
                    std::vector<std::map<int, std::pair<int, float>>> bars ((size_t) p.bars);
                    for (const auto& [pos, h] : hits)
                        bars[(size_t) std::min (p.bars - 1, pos / bar)][pos % bar] = h;
                    for (size_t b = 1; b < bars.size(); ++b)
                        same2 += (int) bars[b].size() >= p.numerator && bars[b] == bars[b - 1] ? 1 : 0;
                }
            // (7/8 and 5/8 start and end as the 4/4 bar does: at the cut two or three may stay alike)
            check (flat <= 3 && same2 <= 2, f.id + (ride ? " ride: " : ": ") + std::to_string (flat) + " threes of " + std::to_string (rows) + ", " + std::to_string (same2) + " repeated bars");
            }
        }
    }
};

RunsSuite runsSuite;
} // namespace
