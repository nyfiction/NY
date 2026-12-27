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
    }
};

RunsSuite runsSuite;
} // namespace
