#include "TwoMics.h"
#include "Basics.h"
#include "Text.h"
#include "Analysis.h"
#include <algorithm>
#include <cmath>

namespace wuv
{
namespace
{
float levelDb (double power) { return power > 1e-20 ? (float) (10.0 * std::log10 (power)) : -200.0f; }

float percentile (std::vector<float> v, double p)
{
    if (v.empty()) return -200.0f;
    std::sort (v.begin(), v.end());
    return v[(size_t) std::clamp (p * (double) (v.size() - 1), 0.0, (double) v.size() - 1)];
}

std::string db (float v) { return std::to_string ((int) std::lround (v)) + " dB"; }
std::string seconds (double s) { return text::fixed (s, s < 10 ? 1 : 0) + " s"; }
} // namespace

const Spans*& currentVoiceSpans()
{
    thread_local const Spans* s = nullptr;
    return s;
}

TwoMicFinding findTwoMics (const Buffer& in, double rate, std::int64_t start, std::int64_t length)
{
    if (length < 0) length = in.numFrames() - start;
    const float ownOverSpillDb = 10.0f;   // a side's own voice: this much louder than the other voice's spill
    TwoMicFinding f;
    if (in.numChannels() != 2) { f.why = "Not stereo."; return f; }
    const int frame = std::max (1, (int) std::lround (rate * f.frameSeconds));
    const int frames = (int) (std::clamp<std::int64_t> (length, 0, in.numFrames() - start) / frame);
    f.frameSamples = frame;
    if (frames < 300) { f.why = "Too short to tell (under 3 s)."; return f; }

    std::array<std::vector<float>, 2> lv;
    for (int c = 0; c < 2; ++c)
    {
        lv[(size_t) c].resize ((size_t) frames);
        const float* p = in.readChannel (c) + start;
        for (int k = 0; k < frames; ++k)
        {
            double sum = 0.0;
            for (int i = k * frame; i < (k + 1) * frame; ++i) sum += (double) p[i] * p[i];
            lv[(size_t) c][(size_t) k] = (float) (sum / frame);   // (power for now)
        }
        // levels over 50 ms (centred): a single 10 ms slice of spill varies too much with the sounds of the words
        std::vector<float> smooth ((size_t) frames);
        double run = 0.0;
        const int half = 2;
        for (int k = 0; k < frames + half; ++k)
        {
            if (k < frames) run += lv[(size_t) c][(size_t) k];
            if (k - 2 * half - 1 >= 0) run -= lv[(size_t) c][(size_t) (k - 2 * half - 1)];
            const int at = k - half;
            if (at < 0) continue;
            const int from = std::max (0, at - half), to = std::min (frames - 1, at + half);
            smooth[(size_t) at] = levelDb (std::max (0.0, run) / (to - from + 1));
        }
        lv[(size_t) c] = std::move (smooth);
    }
    for (int c = 0; c < 2; ++c)
    {
        std::vector<float> sounding;
        for (float v : lv[(size_t) c]) if (v > -100.0f) sounding.push_back (v);
        f.roomDb[(size_t) c] = sounding.size() < 100 ? -200.0f : percentile (sounding, 0.10);
    }
    const auto& L = lv[0];
    const auto& R = lv[1];
    const float activeFrom = std::max (f.roomDb[0], f.roomDb[1]) + 10.0f;
    int active = 0;
    std::array<int, 2> lead {};
    for (int k = 0; k < frames; ++k)
    {
        if (std::max (L[(size_t) k], R[(size_t) k]) < activeFrom) continue;
        ++active;
        const float d = L[(size_t) k] - R[(size_t) k];
        if (d > 10.0f && L[(size_t) k] > f.roomDb[0] + 10.0f) ++lead[0];
        if (d < -10.0f && R[(size_t) k] > f.roomDb[1] + 10.0f) ++lead[1];
    }
    for (int c = 0; c < 2; ++c) f.leadSeconds[(size_t) c] = lead[(size_t) c] * f.frameSeconds;
    const bool takeTurns = active > 0
        && f.leadSeconds[0] >= 2.0 && f.leadSeconds[1] >= 2.0
        && lead[0] >= 0.02 * active && lead[1] >= 0.02 * active;
    if (! takeTurns)
    {
        f.why = "Not two microphones, one per side: the left side led clearly for " + seconds (f.leadSeconds[0])
              + ", the right for " + seconds (f.leadSeconds[1]) + " (each needs 2 s or more).";
        return f;
    }

    // the spill: where the other side is loud (its loudest fifth while talking), how far under it this side is
    for (int c = 0; c < 2; ++c)
    {
        const auto& me = lv[(size_t) c];
        const auto& other = lv[(size_t) (1 - c)];
        std::vector<float> otherActive;
        for (int k = 0; k < frames; ++k) if (other[(size_t) k] > f.roomDb[(size_t) (1 - c)] + 15.0f) otherActive.push_back (other[(size_t) k]);
        const float loud = percentile (otherActive, 0.8);
        std::vector<float> diff;
        for (int k = 0; k < frames; ++k)
            if (other[(size_t) k] >= loud) diff.push_back (std::max (me[(size_t) k], f.roomDb[(size_t) c]) - other[(size_t) k]);
        f.spillDb[(size_t) c] = std::min (-6.0f, percentile (diff, 0.5));
    }
    // each side's own voice: louder than the other's spill would make it, and over its room
    for (int c = 0; c < 2; ++c)
    {
        const auto& me = lv[(size_t) c];
        const auto& other = lv[(size_t) (1 - c)];
        auto& own = f.own[(size_t) c];
        own.assign ((size_t) frames, 0);
        std::vector<float> voice;
        for (int k = 0; k < frames; ++k)
        {
            const bool mine = me[(size_t) k] > other[(size_t) k] + f.spillDb[(size_t) c] + ownOverSpillDb && me[(size_t) k] > f.roomDb[(size_t) c] + 12.0f;
            own[(size_t) k] = mine ? 1 : 0;
            if (mine && me[(size_t) k] > f.roomDb[(size_t) c] + 15.0f) voice.push_back (me[(size_t) k]);
        }
        f.voiceDb[(size_t) c] = percentile (voice, 0.9);
        // a lone slice or two isn't a voice: own runs of 50 ms or more
        for (int k = 0; k < frames;)
        {
            if (! own[(size_t) k]) { ++k; continue; }
            int e = k;
            while (e < frames && own[(size_t) e]) ++e;
            if (e - k < 5) std::fill (own.begin() + k, own.begin() + e, (char) 0);
            k = e;
        }
        // turns: own slices joined over gaps under 0.4 s, 50 ms around each, at least 0.2 s long
        const int gap = 40, pad = 5, minLen = 20;
        Spans spans;
        int k = 0;
        while (k < frames)
        {
            if (! own[(size_t) k]) { ++k; continue; }
            int end = k + 1, quiet = 0;
            for (int j = k + 1; j < frames && quiet < gap; ++j)
            {
                if (own[(size_t) j]) { end = j + 1; quiet = 0; }
                else ++quiet;
            }
            if (end - k >= minLen)
                spans.push_back ({ (std::int64_t) std::max (0, k - pad) * frame,
                                   (std::int64_t) std::min (frames, end + pad) * frame });
            k = end;
        }
        for (auto& [a, z] : spans) f.talkSeconds[(size_t) c] += (double) (z - a) / rate;
        f.turns[(size_t) c] = std::move (spans);
    }
    f.found = ! f.turns[0].empty() && ! f.turns[1].empty();
    f.why = f.found ? "Two microphones, one per side: each side leads in turn (the left for " + seconds (f.leadSeconds[0])
                          + ", the right for " + seconds (f.leadSeconds[1]) + ")."
                    : "The sides take turns, but too briefly to treat them apart.";
    return f;
}

std::string TwoMicFinding::text() const
{
    if (! found) return why;
    std::string s = why;
    for (int c = 0; c < 2; ++c)
    {
        s += "\n" + std::string (c == 0 ? "Left" : "Right") + " microphone: voice " + db (voiceDb[(size_t) c]) + ", room "
           + db (roomDb[(size_t) c]) + ", the other voice " + db (-spillDb[(size_t) c]) + " under it here; talks "
           + seconds (talkSeconds[(size_t) c]) + ".";
    }
    return s;
}

void reduceSpill (Buffer& b, const TwoMicFinding& f, std::array<float, 2> depth)
{
    if (! f.found || b.numChannels() != 2) return;
    const int frames = (int) f.own[0].size();
    if (frames == 0 || f.frameSamples <= 0) return;
    // whose turn it is: the person who spoke last (their turns, which bridge the gaps between words)
    std::vector<signed char> turn ((size_t) frames, -1);
    for (int c = 0; c < 2; ++c)
        for (auto& [s, e] : f.turns[(size_t) c])
            for (std::int64_t k = s / f.frameSamples; k < std::min<std::int64_t> (frames, e / f.frameSamples); ++k)
                turn[(size_t) k] = turn[(size_t) k] == -1 ? (signed char) c : (signed char) 2;   // 2: both
    signed char last = -1;
    for (auto& t : turn) { if (t == -1) t = last; else last = t; }
    for (int c = 0; c < 2; ++c)
    {
        const float depthDb = depth[(size_t) c];
        const auto& own = f.own[(size_t) c];
        // target gain per slice: down in the other's turn unless this side spoke in the last 0.25 s or will in 30 ms
        std::vector<float> gainDb ((size_t) frames, 0.0f);
        int lastOwn = -1000;
        std::vector<int> nextOwn ((size_t) frames + 1, 1 << 30);
        for (int k = frames - 1; k >= 0; --k) nextOwn[(size_t) k] = own[(size_t) k] ? k : nextOwn[(size_t) k + 1];
        for (int k = 0; k < frames; ++k)
        {
            if (own[(size_t) k]) lastOwn = k;
            const bool theirs = turn[(size_t) k] == 1 - c;
            const bool mineNear = k - lastOwn <= 25 || nextOwn[(size_t) k] - k <= 3;
            gainDb[(size_t) k] = theirs && ! mineNear ? -depthDb : 0.0f;
        }
        // going down: over 100 ms; going up: at once (it opens 30 ms early)
        const float step = depthDb / 10.0f;
        for (int k = 1; k < frames; ++k)
            gainDb[(size_t) k] = std::max (gainDb[(size_t) k], gainDb[(size_t) k - 1] - step);
        // per sample: joined linearly between the slices' starts
        float* p = b.writeChannel (c);
        const double perFrame = f.frameSamples;   // the slices as found (past them - a tail - the last gain holds)
        const int n = b.numFrames();
        for (int i = 0; i < n; ++i)
        {
            const double pos = i / perFrame;
            const int k = std::min (frames - 1, (int) pos);
            const int k2 = std::min (frames - 1, k + 1);
            const float t = (float) std::clamp (pos - k, 0.0, 1.0);
            const float g = gainDb[(size_t) k] + (gainDb[(size_t) k2] - gainDb[(size_t) k]) * t;
            if (g < -0.001f) p[i] *= std::pow (10.0f, g / 20.0f);
        }
    }
}

const char* spreadName (TwoMicSpread s)
{
    return s == TwoMicSpread::narrow ? "closer together" : s == TwoMicSpread::centre ? "both in the centre" : "as recorded";
}

void narrowVoices (Buffer& b, TwoMicSpread s)
{
    if (s == TwoMicSpread::keep || b.numChannels() != 2) return;
    if (s == TwoMicSpread::centre)   // mono: both sides exactly the same (the owner: podcasts)
    {
        float* l = b.writeChannel (0);
        float* r = b.writeChannel (1);
        const float half = 0.70710678f;   // constant power: a voice alone keeps its loudness
        for (int i = 0; i < b.numFrames(); ++i) l[i] = r[i] = half * (l[i] + r[i]);
        return;
    }
    const double pan = 0.3;
    const double a = (1.0 - pan) * pi / 4.0, z = (1.0 + pan) * pi / 4.0;   // the left voice at -pan, the right at +pan
    const float lToL = (float) std::cos (a), lToR = (float) std::sin (a), rToL = (float) std::cos (z), rToR = (float) std::sin (z);
    float* l = b.writeChannel (0);
    float* r = b.writeChannel (1);
    for (int i = 0; i < b.numFrames(); ++i)
    {
        const float x = l[i], y = r[i];
        l[i] = lToL * x + rToL * y;
        r[i] = lToR * x + rToR * y;
    }
}

namespace
{
class NarrowVoices : public Effect
{
public:
    NarrowVoices() : Effect (narrowVoicesName, {
        { "Voices", {}, 0, 2, 1, 0, { "As recorded", "Closer together", "Both in the centre" }, 0 },
        { "Ceiling", "dBTP", -12, 0, -1, 0, {}, 1 } }) {}
    void prepare (double, int, int) override {}
    void reset() override {}
    void process (fx::Buffer& b) override { narrowVoices (b, spread()); }   // (a preview, if ever: no limiter)
    bool renderWhole (const fx::Buffer& in, double rate, fx::Buffer& out, bool) const override
    {
        out = in;
        narrowVoices (out, spread());
        const float ceiling = get (1);
        if (spread() != TwoMicSpread::keep && truePeakDb (out, 0, out.numFrames(), -1) > ceiling)
            if (auto wall = createEffect ("Brickwall"))
            {
                for (int i = 0; i < (int) wall->params().size(); ++i)
                    if (wall->params()[(size_t) i].name == "Ceiling") wall->set (i, ceiling);
                out = renderEffect (*wall, out, rate, false);
            }
        return true;
    }
    std::string summary() const override { return std::string ("Voices ") + spreadName (spread()); }
    std::string displayName() const override { return spread() == TwoMicSpread::centre ? "Voices to Mono" : narrowVoicesName; }

private:
    TwoMicSpread spread() const { return (TwoMicSpread) std::clamp ((int) std::lround (get (0)), 0, 2); }
};
} // namespace

std::unique_ptr<Effect> createNarrowVoicesEffect (TwoMicSpread spread, float ceilingDb)
{
    auto e = std::make_unique<NarrowVoices>();
    e->set (0, (float) spread);
    e->set (1, std::clamp (ceilingDb, -12.0f, 0.0f));
    return e;
}

std::string TwoMicResult::text() const
{
    // (1.2.2, the owner) the EQ each side got first, then the details
    std::string s = finding.why;
    for (int c = 0; c < 2; ++c)
    {
        s += "\n\nEQ APPLIED - " + std::string (c == 0 ? "LEFT" : "RIGHT") + " MICROPHONE";
        for (const auto& l : eq[(size_t) c]) s += "\n  " + l;
        if (eq[(size_t) c].empty()) s += "\n  none";
    }
    s += "\n\nDETAILS";
    const auto lines = finding.text();
    if (const auto nl = lines.find ('\n'); nl != std::string::npos) s += lines.substr (nl);   // (its first line is `why`)
    s += "\nEach side was treated as its own recording, and the other voice's spill turned down while only one person talks";
    s += spread == TwoMicSpread::keep ? "." : std::string (", and the voices placed ") + spreadName (spread) + " (peaks held under "
                                             + text::fixed (ceilingDb, 1) + " dBTP).";
    for (int c = 0; c < 2; ++c)
        if (! roomReports[(size_t) c].empty())
            s += "\n\n" + std::string (c == 0 ? "LEFT" : "RIGHT") + " MICROPHONE - Room Tone Analysis\n" + roomReports[(size_t) c];
    return s;
}

Buffer spanAudio (const Buffer& b, const Spans* spans)
{
    if (spans == nullptr || spans->empty()) return b;
    std::int64_t total = 0;
    for (auto& [a, z] : *spans) total += std::max<std::int64_t> (0, std::min<std::int64_t> (z, b.numFrames()) - a);
    if (total < 48000) return b;
    Buffer out (b.numChannels(), (int) total);
    std::int64_t at = 0;
    for (auto& [a, z] : *spans)
    {
        const std::int64_t e = std::min<std::int64_t> (z, b.numFrames());
        if (e <= a) continue;
        for (int c = 0; c < b.numChannels(); ++c) out.copyIn (c, (int) at, b, c, (int) a, (int) (e - a));
        at += e - a;
    }
    return out;
}

bool overlapsSpans (const Spans& spans, std::int64_t start, std::int64_t length)
{
    std::int64_t inside = 0;
    for (auto& [a, z] : spans)
    {
        if (a >= start + length) break;
        inside += std::max<std::int64_t> (0, std::min (z, start + length) - std::max (a, start));
    }
    return inside * 2 > length;
}
} // namespace wuv
