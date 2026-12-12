#include "Ranges.h"
#include "Text.h"

namespace wuv
{
Buffer joinRanges (const Buffer& audio, const std::vector<Selection>& ranges)
{
    std::int64_t total = 0;
    for (const auto& r : ranges) total += r.length();
    Buffer out (audio.numChannels(), (int) total);
    std::int64_t at = 0;
    for (const auto& r : ranges)
    {
        for (int c = 0; c < audio.numChannels(); ++c) out.copyIn (c, (int) at, audio, c, (int) r.start, (int) r.length());
        at += r.length();
    }
    return out;
}

bool processRanges (AudioDocument& d, const std::string& name, const std::vector<Selection>& ranges,
                    const std::function<void (Buffer&, int)>& fn)
{
    if (ranges.empty()) return false;
    // one edit spanning from the first range to the last; the audio between them is untouched
    const std::int64_t spanStart = ranges.front().start, spanEnd = ranges.back().end;
    Buffer span = copyRange (d.audio(), spanStart, spanEnd - spanStart);
    for (const auto& r : ranges)
    {
        Buffer part = copyRange (span, r.start - spanStart, r.length());
        fn (part, r.channelMask);
        for (int c = 0; c < span.numChannels(); ++c)
            if (r.channelMask == -1 || ((r.channelMask >> c) & 1))
                span.copyIn (c, (int) (r.start - spanStart), part, c, 0, (int) std::min<std::int64_t> (r.length(), part.numFrames()));
    }
    const auto keepSel = d.selection;
    const auto keepExtras = d.extraRanges();
    const bool done = d.replace (name, spanStart, spanEnd - spanStart, std::move (span), keepSel);
    d.setExtraRanges (keepExtras);
    return done;
}

bool deleteRanges (AudioDocument& d, const std::string& name, const std::vector<Selection>& ranges)
{
    if (ranges.empty()) return false;
    const std::int64_t spanStart = ranges.front().start, spanEnd = ranges.back().end;
    // the parts between the ranges, joined
    std::vector<Selection> keep;
    for (size_t i = 0; i + 1 < ranges.size(); ++i)
        if (ranges[i + 1].start > ranges[i].end) keep.push_back ({ ranges[i].end, ranges[i + 1].start, -1 });
    Buffer rest = joinRanges (d.audio(), keep);
    // markers: each removed part from the last to the first, so the earlier positions still hold
    Markers m = d.markers();
    for (auto it = ranges.rbegin(); it != ranges.rend(); ++it) m = markersAfterEdit (m, it->start, it->length(), 0);
    return d.replace (name, spanStart, spanEnd - spanStart, std::move (rest), { spanStart, spanStart, -1 }, false, m);
}

void regionsFromRanges (AudioDocument& d, const std::vector<Selection>& ranges)
{
    auto m = d.markers();
    for (const auto& r : ranges) m.push_back ({ nextMarkerId (m), r.start, r.length(), defaultMarkerName (m, true) });
    d.setMarkers (ranges.size() > 1 ? "Add Regions" : "Add Region", std::move (m));
}
} // namespace wuv
