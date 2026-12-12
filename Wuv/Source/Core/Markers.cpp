#include "Markers.h"

namespace wuv
{
void sortMarkers (Markers& m)
{
    std::stable_sort (m.begin(), m.end(), [] (const Marker& a, const Marker& b)
    {
        return a.position != b.position ? a.position < b.position : a.length < b.length;
    });
}

int nextMarkerId (const Markers& m)
{
    int id = 0;
    for (const auto& x : m) id = std::max (id, x.id);
    return id + 1;
}

Markers markersAfterEdit (const Markers& in, std::int64_t start, std::int64_t removed, std::int64_t inserted, bool scaleInside)
{
    const std::int64_t delta = inserted - removed;
    const std::int64_t editEnd = start + removed;
    auto map = [&] (std::int64_t p) -> std::int64_t
    {
        if (p <= start) return p;               // before the edit (a marker right at its start stays there)
        if (p >= editEnd) return p + delta;     // after it: moves with the audio
        if (removed == inserted) return p;      // inside, same length (processing): stays
        if (scaleInside) return start + (std::int64_t) std::llround ((double) (p - start) * (double) inserted / (double) removed);
        return start + std::min (p - start, inserted);   // inside, shortened: the nearest point that still exists
    };
    Markers out;
    for (auto m : in)
    {
        if (m.isRegion())
        {
            const std::int64_t newStart = map (m.position), newEnd = map (m.end());
            m.position = newStart;
            m.length = std::max<std::int64_t> (0, newEnd - newStart);
        }
        else
            m.position = map (m.position);
        out.push_back (m);
    }
    sortMarkers (out);
    return out;
}

Markers markersAfterCrop (const Markers& in, std::int64_t start, std::int64_t length)
{
    Markers out;
    for (auto m : in)
    {
        const std::int64_t a = std::max (m.position, start), b = std::min (m.isRegion() ? m.end() : m.position, start + length);
        if (m.isRegion() ? b <= a : (m.position < start || m.position > start + length)) continue;
        m.position = a - start;
        m.length = m.isRegion() ? b - a : 0;
        out.push_back (m);
    }
    sortMarkers (out);
    return out;
}

Markers markersScaled (const Markers& in, double ratio)
{
    Markers out = in;
    for (auto& m : out)
    {
        const std::int64_t end = (std::int64_t) std::llround ((double) m.end() * ratio);
        m.position = (std::int64_t) std::llround ((double) m.position * ratio);
        m.length = m.length > 0 ? std::max<std::int64_t> (1, end - m.position) : 0;
    }
    return out;
}

std::string defaultMarkerName (const Markers& m, bool region)
{
    int n = 1;
    for (const auto& x : m) if (x.isRegion() == region) ++n;
    return (region ? "Region " : "Marker ") + std::to_string (n);
}

} // namespace wuv
