#include "Breaths.h"
#include "Progress.h"
#include <EffectsCore/Dsp.h>
#include <EffectsCore/Restoration.h>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <numeric>
#include <sstream>

namespace wuv
{
namespace
{
constexpr double hopSeconds = 0.01;

struct Frame
{
    float db = -120.0f;       // level of the 10 ms slice
    float pitch = 0.0f;       // 0..1: how clearly it repeats at a voice's pitch (80-400 Hz)
    float low = 0.0f, mid = 0.0f, high = 0.0f;   // share of its energy under 500 Hz, 1-6 kHz, over 6 kHz
    float flat = 0.0f;        // spectral flatness 200 Hz - 8 kHz: ~0.01 for a voice (even creaky), more for noise
};

float toDb (double power) { return (float) (10.0 * std::log10 (power + 1.0e-20)); }

// Everything under ~60 Hz taken out, with no phase change (each pass runs forwards, then backwards: the two shifts
// cancel), so the result can be cross-faded with the original without any phasing. Voices have next to nothing down
// there (even a low voice's pitch is over 80 Hz); a breath blowing on the microphone has almost all its energy there.
constexpr double rumbleHz = 60.0;
void removeRumble (Buffer& b, double rate)
{
    const auto c = fx::Biquad::highPass (rate, rumbleHz);
    const int64 n = b.numFrames();
    for (int ch = 0; ch < b.numChannels(); ++ch)
        for (int pass = 0; pass < 2; ++pass)
        {
            fx::BiquadFilter f;
            f.set (c);
            for (int64 i = 0; i < n; ++i) b.setSampleAt (ch, (int) i, f.process (b.sampleAt (ch, (int) i)));
            f.reset();
            for (int64 i = n - 1; i >= 0; --i) b.setSampleAt (ch, (int) i, f.process (b.sampleAt (ch, (int) i)));
        }
}

// The audio, mixed to one channel, measured every 10 ms (`levelsOnly`: just the level)
std::vector<Frame> measureFrames (const Buffer& in, double rate, bool levelsOnly = false)
{
    const int hop = std::max (1, (int) std::lround (rate * hopSeconds));
    int order = 9;
    while ((1 << order) < rate * 0.021) ++order;   // ~21 ms windows (1024 at 48 kHz)
    const int size = 1 << order;
    const fx::RealFFT fft (order), fft2 (order + 1);   // fft2: zero-padded, for the autocorrelation
    const auto win = hannSymmetric (size);
    const int channels = in.numChannels();
    const int64 frames = in.numFrames();
    const int lagLo = std::max (2, (int) (rate / 400.0)), lagHi = std::min (size - 2, (int) (rate / 80.0));
    std::vector<float> x ((size_t) size), w ((size_t) size * 2 + 2), a ((size_t) size * 4 + 2);
    std::vector<Frame> out;
    out.reserve ((size_t) (frames / hop + 1));
    for (int64 centre = 0; centre < frames; centre += hop)
    {
        const int64 start = centre - size / 2;
        for (int i = 0; i < size; ++i)
        {
            const int64 p = start + i;
            float v = 0.0f;
            if (p >= 0 && p < frames) for (int c = 0; c < channels; ++c) v += in.sampleAt (c, (int) p);
            x[(size_t) i] = v / (float) channels;
        }
        Frame f;
        double e = 0.0;
        int n = 0;
        for (int i = size / 2 - hop / 2; i < size / 2 + hop / 2; ++i) { e += (double) x[(size_t) i] * x[(size_t) i]; ++n; }
        f.db = toDb (e / std::max (1, n));
        if (f.db < -100.0f || levelsOnly) { out.push_back (f); continue; }   // digital silence (or nearly): nothing more to learn

        // pitch strength: the autocorrelation (zero-padded FFT of the plain slice), each lag corrected for its overlap
        std::fill (a.begin(), a.end(), 0.0f);
        for (int i = 0; i < size; ++i) a[(size_t) i] = x[(size_t) i];
        fft2.forward (a.data());
        for (int b = 0; b <= size; ++b)
        {
            const float re = a[2 * (size_t) b], im = a[2 * (size_t) b + 1];
            a[2 * (size_t) b] = re * re + im * im;
            a[2 * (size_t) b + 1] = 0.0f;
        }
        fft2.inverse (a.data());
        const double r0 = a[0];
        double best = 0.0;
        if (r0 > 0.0)
            for (int lag = lagLo; lag <= lagHi; ++lag)
                best = std::max (best, (double) a[(size_t) lag] / r0 * (double) size / (double) (size - lag));
        f.pitch = (float) std::clamp (best, 0.0, 1.0);

        // where the energy sits
        for (int i = 0; i < size; ++i) w[(size_t) i] = x[(size_t) i] * win[(size_t) i];
        std::fill (w.begin() + size, w.end(), 0.0f);
        fft.forward (w.data());
        double low = 0, mid = 0, high = 0, tot = 0, logSum = 0, sum = 0;
        int bands = 0;
        for (int b = 1; b <= size / 2; ++b)
        {
            const double hz = b * rate / size;
            const double p = (double) w[2 * (size_t) b] * w[2 * (size_t) b] + (double) w[2 * (size_t) b + 1] * w[2 * (size_t) b + 1];
            tot += p;
            if (hz >= 200 && hz < 8000) { logSum += std::log (p + 1.0e-24); sum += p + 1.0e-24; ++bands; }
            if (hz < 500) low += p;
            else if (hz >= 1000 && hz < 6000) mid += p;
            else if (hz >= 6000) high += p;
        }
        if (tot > 0) { f.low = (float) (low / tot); f.mid = (float) (mid / tot); f.high = (float) (high / tot); }
        if (bands > 0 && sum > 0) f.flat = (float) (std::exp (logSum / bands) / (sum / bands));
        out.push_back (f);
    }
    return out;
}

float percentileOf (std::vector<float> v, double p)
{
    if (v.empty()) return -120.0f;
    std::sort (v.begin(), v.end());
    return v[(size_t) std::clamp ((double) (v.size() - 1) * p, 0.0, (double) (v.size() - 1))];
}

// the room: the power average of the quietest tenth of the slices that aren't digital silence
float roomLevel (const std::vector<Frame>& frames)
{
    std::vector<float> db;
    for (const auto& f : frames) if (f.db > -100.0f) db.push_back (f.db);
    if (db.size() < frames.size() / 4) return -120.0f;   // mostly digital silence: a gated recording
    std::sort (db.begin(), db.end());
    const size_t n = std::max<size_t> (1, db.size() / 10);
    double p = 0;
    for (size_t i = 0; i < n; ++i) p += std::pow (10.0, db[i] / 10.0);
    return toDb (p / (double) n);
}

struct Run { int from = 0, to = 0; };   // slices [from, to)

// runs of `yes` slices, joining gaps of up to `gap` slices
std::vector<Run> runsOf (const std::vector<bool>& yes, int gap)
{
    std::vector<Run> runs;
    int i = 0;
    const int n = (int) yes.size();
    while (i < n)
    {
        if (! yes[(size_t) i]) { ++i; continue; }
        Run r { i, i + 1 };
        int j = i + 1, lastYes = i;
        while (j < n && j - lastYes <= gap + 1)
        {
            if (yes[(size_t) j]) lastYes = j;
            ++j;
        }
        r.to = lastYes + 1;
        runs.push_back (r);
        i = r.to;
    }
    return runs;
}
} // namespace

int BreathFindings::breaths() const { return (int) std::count_if (events.begin(), events.end(), [] (const auto& e) { return e.breath && ! e.thump; }); }
int BreathFindings::thumps() const { return (int) std::count_if (events.begin(), events.end(), [] (const auto& e) { return e.thump; }); }
int BreathFindings::mouthNoises() const { return (int) events.size() - breaths() - thumps(); }

std::string BreathFindings::markedText() const
{
    std::vector<std::string> parts;
    auto add = [&] (int count, const char* one, const char* many) { if (count > 0) parts.push_back (std::to_string (count) + " " + (count == 1 ? one : many)); };
    add (breaths(), "breath", "breaths");
    add (mouthNoises(), "mouth noise", "mouth noises");
    add (thumps(), "thump (a breath on the microphone)", "thumps (breaths on the microphone)");
    if (parts.empty()) return "Nothing found to treat";
    std::string s = "Marked " + parts[0];
    for (size_t i = 1; i < parts.size(); ++i) s += (i + 1 == parts.size() ? " and " : ", ") + parts[i];
    return s + " (regions; Undo removes them)";
}

std::string BreathFindings::text (const std::string& treatment) const
{
    std::ostringstream s;
    if (! measured) return "Not run yet.";
    s << "Breaths: " << breaths() << " found";
    if (mouthNoises() > 0) s << "; mouth noises (swallows, smacks, clicks): " << mouthNoises();
    if (thumps() > 0) s << "; breaths hitting the microphone (low thumps): " << thumps();
    if (! treatment.empty() && ! events.empty()) s << "; " << treatment;
    s << ". Room tone " << (roomDb < -100.0f ? std::string ("silent (gated)") : std::to_string ((int) std::lround (roomDb)) + " dB")
      << ", voice " << (int) std::lround (voiceDb) << " dB.";
    if (events.empty()) s << "\nNothing to do: no breaths stand out in the pauses.";
    return s.str();
}

BreathFindings findBreaths (const Buffer& in, double rate, const BreathOptions& o)
{
    BreathFindings out;
    out.measured = true;
    if (in.numFrames() <= 0 || rate <= 0) return out;
    // measured as it is, except the slices that are mostly rumble (a breath blowing on the microphone: 6 dB more with
    // the band under 60 Hz than without, and 12 dB over the room): those are measured without it, so they don't pass
    // for loud speech and hide the breath around them
    Buffer clean = in;
    removeRumble (clean, rate);
    const auto raw = measureFrames (in, rate);
    const auto cleanFrames = measureFrames (clean, rate);
    auto frames = raw;
    const int n = (int) frames.size();
    const float rawRoom = std::max (roomLevel (raw), -90.0f);
    std::vector<bool> rumbly ((size_t) n, false);
    for (int i = 0; i < n; ++i)
        if (raw[(size_t) i].db >= cleanFrames[(size_t) i].db + 6.0f && raw[(size_t) i].db >= rawRoom + 12.0f)
        {
            rumbly[(size_t) i] = true;
            frames[(size_t) i] = cleanFrames[(size_t) i];
        }
    // a huff (1.0.10): noise-like (a voice, even a creaky one, isn't), no pitch, next to nothing in the consonants'
    // bands - a hard breath out: not speech, even loud, and part of a breath
    auto huff = [&] (const Frame& f) { return f.flat >= 0.04f && f.pitch < 0.6f && f.mid < 0.4f && f.high < 0.1f; };
    const int hop = std::max (1, (int) std::lround (rate * hopSeconds));
    const float room = roomLevel (frames);
    out.roomDb = room;
    const float floorDb = std::max (room, -90.0f);   // (a gated recording: compare with a very quiet room)

    // the voice: the louder voiced slices
    std::vector<float> voiced;
    for (const auto& f : frames) if (f.pitch >= 0.75f && f.db >= floorDb + 15.0f) voiced.push_back (f.db);
    out.voiceDb = voiced.empty() ? percentileOf ([&] { std::vector<float> v; for (auto& f : frames) v.push_back (f.db); return v; }(), 0.95) : percentileOf (voiced, 0.9);
    const float voice = out.voiceDb;
    if (voice - floorDb < 20.0f) return out;   // no clear voice over the room: nothing can be told apart safely

    // sensitivity: 0 = only clear breaths, 100 = fainter and shorter ones too
    const float s = std::clamp (o.sensitivity, 0.0f, 100.0f) / 100.0f;
    const float midShare = 0.45f - 0.15f * s;            // 45 % .. 30 % of the energy between 1 and 6 kHz
    const float maxPitch = 0.55f + 0.15f * s;            // weak pitch
    const float overRoom = 9.0f - 5.0f * s;              // 9 .. 4 dB over the room
    const int minBreath = (int) std::lround ((0.12 - 0.06 * s) / hopSeconds);   // 120 .. 60 ms
    const int maxEvent = (int) std::lround (1.2 / hopSeconds);
    const int guard = (int) std::lround (speechGuardMs / 1000.0 / hopSeconds);

    // speech: voiced slices over the room (1.0.10: not a thump's - its rumble repeats like a weak voice), and anything
    // near the voice's level except a huff; then the guard around it
    // near the voice's level counts when it lasts 20 ms or more, or has a consonant's energy (a single loud low slice
    // between huffs is the breath's peak)
    std::vector<bool> speech ((size_t) n, false), guarded ((size_t) n, false), loud ((size_t) n, false);
    for (int i = 0; i < n; ++i) loud[(size_t) i] = frames[(size_t) i].db >= voice - 12.0f && ! huff (frames[(size_t) i]);
    for (int i = 0; i < n; ++i)
    {
        const auto& f = frames[(size_t) i];
        // (a lone loud slice with a consonant's energy - over 1 kHz - is speech: a "sh" at a word's end)
        const bool lasting = loud[(size_t) i] && ((i > 0 && loud[(size_t) i - 1]) || (i + 1 < n && loud[(size_t) i + 1]) || f.mid + f.high >= 0.3f);
        // (1.0.10) and a tonal sound well over the room with a weak pitch - a creaky ("fried") word ending: a breath is
        // never that tonal
        const bool creaky = ! rumbly[(size_t) i] && f.flat <= 0.01f && f.db >= floorDb + 25.0f;
        speech[(size_t) i] = (! rumbly[(size_t) i] && f.pitch >= 0.75f && f.db >= floorDb + 12.0f) || lasting || creaky;
    }
    {   // tonal and 15 dB over the room for 30 ms (flatness <= 0.01) or 50 ms (<= 0.02): a voice - hummed, creaky (even
        // under 80 Hz, where no pitch is measured), in a noisy room - never a breath's middle
        for (const auto& [limit, slices] : { std::pair<float, int> { 0.01f, 3 }, std::pair<float, int> { 0.02f, 5 } })
        {
            std::vector<bool> tonal ((size_t) n, false);
            for (int i = 0; i < n; ++i) tonal[(size_t) i] = ! rumbly[(size_t) i] && frames[(size_t) i].flat <= limit && frames[(size_t) i].db >= floorDb + 15.0f;
            for (const auto& r : runsOf (tonal, 0))
                if (r.to - r.from >= slices) for (int k = r.from; k < r.to; ++k) speech[(size_t) k] = true;
        }
    }
    {   // (1.0.11, the owner: the "th" ending "breathe" was cut short) a hissy sound - a fricative: "th", "s", "f", "sh"
        // - running straight on from a word, either way, is part of it: up to 250 ms, starting within 60 ms of the word
        // (its vowel fading), until 4 slices in a row aren't hissy (where a breath takes over the sound turns darker)
        // (hissy: 30 % or more over 6 kHz - the owner's "th" is mostly 34-55 %; breaths, even hissy ones, mostly < 30 %)
        auto hissy = [&] (const Frame& f) { return f.high >= 0.3f && f.mid + f.high >= 0.5f && f.db >= floorDb + 6.0f; };
        const int reach = (int) std::lround (0.25 / hopSeconds);
        const auto wordsOnly = speech;
        std::vector<bool> hissTail ((size_t) n, false);
        for (int i = 0; i < n; ++i)
        {
            if (! wordsOnly[(size_t) i]) continue;
            for (int dir : { 1, -1 })
            {
                const int next = i + dir;
                if (next < 0 || next >= n || wordsOnly[(size_t) next]) continue;   // (only from a word's edge)
                int misses = 0;
                bool started = false;
                for (int k = next, steps = 0; k >= 0 && k < n && steps < reach && ! wordsOnly[(size_t) k]; k += dir, ++steps)
                {
                    if (hissy (frames[(size_t) k])) { speech[(size_t) k] = hissTail[(size_t) k] = true; misses = 0; started = true; }
                    else if (++misses >= (started ? 4 : 7)) break;
                }
            }
        }
        for (const auto& r : runsOf (hissTail, 2))
            out.hissyEdges.push_back ({ std::max<int64> (0, (int64) r.from * hop - hop / 2), std::min<int64> (in.numFrames(), (int64) r.to * hop - hop / 2) });
    }
    for (int i = 0; i < n; ++i)
        if (speech[(size_t) i])
            for (int k = std::max (0, i - guard); k <= std::min (n - 1, i + guard); ++k) guarded[(size_t) k] = true;

    auto extend = [&] (Run r)
    {   // out to where the sound is back at the room (at most 150 ms each way), never into the guard
        const int reach = (int) std::lround (0.15 / hopSeconds);
        for (int k = 0; k < reach && r.from > 0 && ! guarded[(size_t) r.from - 1] && frames[(size_t) r.from - 1].db > floorDb + 3.0f; ++k) --r.from;
        for (int k = 0; k < reach && r.to < n && ! guarded[(size_t) r.to] && frames[(size_t) r.to].db > floorDb + 3.0f; ++k) ++r.to;
        return r;
    };

    std::vector<bool> taken ((size_t) n, false);
    std::vector<bool> breathy ((size_t) n, false);
    for (int i = 0; i < n; ++i)
    {
        const auto& f = frames[(size_t) i];
        // airy: most of it between 1 and 6 kHz (and less over 6 kHz: not an "s"); or (1.0.10, the quick breath at 3.6 s
        // of the owner's test) clearly noise-like with little over 6 kHz, wherever the rest sits
        const bool airy = f.pitch < maxPitch && ((f.mid >= midShare && f.mid > f.high) || (f.flat >= 0.1f && f.high < 0.3f))
                          && f.db >= floorDb + overRoom && f.db <= voice - 10.0f;
        const bool hardOut = huff (f) && f.db >= floorDb + 20.0f && f.db <= voice - 3.0f;
        breathy[(size_t) i] = ! guarded[(size_t) i] && (airy || hardOut);
    }
    for (auto r : runsOf (breathy, 3))
    {
        int count = 0;
        for (int k = r.from; k < r.to; ++k) count += breathy[(size_t) k] ? 1 : 0;
        if (count < minBreath) continue;
        r = extend (r);
        if (r.to - r.from > maxEvent) continue;   // (too long for a breath: leave it)
        BreathEvent e { (int64) r.from * hop - hop / 2, (int64) r.to * hop - hop / 2, true, -120.0f };
        for (int k = r.from; k < r.to; ++k) { e.levelDb = std::max (e.levelDb, frames[(size_t) k].db); taken[(size_t) k] = true; }
        if (! out.events.empty() && out.events.back().end >= e.start)   // (1.0.10) overlapping the last one: one breath
        {
            out.events.back().end = std::max (out.events.back().end, e.end);
            out.events.back().levelDb = std::max (out.events.back().levelDb, e.levelDb);
        }
        else
            out.events.push_back (e);
    }
    {   // (1.0.10) a short breath-like burst (40 ms or more) within 150 ms of a breath, with no speech between: the same
        // breath sequence (a quick breath out before an inhale) - one event, so the treatment doesn't stop half-way
        const int near = (int) std::lround (0.15 / hopSeconds);
        for (auto r : runsOf (breathy, 3))
        {
            int count = 0;
            for (int k = r.from; k < r.to; ++k) count += breathy[(size_t) k] ? 1 : 0;
            if (count < 4 || taken[(size_t) r.from]) continue;
            for (auto& e : out.events)
            {
                const int ef = (int) ((e.start + hop / 2) / hop), et = (int) ((e.end + hop / 2) / hop);
                const int from = std::min (ef, r.from), to = std::max (et, r.to);
                if (! e.breath || (r.to < ef - near) || (r.from > et + near)) continue;
                bool clear = true;
                for (int k = from; k < to && clear; ++k) clear = ! guarded[(size_t) k];
                if (! clear) continue;
                const Run joined = extend ({ from, to });
                e.start = std::min (e.start, (int64) joined.from * hop - hop / 2);
                e.end = std::max (e.end, (int64) joined.to * hop - hop / 2);
                for (int k = joined.from; k < joined.to; ++k) { e.levelDb = std::max (e.levelDb, frames[(size_t) k].db); taken[(size_t) k] = true; }
                break;
            }
        }
    }
    if (o.mouthNoises)
    {
        // stricter than breaths: a short sound right between words may be a consonant ("t", "k"), so mouth noises must
        // be 100 ms from any speech and 18 dB under the voice
        const float noiseOver = 14.0f - 6.0f * s;   // 14 .. 8 dB over the room
        const int wideGuard = (int) std::lround (0.1 / hopSeconds);
        std::vector<bool> nearSpeech ((size_t) n, false);
        for (int i = 0; i < n; ++i)
            if (speech[(size_t) i])
                for (int k = std::max (0, i - wideGuard); k <= std::min (n - 1, i + wideGuard); ++k) nearSpeech[(size_t) k] = true;
        std::vector<bool> noise ((size_t) n, false);
        for (int i = 0; i < n; ++i)
        {
            const auto& f = frames[(size_t) i];
            // (1.0.10: a high, clicky sound - a lip smack - may be up to 12 dB under the voice)
            const float limit = f.high >= 0.5f ? voice - 12.0f : voice - 18.0f;
            noise[(size_t) i] = ! nearSpeech[(size_t) i] && ! taken[(size_t) i] && f.pitch < 0.75f && f.db >= floorDb + noiseOver && f.db <= limit;
        }
        for (auto r : runsOf (noise, 1))
        {
            bool clicky = false;   // (1.0.10) a lip smack is short and high: 20 ms is enough then
            for (int k = r.from; k < r.to; ++k) clicky = clicky || (noise[(size_t) k] && frames[(size_t) k].high >= 0.5f);
            if (r.to - r.from < (clicky ? 2 : 3) || r.to - r.from > 40) continue;   // 30 (20) .. 400 ms
            r = extend (r);
            BreathEvent e { (int64) r.from * hop - hop / 2, (int64) r.to * hop - hop / 2, false, -120.0f };
            bool overlaps = false;
            for (int k = r.from; k < r.to; ++k) { e.levelDb = std::max (e.levelDb, frames[(size_t) k].db); overlaps = overlaps || taken[(size_t) k]; }
            if (overlaps) continue;
            for (int k = r.from; k < r.to; ++k) taken[(size_t) k] = true;
            out.events.push_back (e);
        }
    }
    {   // thumps (1.0.10): rumbly slices (a steady rumble raises the room: it isn't one), 30 ms to 1 s, that reach 24 dB
        // over the room and within 24 dB of the voice (fainter low wobbles aren't heard); they may touch speech - only
        // the rumble band is taken out there, the voice has nothing in it
        const float loud = std::max (rawRoom + 24.0f, voice - 24.0f);
        for (auto r : runsOf (rumbly, 2))
        {
            if (r.to - r.from < 3 || r.to - r.from > 100) continue;
            float peak = -120.0f;
            for (int k = r.from; k < r.to; ++k) if (rumbly[(size_t) k]) peak = std::max (peak, raw[(size_t) k].db);
            if (peak < loud) continue;
            r.from = std::max (0, r.from - 3);   // room for the cross-fades, outside the thump
            r.to = std::min (n, r.to + 3);
            BreathEvent e { (int64) r.from * hop - hop / 2, (int64) r.to * hop - hop / 2, false, -120.0f, true };
            for (int k = r.from; k < r.to; ++k) e.levelDb = std::max (e.levelDb, raw[(size_t) k].db);
            out.events.push_back (e);
        }
    }
    out.events.erase (std::remove_if (out.events.begin(), out.events.end(), [&] (const BreathEvent& t)
    {   // a thump inside a breath: the room tone replaces it anyway
        return t.thump && std::any_of (out.events.begin(), out.events.end(), [&] (const BreathEvent& b) { return ! b.thump && b.start <= t.start + hop * 3 && b.end >= t.end - hop * 3; });
    }), out.events.end());
    for (auto& e : out.events) { e.start = std::clamp<int64> (e.start, 0, in.numFrames()); e.end = std::clamp<int64> (e.end, e.start, in.numFrames()); }
    std::sort (out.events.begin(), out.events.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    return out;
}

int reduceBreaths (Buffer& audio, double rate, const BreathFindings& found, float keepDb)
{
    int clicks = 0;
    {   // (1.0.12) clicks in the hissy word edges kept as speech (the owner: the "th" of "breathe" came back with a click
        // in it - the tongue on the teeth): rebuilt from the sound around them, only inside those edges
        const int64 pad = (int64) (rate * 0.1);
        for (const auto& [from, to] : found.hissyEdges)
        {
            if (to <= from) continue;
            const int64 a = std::max<int64> (0, from - pad), b = std::min<int64> (audio.numFrames(), to + pad);
            Buffer part (audio.numChannels(), (int) (b - a));
            for (int c = 0; c < audio.numChannels(); ++c)
                for (int64 i = a; i < b; ++i) part.setSampleAt (c, (int) (i - a), audio.sampleAt (c, (int) i));
            if (fx::repairClicks (part, rate, -1, 60.0f, 3.0f, false) <= 0) continue;
            int64 changed = 0;
            for (int c = 0; c < audio.numChannels(); ++c)
                for (int64 i = from; i < to; ++i)
                {
                    const float v = part.sampleAt (c, (int) (i - a));
                    if (v != audio.sampleAt (c, (int) i)) { audio.setSampleAt (c, (int) i, v); ++changed; }
                }
            if (changed > 0) ++clicks;
        }
    }
    if (found.events.empty()) return clicks;
    const int channels = audio.numChannels();
    const int64 total = audio.numFrames();
    const float keep = keepDb <= -100.0f ? 0.0f : std::pow (10.0f, keepDb / 20.0f);
    const bool gated = found.roomDb < -100.0f;

    // thumps first: the rumble band taken out (Reduce keeps its trace), cross-faded in and out over 20 ms - the same
    // sound minus its lowest part, so a plain (linear) cross-fade
    for (const auto& ev : found.events)
    {
        if (! ev.thump || ev.end <= ev.start) continue;
        const int64 pad = (int64) (rate * 0.2), from = std::max<int64> (0, ev.start - pad), to = std::min<int64> (total, ev.end + pad);
        Buffer part (channels, (int) (to - from));
        for (int c = 0; c < channels; ++c)
            for (int64 i = from; i < to; ++i) part.setSampleAt (c, (int) (i - from), audio.sampleAt (c, (int) i));
        removeRumble (part, rate);
        const int64 len = ev.end - ev.start, fade = std::min<int64> (len / 2, (int64) (rate * 0.02));
        for (int64 i = 0; i < len; ++i)
        {
            double t = 1.0;
            if (i < fade) t = (double) i / (double) fade;
            if (i >= len - fade) t = std::min (t, (double) (len - 1 - i) / (double) fade);
            for (int c = 0; c < channels; ++c)
            {
                const double v = audio.sampleAt (c, (int) (ev.start + i)), hp = part.sampleAt (c, (int) (ev.start + i - from));
                const double treated = hp + keep * (v - hp);
                audio.setSampleAt (c, (int) (ev.start + i), (float) (v + t * (treated - v)));
            }
        }
    }
    const Buffer original = audio;

    // where room tone is: the slices at the room's level, away from the events and the speech (runs of 100 ms or more)
    const auto frames = measureFrames (original, rate);
    const int hop = std::max (1, (int) std::lround (rate * hopSeconds));
    std::vector<bool> room (frames.size(), false);
    for (size_t i = 0; i < frames.size(); ++i) room[i] = frames[i].db <= found.roomDb + 3.0f && frames[i].db > -100.0f;
    for (const auto& e : found.events)
        if (! e.thump) for (int64 k = e.start / hop - 2; k <= e.end / hop + 2; ++k) if (k >= 0 && k < (int64) room.size()) room[(size_t) k] = false;
    std::vector<Run> roomRuns;
    for (const auto& r : runsOf (room, 0)) if ((r.to - r.from) * hopSeconds >= 0.1) roomRuns.push_back (r);

    const int pieceXfade = std::max (8, (int) std::lround (rate * 0.015));   // 15 ms between room-tone pieces
    auto rmsOf = [&] (const Buffer& b, int64 from, int64 len)
    {
        double e = 0;
        int64 n = 0;
        for (int c = 0; c < b.numChannels(); ++c)
            for (int64 i = std::max<int64> (0, from); i < std::min<int64> (b.numFrames(), from + len); ++i) { const double v = b.sampleAt (c, (int) i); e += v * v; ++n; }
        return n > 0 ? std::sqrt (e / (double) n) : 0.0;
    };
    // the room level right around an event: its room slices within half a second
    auto localRoomRms = [&] (const BreathEvent& ev)
    {
        double e = 0;
        int count = 0;
        const int64 a = ev.start / hop, b = ev.end / hop, reach = (int64) std::lround (0.5 / hopSeconds);
        for (int64 k = std::max<int64> (0, a - reach); k < std::min<int64> ((int64) room.size(), b + reach); ++k)
            if (room[(size_t) k]) { e += std::pow (10.0, frames[(size_t) k].db / 10.0); ++count; }
        return count > 0 ? std::sqrt (e / count) : std::pow (10.0, found.roomDb / 20.0);
    };

    uint32_t seed = 0x9e3779b9u;
    auto random = [&seed] { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };

    for (size_t idx = 0; idx < found.events.size(); ++idx)
    {
        const auto& ev = found.events[idx];
        const int64 len = ev.end - ev.start;
        if (len <= 0 || ev.thump) continue;
        reportRenderStep ((int) idx + 1, (int) found.events.size(), ev.breath ? "breath" : "mouth noise");

        // the fill: room tone pieces from different pauses, joined with equal-power crossfades
        Buffer fill (channels, (int) len);
        if (! gated && ! roomRuns.empty())
        {
            int64 at = 0;
            while (at < len)
            {
                const auto& r = roomRuns[random() % roomRuns.size()];
                const int64 runStart = (int64) r.from * hop, runLen = (int64) (r.to - r.from) * hop;
                const int64 pieceLen = std::min<int64> (runLen, std::max<int64> (pieceXfade * 3, (int64) (rate * 0.3)));
                const int64 offset = runLen > pieceLen ? (int64) (random() % (uint32_t) (runLen - pieceLen + 1)) : 0;
                const int64 src = std::clamp<int64> (runStart + offset, 0, std::max<int64> (0, total - pieceLen));
                const int64 overlap = at == 0 ? 0 : std::min<int64> (pieceXfade, at);
                const int64 begin = at - overlap;
                for (int64 i = 0; i < pieceLen && begin + i < len; ++i)
                {
                    const double fadeIn = i < overlap ? std::sin (0.5 * M_PI * (double) i / (double) overlap) : 1.0;
                    const double fadeOut = i < overlap ? std::cos (0.5 * M_PI * (double) i / (double) overlap) : 0.0;
                    for (int c = 0; c < channels; ++c)
                    {
                        const float v = original.sampleAt (c, (int) (src + i));
                        const float old = i < overlap ? fill.sampleAt (c, (int) (begin + i)) : 0.0f;
                        fill.setSampleAt (c, (int) (begin + i), (float) (old * fadeOut + v * fadeIn));
                    }
                }
                at = begin + pieceLen;
                if (pieceLen <= overlap) break;   // (a run too short to move on: stop rather than loop)
            }
            // at the room level right around this event (within 6 dB of the pieces' own)
            const double have = rmsOf (fill, 0, len), want = localRoomRms (ev);
            if (have > 0)
            {
                const float g = (float) std::clamp (want / have, 0.5, 2.0);
                fill.multiply (g);
            }
        }
        // both ends: equal-power crossfades. Where the breath has already faded to the room's level at that end, a
        // gentle one (a quarter of it, up to 30 ms); where it is still loud there - its edge held by the guard around
        // speech - a quick 8 ms one, so it doesn't come through (the speech just before or after masks the change)
        const int64 longFade = std::clamp<int64> (len / 4, (int64) (rate * 0.005), (int64) (rate * 0.03));
        const int64 quick = std::min<int64> (longFade, (int64) (rate * 0.008));
        const double loudEdge = std::pow (10.0, (std::max (found.roomDb, -90.0f) + 6.0f) / 20.0);
        const int64 probe = std::min<int64> (len, (int64) (rate * 0.01));
        // (1.0.18) an event at the very start / end of the file: nothing before / after it to fade from - treated
        // right from the first / to the last sample (a kept sliver there was a burst once a loud chain lifted it)
        const int64 fadeIn = ev.start == 0 ? 0 : rmsOf (original, ev.start, probe) > loudEdge ? quick : longFade;
        const int64 fadeOut = ev.end >= total ? 0 : rmsOf (original, ev.end - probe, probe) > loudEdge ? quick : longFade;
        for (int64 i = 0; i < len; ++i)
        {
            double t = 1.0;   // 0: the original, 1: treated
            if (i < fadeIn) t = (double) i / (double) fadeIn;
            if (i >= len - fadeOut) t = std::min (t, (double) (len - 1 - i) / (double) fadeOut);
            const double fillGain = std::sin (0.5 * M_PI * t);
            const double origGain = keep + (1.0 - keep) * std::cos (0.5 * M_PI * t);
            for (int c = 0; c < channels; ++c)
            {
                const double v = original.sampleAt (c, (int) (ev.start + i)) * origGain + fill.sampleAt (c, (int) i) * fillGain;
                audio.setSampleAt (c, (int) (ev.start + i), (float) v);
            }
        }
    }
    return clicks;
}

bool isBreathMarker (const Marker& m)
{
    auto numbered = [&] (const std::string& prefix)
    {
        if (m.name.rfind (prefix, 0) != 0 || m.name.size() == prefix.size()) return false;
        return std::all_of (m.name.begin() + (long) prefix.size(), m.name.end(), [] (char c) { return c >= '0' && c <= '9'; });
    };
    return m.isRegion() && (numbered ("Breath ") || numbered ("Mouth noise ") || numbered ("Thump "));
}

Markers markersForBreaths (const Markers& existing, const BreathFindings& found, std::int64_t offset)
{
    Markers out;
    for (const auto& m : existing) if (! isBreathMarker (m)) out.push_back (m);
    int breaths = 0, noises = 0, thumps = 0;
    for (const auto& e : found.events)
    {
        Marker m;
        m.id = nextMarkerId (out);
        m.position = offset + e.start;
        m.length = std::max<std::int64_t> (1, e.end - e.start);
        m.name = e.thump ? "Thump " + std::to_string (++thumps) : e.breath ? "Breath " + std::to_string (++breaths) : "Mouth noise " + std::to_string (++noises);
        out.push_back (m);
    }
    sortMarkers (out);
    return out;
}

namespace
{
class BreathReductionStep : public Effect
{
public:
    BreathReductionStep() : Effect ("Breath Reduction", {
        { "Breaths", "", 0, 1, 0, 0, { "Reduce", "Remove" }, 0 },
        { "Reduce by", "dB", 6, 30, 18, 0, {}, 0 },
        { "Sensitivity", "%", 0, 100, 50, 0, {}, 0 },
        { "Mouth noises", "", 0, 1, 1, 0, { "Off", "On" }, 0 } }) {}
    void prepare (double, int, int) override {}
    void reset() override {}
    void process (fx::Buffer&) override {}   // (preview plays the audio as it is: the treatment needs the whole of it)
    bool renderWhole (const fx::Buffer& in, double rate, fx::Buffer& out, bool) const override
    {
        reportRenderStep (0, 0, "Finding breaths");
        const auto found = findBreaths (in, rate, options());
        out = in;
        const int clicks = reduceBreaths (out, rate, found, keepDb());
        std::lock_guard<std::mutex> l (shared->m);
        shared->found = found;
        shared->treatment = treatmentText() + (clicks > 0 ? "; clicks at the ends of words repaired: " + std::to_string (clicks) : std::string());
        return true;
    }
    BreathOptions options() const { return { get (2), get (3) >= 0.5f }; }
    float keepDb() const { return get (0) >= 0.5f ? -120.0f : -get (1); }
    std::string treatmentText() const
    {
        return get (0) >= 0.5f ? std::string ("replaced with room tone") : "reduced by " + std::to_string ((int) std::lround (get (1))) + " dB over room tone";
    }
    std::string summary() const override
    {
        return (get (0) >= 0.5f ? std::string ("Remove") : "Reduce " + std::to_string ((int) std::lround (get (1))) + " dB")
               + ", sensitivity " + std::to_string ((int) std::lround (get (2))) + " %" + (get (3) >= 0.5f ? ", mouth noises too" : "");
    }
    std::string note() const override   // (one line in the effect window; what it did goes to Notes)
    {
        return "Room tone replaces breaths in pauses (speech is untouched). Preview plays it as is: try Mark Them.";
    }
    void copyStateFrom (const Effect& o) override
    {
        if (auto* b = dynamic_cast<const BreathReductionStep*> (&o)) shared = b->shared;   // copies report to the same place
    }
    struct Shared { std::mutex m; BreathFindings found; std::string treatment; };
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
};
} // namespace

std::unique_ptr<Effect> createBreathEffect() { return std::make_unique<BreathReductionStep>(); }

BreathFindings breathFindingsOf (const Effect& fx)
{
    if (auto* b = dynamic_cast<const BreathReductionStep*> (&fx)) { std::lock_guard<std::mutex> l (b->shared->m); return b->shared->found; }
    return {};
}

BreathOptions breathOptionsOf (const Effect& fx)
{
    if (auto* b = dynamic_cast<const BreathReductionStep*> (&fx)) return b->options();
    return {};
}
} // namespace wuv
