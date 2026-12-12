#include "EdgeClicks.h"
#include "Markers.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace wuv
{
namespace
{
constexpr double sliceSeconds = 0.01;
float toDb (double power) { return (float) (10.0 * std::log10 (power + 1.0e-20)); }

struct Slice { float rms = -200.0f, peak = -200.0f; };

// 10 ms slices of the loudest channel, from one edge inwards (`fromEnd`: the last one first), over `length` samples
std::vector<Slice> slicesFrom (const Buffer& b, std::int64_t length, int hop, bool fromEnd)
{
    const std::int64_t n = b.numFrames();
    std::vector<Slice> out;
    for (std::int64_t s = 0; s + hop <= length; s += hop)
    {
        double e = 0, p = 0;
        for (int k = 0; k < hop; ++k)
        {
            const std::int64_t i = fromEnd ? n - 1 - (s + k) : s + k;
            float v = 0.0f;
            for (int c = 0; c < b.numChannels(); ++c) v = std::max (v, std::abs (b.sampleAt (c, (int) i)));
            e += (double) v * v;
            p = std::max (p, (double) v);
        }
        out.push_back ({ toDb (e / hop), toDb (p * p) });
    }
    return out;
}

std::int64_t cutAt (const Buffer& b, int hop, float voiceDb, bool fromEnd)
{
    const std::int64_t window = std::min<std::int64_t> ((std::int64_t) (2.0 * hop / sliceSeconds), b.numFrames() / 3);
    const auto f = slicesFrom (b, window, hop, fromEnd);
    std::vector<float> live;
    for (const auto& s : f) if (s.rms > -100.0f) live.push_back (s.rms);
    if (live.size() < 10) return 0;                         // (digital silence)
    std::sort (live.begin(), live.end());
    // the quietest tenth (1.0.18: the quieter fifth landed on a key's rattle when the voice filled most of the 2 s -
    // Hobbit's start read -70 instead of -78, so the rattle passed for room tone)
    const float room = live[live.size() / 10];
    if (room > -55.0f) return 0;                            // a noisy room or music: left alone
    const int n = (int) f.size();
    const float loud = std::max (room + 20.0f, voiceDb - 25.0f);
    int voice = n;                                          // (none within 2 s: all of it may go, up to the noise)
    for (int i = 0; i + 2 < n; ++i)
        if (f[(size_t) i].rms >= loud && f[(size_t) i + 1].rms >= loud && f[(size_t) i + 2].rms >= loud) { voice = i; break; }
    const int lead = 15, edgeOnly = 50;                     // 150 ms kept next to the voice; clicks within 0.5 s of the edge
    int click = -1;
    for (int i = 1; i < std::min (voice - lead, edgeOnly); ++i)
        if (f[(size_t) i].peak >= room + 18.0f && f[(size_t) i].peak - f[(size_t) i - 1].peak >= 10.0f) click = i;
    if (click < 0) return 0;
    auto settled = [&] (int i)   // 100 ms whose average is within 4 dB of the room
    {
        double e = 0;
        for (int q = 0; q < 10; ++q) e += std::pow (10.0, f[(size_t) (i + q)].rms / 10.0);
        return toDb (e / 10.0) <= room + 4.0f;
    };
    int j = click + 1;
    while (j + 10 < voice - lead && ! settled (j)) ++j;
    if (j + 10 >= voice - lead) return 0;                   // its noise runs into the voice: left alone
    // (1.0.18, the owner: after Max the ends weren't clean) the gap between the click and the voice may hold more - a
    // hand reaching for the key - faint, but a loud chain lifts it ~30 dB. From the voice outwards: sounds (10 dB over
    // the room) less than `lead` apart belong with the voice (a breath out right after the last word: cutting into it
    // ended the file abruptly); the first one separated from them by `lead` of quiet room is the hand or the key -
    // the cut goes just past it, keeping that quiet stretch
    int attached = voice;   // the outermost slice belonging with the voice
    for (int i = voice - 1; i >= j; --i)
    {
        if (f[(size_t) i].rms < room + 10.0f) continue;
        if (attached - i - 1 >= lead) return (std::int64_t) std::min (i + 3, voice - lead) * hop;   // detached: past it
        attached = i;
    }
    if (attached - (j + 2) < 5) return 0;   // (the voice's own sounds reach the click's noise: no quiet place to cut)
    return (std::int64_t) std::min (j + 2, voice - lead) * hop;
}
} // namespace

std::string EdgeTrim::text (double rate) const
{
    auto secs = [rate] (std::int64_t n) { const double s = (double) n / rate; char buf[32]; std::snprintf (buf, sizeof buf, "%.2f s", s); return std::string (buf); };
    std::string what;
    if (start > 0) what = "the first " + secs (start);
    if (end > 0) what += (what.empty() ? "" : " and ") + std::string ("the last ") + secs (end);
    return "Cut " + what + ": the click of starting / stopping the recording (a key or a mouse) and its noise, up to the "
           "room tone before the voice. Undo (Cmd-Z) puts it back.";
}

EdgeTrim findEdgeClicks (const Buffer& b, double rate)
{
    EdgeTrim t;
    const int hop = std::max (1, (int) std::lround (rate * sliceSeconds));
    if (b.numFrames() < (std::int64_t) hop * 60 || rate <= 0) return t;   // (under 0.6 s: nothing to tell apart)
    // the voice's level: the 90th percentile of the whole file's 10 ms slices
    const auto all = slicesFrom (b, b.numFrames(), hop, false);
    std::vector<float> levels;
    for (const auto& s : all) levels.push_back (s.rms);
    std::sort (levels.begin(), levels.end());
    const float voice = levels[(size_t) (levels.size() * 0.9)];
    t.start = cutAt (b, hop, voice, false);
    t.end = cutAt (b, hop, voice, true);
    if (t.start + t.end >= b.numFrames() / 2) t = {};       // (never most of a file)
    return t;
}

Buffer withoutEdges (const Buffer& b, const EdgeTrim& t, double rate)
{
    const std::int64_t length = b.numFrames() - t.start - t.end;
    Buffer out (b.numChannels(), (int) std::max<std::int64_t> (0, length));
    for (int c = 0; c < b.numChannels(); ++c) out.copyIn (c, 0, b, c, (int) t.start, (int) length);
    const std::int64_t fade = std::min<std::int64_t> (length / 4, (std::int64_t) (rate * 0.005));
    for (std::int64_t i = 0; i < fade; ++i)
    {
        const float g = (float) i / (float) fade;
        for (int c = 0; c < out.numChannels(); ++c)
        {
            if (t.start > 0) out.setSampleAt (c, (int) i, out.sampleAt (c, (int) i) * g);
            if (t.end > 0) out.setSampleAt (c, (int) (length - 1 - i), out.sampleAt (c, (int) (length - 1 - i)) * g);
        }
    }
    return out;
}

EdgeTrim trimEdgeClicks (AudioDocument& doc)
{
    const auto t = findEdgeClicks (doc.audio(), doc.sampleRate());
    if (! t.any()) return t;
    const std::int64_t length = doc.audio().numFrames() - t.start - t.end;
    doc.replaceAll ("Trim Start / Stop Clicks", withoutEdges (doc.audio(), t, doc.sampleRate()), doc.sampleRate(), Selection {},
                    markersAfterCrop (doc.markers(), t.start, length));
    return t;
}
} // namespace wuv
