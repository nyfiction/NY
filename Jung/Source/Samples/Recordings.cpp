#include "Recordings.h"
#include "Importer.h"
#include "SampleManager.h"
#include "ZoneEdit.h"
#include <algorithm>
#include <cmath>

namespace jung::recordings
{
namespace
{
// Every zone with a strength (a sample that had none: all hard ones)
EditState stateOf (const SampleData& d)
{
    auto st = editStateFrom (d, false, -1);
    for (auto& z : st.zones)
        if (z.strength < 0.0f)
            z.strength = strengths[0];
    return st;
}

double loudness (const SampleData& d, int start, int end)   // the RMS of its first 50 ms
{
    const int n = std::min (end - start, (int) (0.05 * d.sampleRate));
    double sum = 0.0;
    for (int c = 0; c < d.numChannels; ++c)
        for (int i = start; i < start + n; ++i)
            sum += (double) d.channels[c][(size_t) i] * d.channels[c][(size_t) i];
    return std::sqrt (sum / std::max (1, n * d.numChannels));
}
} // namespace

int rowOf (float strength)
{
    int best = 0;
    for (int r = 1; r < numRows; ++r)
        if (std::abs (strengths[r] - strength) < std::abs (strengths[best] - strength))
            best = r;
    return best;
}

std::vector<Recording> of (const SampleData& d)
{
    std::vector<Recording> out;
    const int n = std::max (1, (int) d.markers.size());
    for (int i = 0; i < n; ++i)
    {
        Recording r;
        r.zone = i;
        r.row = (size_t) i < d.strengths.size() ? rowOf (d.strengths[(size_t) i]) : 0;
        d.region (-1, i, r.start, r.end);
        out.push_back (r);
    }
    return out;
}

std::unique_ptr<SampleData> withAdded (const SampleData& d, const std::filesystem::path& file, float strength, std::string& error)
{
    SampleInfo info;
    info.file = file;
    auto in = SampleManager::load (info, error);
    if (in == nullptr)
        return nullptr;
    const auto notes = importer::findNotes (*in, 0.05);
    int a = 0, b = in->numFrames;
    if (! notes.empty())
    {
        a = notes.front().start;
        b = notes.front().end;
    }
    if (b - a < 32)
    {
        error = "no hit found in it";
        return nullptr;
    }

    // The new hit in the sample's own rate and channels, after everything that is there
    SampleData joined;
    joined.id = d.id;
    joined.numChannels = d.numChannels;
    joined.sampleRate = d.sampleRate;
    joined.markers = d.markers;
    joined.strengths = d.strengths;
    const double step = in->sampleRate / d.sampleRate;
    const int length = std::max (2, (int) std::floor ((b - a - 1) / step));
    for (int c = 0; c < d.numChannels; ++c)
    {
        auto& o = joined.channels[c];
        o = d.channels[c];
        const int from = d.numChannels == 1 ? 0 : std::min (c, in->numChannels - 1), to = d.numChannels == 1 ? in->numChannels : from + 1;
        for (int i = 0; i < length; ++i)
        {
            const double at = a + i * step;
            const int k = (int) at;
            const float f = (float) (at - k);
            float v = 0.0f;
            for (int s = from; s < to; ++s)
            {
                const auto& x = in->channels[s];
                auto p = [&] (int j) { return x[(size_t) std::clamp (j, a, b - 1)]; };
                const float y0 = p (k - 1), y1 = p (k), y2 = p (k + 1), y3 = p (k + 2);
                const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                v += (((c3 * f + c2) * f + c1) * f + y1) / (float) (to - from);
            }
            o.push_back (v);
        }
    }
    joined.numFrames = d.numFrames + length;

    auto st = stateOf (d);
    EditZone z;
    z.start = d.numFrames;
    z.end = joined.numFrames;
    z.strength = strength;
    float nearest = -1.0f;
    for (const auto& other : st.zones)
        if (nearest < 0.0f || std::abs (other.strength - strength) < std::abs (nearest - strength))
            nearest = other.strength;
    double want = 0.0;
    int count = 0;
    for (const auto& other : st.zones)
        if (other.strength == nearest)
        {
            want += loudness (d, other.start, other.end);
            ++count;
        }
    if (const double is = loudness (joined, z.start, z.end); count > 0 && want > 0.0 && is > 0.0)
    {
        float peak = 1.0e-6f;
        for (int c = 0; c < joined.numChannels; ++c)
            for (int i = z.start; i < z.end; ++i)
                peak = std::max (peak, std::abs (joined.channels[c][(size_t) i]));
        z.gainDb = (float) (20.0 * std::log10 (std::min (want / count / is, 0.98 / peak)));
    }
    st.zones.push_back (z);
    return renderEdit (joined, st, d.id);
}

std::unique_ptr<SampleData> withStrength (const SampleData& d, int zone, float strength)
{
    auto st = stateOf (d);
    if (zone < 0 || zone >= (int) st.zones.size())
        return nullptr;
    st.zones[(size_t) zone].strength = strength;
    return renderEdit (d, st, d.id);
}

std::unique_ptr<SampleData> without (const SampleData& d, int zone)
{
    const bool had = ! d.strengths.empty();
    auto st = stateOf (d);
    if (st.zones.size() < 2 || zone < 0 || zone >= (int) st.zones.size())
        return nullptr;
    st.zones.erase (st.zones.begin() + zone);
    if (! had)
        for (auto& z : st.zones)
            z.strength = -1.0f;
    return renderEdit (d, st, d.id);
}
} // namespace jung::recordings
