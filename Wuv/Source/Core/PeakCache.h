#pragma once
// Min / max of the audio at several zoom levels, so drawing a whole hour is as quick as drawing a second.
// Level 0 holds one min/max pair per 256 samples per channel; each next level merges 4 of the one below.
#include "EditOps.h"

namespace wuv
{
class PeakCache
{
public:
    static constexpr int baseBlock = 256;

    // Builds everything (or, with fromSample, only from that sample on: an edit changes nothing before its start)
    void build (const Buffer&, std::int64_t fromSample = 0);

    struct MinMax { float min = 0.0f, max = 0.0f; };
    // Min / max of channel c over [start, end): raw samples if the span is short, else the cache
    MinMax get (const Buffer&, int channel, std::int64_t start, std::int64_t end) const;

    int numLevels() const { return (int) levels.size(); }

private:
    // levels[l][channel] = pairs, each covering baseBlock * 4^l samples
    std::vector<std::vector<std::vector<MinMax>>> levels;
    int channels = 0;
    std::int64_t length = 0;
};
} // namespace wuv
