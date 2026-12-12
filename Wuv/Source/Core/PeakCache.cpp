#include "PeakCache.h"

namespace wuv
{
void PeakCache::build (const Buffer& buf, std::int64_t fromSample)
{
    const std::int64_t n = buf.numFrames();
    const bool full = levels.empty() || channels != buf.numChannels() || fromSample <= 0;
    channels = buf.numChannels();
    length = n;
    if (full)
    {
        levels.clear();
        fromSample = 0;
    }
    // level 0
    const std::int64_t blocks0 = (n + baseBlock - 1) / baseBlock;
    if (levels.empty())
        levels.push_back ({});
    auto& l0 = levels[0];
    l0.resize ((size_t) channels);
    const std::int64_t firstBlock = std::max<std::int64_t> (0, fromSample / baseBlock);
    for (int c = 0; c < channels; ++c)
    {
        l0[(size_t) c].resize ((size_t) blocks0);
        const float* p = buf.readChannel (c);
        for (std::int64_t b = firstBlock; b < blocks0; ++b)
        {
            const std::int64_t s = b * baseBlock, e = std::min (n, s + baseBlock);
            MinMax m { p[s], p[s] };
            for (std::int64_t i = s + 1; i < e; ++i)
            {
                m.min = std::min (m.min, p[i]);
                m.max = std::max (m.max, p[i]);
            }
            l0[(size_t) c][(size_t) b] = m;
        }
    }
    // higher levels
    std::int64_t first = firstBlock;
    for (size_t l = 1;; ++l)
    {
        const std::int64_t belowCount = channels > 0 ? (std::int64_t) levels[l - 1][0].size() : 0;
        if (belowCount <= 4)
        {
            levels.resize (l);
            break;
        }
        first /= 4;
        if (levels.size() <= l)
        {
            levels.push_back ({});
            first = 0;   // a new level: all of it
        }
        auto& lv = levels[l];
        const auto& below = levels[l - 1];   // (taken after the push_back above, which may move the levels)
        lv.resize ((size_t) channels);
        const std::int64_t count = (belowCount + 3) / 4;
        for (int c = 0; c < channels; ++c)
        {
            lv[(size_t) c].resize ((size_t) count);
            for (std::int64_t b = first; b < count; ++b)
            {
                const std::int64_t s = b * 4, e = std::min (belowCount, s + 4);
                MinMax m = below[(size_t) c][(size_t) s];
                for (std::int64_t i = s + 1; i < e; ++i)
                {
                    m.min = std::min (m.min, below[(size_t) c][(size_t) i].min);
                    m.max = std::max (m.max, below[(size_t) c][(size_t) i].max);
                }
                lv[(size_t) c][(size_t) b] = m;
            }
        }
    }
}

PeakCache::MinMax PeakCache::get (const Buffer& buf, int channel, std::int64_t start, std::int64_t end) const
{
    start = std::clamp<std::int64_t> (start, 0, buf.numFrames());
    end = std::clamp<std::int64_t> (end, start, buf.numFrames());
    if (end <= start || channel >= buf.numChannels())
        return {};
    const std::int64_t span = end - start;
    if (span < 2 * baseBlock || levels.empty() || channel >= channels || length != buf.numFrames())
    {
        const float* p = buf.readChannel (channel);
        MinMax m { p[start], p[start] };
        for (std::int64_t i = start + 1; i < end; ++i)
        {
            m.min = std::min (m.min, p[i]);
            m.max = std::max (m.max, p[i]);
        }
        return m;
    }
    // the coarsest level whose blocks are at most half the span
    int level = 0;
    std::int64_t block = baseBlock;
    while (level + 1 < (int) levels.size() && block * 4 * 2 <= span)
    {
        ++level;
        block *= 4;
    }
    const auto& v = levels[(size_t) level][(size_t) channel];
    const std::int64_t b0 = start / block, b1 = std::min<std::int64_t> ((std::int64_t) v.size(), (end + block - 1) / block);
    MinMax m = v[(size_t) b0];
    for (std::int64_t b = b0 + 1; b < b1; ++b)
    {
        m.min = std::min (m.min, v[(size_t) b].min);
        m.max = std::max (m.max, v[(size_t) b].max);
    }
    return m;
}
} // namespace wuv
