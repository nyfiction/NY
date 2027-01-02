// 1.12.0: nobody plays a snare and a ghost note at once: how many steps of a Groove have two strokes of one drum - written, or a mod-wheel
// extra no harder than what is written there (a harder one takes its place while it plays, DrumKit::takeOver).

#pragma once

#include "../../Source/Seq/GrooveParser.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <string>

namespace jungtest
{
inline int twoStrokesAtOnce (const jung::Groove& g, std::string id, std::string* where = nullptr)
{
    auto is = [&id] (const std::string& name) { return id == name || id.ends_with ("-" + name); };   // (a pack's copy: "<pack>-<id>")
    const bool secondSnare = is ("pushy") || is ("pushy2") || is ("classic-jungle");   // voice 6 is a snare there
    int n = 0;
    for (int set = -1; set < (int) g.otherMeters.size(); ++set)
        for (const auto& p : g.patternSet (set))
        {
            std::map<std::pair<int, int>, std::pair<int, float>> at;   // drum and 64th -> the lowest layer there, its strength
            auto steps = p.steps;
            std::stable_sort (steps.begin(), steps.end(), [] (const auto& a, const auto& b) { return a.layer != b.layer ? a.layer < b.layer : a.velocity > b.velocity; });
            for (const auto& s : steps)
            {
                const int drum = s.voice == 1 || s.voice == 4 || (secondSnare && s.voice == 5) ? 1 : s.voice == 2 || s.voice == 3 ? 2 : 0;
                if (drum == 0) continue;
                const auto [was, first] = at.insert ({ { drum, (int) std::lround (s.pos * 16.0) }, { s.layer, s.velocity } });
                if (first) continue;
                const bool open = drum == 2 && s.voice == 3;   // an open hi-hat as an extra over a closed one: it takes its place
                if (s.layer > was->second.first && (open || s.velocity > was->second.second)) continue;
                ++n;
                if (where != nullptr) *where = p.name + ", beat " + std::to_string (s.pos + 1.0);
            }
        }
    return n;
}
} // namespace jungtest
