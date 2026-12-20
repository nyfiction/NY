#include "EffectsCore/EffectsCore.h"
#include "EffectsCore/AppEffects.h"
#include "EffectsCore/ChannelStrip.h"
#include <signalsmith-stretch/signalsmith-stretch.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory_resource>
#include <optional>

namespace fx
{
namespace
{
// a number with a fixed count of decimals ("%.1f"), as parameter values and names read
std::string number (double v, int decimals)
{
    char buf[48];
    std::snprintf (buf, sizeof (buf), "%.*f", std::max (0, decimals), v);
    return buf;
}
float pct (float v) { return v / 100.0f; }
ParamSpec percent (const std::string& n, float def) { return { n, "%", 0, 100, def, 0, {}, 0 }; }
ParamSpec decibels (const std::string& n, float lo, float hi, float def) { return { n, "dB", lo, hi, def, 0, {}, 1 }; }
ParamSpec hertz (const std::string& n, float lo, float hi, float def) { return { n, "Hz", lo, hi, def, std::sqrt (lo * hi), {}, 0 }; }
ParamSpec millis (const std::string& n, float lo, float hi, float def) { return { n, "ms", lo, hi, def, std::sqrt (lo * hi), {}, 1 }; }
ParamSpec choice (const std::string& n, std::vector<std::string> c, int def) { return { n, {}, 0, (float) (c.size() - 1), (float) def, 0, c, 0 }; }
ParamSpec plain (const std::string& n, const std::string& unit, float lo, float hi, float def, int decimals = 1, float skew = 0)
{
    return { n, unit, lo, hi, def, skew, {}, decimals };
}

// ---------------------------------------------------------------------------------------- IIR filters (EQ, filters)
class IirEffect : public Effect
{
public:
    using Effect::Effect;
    static constexpr int maxStages = 16;
    using Stages = std::array<Biquad, maxStages>;
    void prepare (double r, int ch, int) override
    {
        rate = r;
        channels = std::max (1, ch);
        // everything the audio thread needs, made here: process() never allocates (1.7.0)
        last.assign (specs.size(), 0.0f);
        filters.assign ((size_t) channels, {});
        stages = 0;
        designed = false;
        reset();
    }
    void reset() override { for (auto& chain : filters) for (auto& f : chain) f.reset(); }
    void process (Buffer& b) override
    {
        refresh();
        for (int c = 0; c < b.numChannels() && c < (int) filters.size(); ++c)
        {
            float* p = b.writeChannel (c);
            for (int s = 0; s < stages; ++s)
            {
                auto& f = filters[(size_t) c][(size_t) s];
                for (int i = 0; i < b.numFrames(); ++i)
                    p[i] = f.process (p[i]);
            }
        }
        const float g = outputGain();
        if (g != 1.0f) b.multiply (g);
    }
    double magnitudeAt (double freq, double r) const override
    {
        double m = outputGain();
        Stages coefs;
        const int n = design (r, coefs);
        for (int s = 0; s < n; ++s) m *= coefs[(size_t) s].magnitudeAt (freq, r);
        return m;
    }
protected:
    // the stages (at most maxStages) into `out`; returns how many
    virtual int design (double rate, Stages& out) const = 0;
    virtual float outputGain() const { return 1.0f; }
    double rate = 48000.0;
    int channels = 2;
private:
    std::vector<float> last;
    std::vector<std::array<BiquadFilter, maxStages>> filters;
    int stages = 0;
    bool designed = false;
    void refresh()
    {
        bool same = designed;
        for (size_t i = 0; i < specs.size() && i < last.size(); ++i)
        {
            const float v = get ((int) i);
            if (v != last[i]) { same = false; last[i] = v; }
        }
        if (same) return;
        Stages coefs;
        const int n = design (rate, coefs);
        if (! designed || n != stages)   // a new set of stages starts from silence (as a fresh filter would)
        {
            for (auto& chain : filters) for (auto& f : chain) { f.reset(); f.set ({}); }
            stages = n;
        }
        designed = true;
        for (auto& chain : filters)
            for (int s = 0; s < n; ++s)
                chain[(size_t) s].set (coefs[(size_t) s]);   // keeps the filters' state: no click while turning a knob
    }
};

float nyquistSafe (double rate, float f) { return (float) std::clamp ((double) f, 5.0, rate * 0.45); }

class ParametricEq : public IirEffect
{
public:
    ParametricEq() : IirEffect ("Parametric EQ", {
        hertz ("Low shelf", 20, 1000, 100), decibels ("Low gain", -18, 18, 0),
        hertz ("Mid 1", 40, 16000, 400), decibels ("Mid 1 gain", -18, 18, 0), plain ("Mid 1 Q", "", 0.1f, 10, 1.0f, 2, 1.0f),
        hertz ("Mid 2", 40, 16000, 2500), decibels ("Mid 2 gain", -18, 18, 0), plain ("Mid 2 Q", "", 0.1f, 10, 1.0f, 2, 1.0f),
        hertz ("High shelf", 1000, 20000, 8000), decibels ("High gain", -18, 18, 0), decibels ("Output", -24, 24, 0) }) {}
protected:
    int design (double r, Stages& out) const override
    {
        auto g = [] (float db) { return dbToGain (db); };
        out[0] = Biquad::lowShelf (r, nyquistSafe (r, get (0)), 0.707f, g (get (1)));
        out[1] = Biquad::peak (r, nyquistSafe (r, get (2)), get (4), g (get (3)));
        out[2] = Biquad::peak (r, nyquistSafe (r, get (5)), get (7), g (get (6)));
        out[3] = Biquad::highShelf (r, nyquistSafe (r, get (8)), 0.707f, g (get (9)));
        return 4;
    }
    float outputGain() const override { return dbToGain (get (10)); }
public:
    std::string summary() const override   // only the bands that do something
    {
        std::vector<std::string> parts;
        auto band = [&] (int f, int g, const char* what)
        {
            if (std::abs (get (g)) < 0.05f) return;
            parts.push_back (std::string (what) + std::to_string ((int) std::lround (get (f))) + " Hz " + (get (g) > 0 ? "+" : "") + number (get (g), 1) + " dB");
        };
        band (0, 1, "low shelf ");
        band (2, 3, "");
        band (5, 6, "");
        band (8, 9, "high shelf ");
        if (std::abs (get (10)) >= 0.05f) parts.push_back ("output " + number (get (10), 1) + " dB");
        if (parts.empty()) return "flat (no change)";
        std::string out;
        for (const auto& part : parts) out += (out.empty() ? "" : ", ") + part;
        return out;
    }
};

class GraphicEq : public IirEffect
{
public:
    static constexpr float bands[10] = { 31.25f, 62.5f, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
    GraphicEq() : IirEffect ("Graphic EQ", make()) {}
protected:
    static std::vector<ParamSpec> make()
    {
        std::vector<ParamSpec> p;
        for (float f : bands) p.push_back (decibels (f >= 1000 ? number (f / 1000.0f, 0) + "k" : number (f, f < 100 ? 1 : 0), -12, 12, 0));
        p.push_back (decibels ("Output", -24, 24, 0));
        return p;
    }
    int design (double r, Stages& out) const override
    {
        for (int i = 0; i < 10; ++i)
            out[(size_t) i] = Biquad::peak (r, nyquistSafe (r, bands[i]), 1.41f,
                                            bands[i] < r * 0.45 ? dbToGain (get (i)) : 1.0f);
        return 10;
    }
    float outputGain() const override { return dbToGain (get (10)); }
};

// the Q of each second-order stage of a Butterworth filter of order 2, 4 and 8 (count in the first value)
const float* butterworthQs (int slopeIndex, int& count)
{
    static const float q2[] = { 0.7071f }, q4[] = { 0.5412f, 1.3066f }, q8[] = { 0.5098f, 0.6013f, 0.9000f, 2.5629f };
    if (slopeIndex == 0) { count = 1; return q2; }
    if (slopeIndex == 1) { count = 2; return q4; }
    count = 4;
    return q8;
}

class PassFilter : public IirEffect
{
public:
    PassFilter (bool highIn) : IirEffect (highIn ? "High-pass" : "Low-pass", {
        hertz ("Frequency", 20, 20000, highIn ? 80.0f : 8000.0f), choice ("Slope", { "12 dB/oct", "24 dB/oct", "48 dB/oct" }, 1) }),
        high (highIn) {}
    std::string summary() const override { return std::to_string ((int) std::lround (get (0))) + " Hz, " + valueText (1); }
protected:
    bool high;
    int design (double r, Stages& out) const override
    {
        const float f = nyquistSafe (r, get (0));
        int n = 0;
        const float* qs = butterworthQs ((int) get (1), n);
        for (int s = 0; s < n; ++s)
            out[(size_t) s] = high ? Biquad::highPass (r, f, qs[s]) : Biquad::lowPass (r, f, qs[s]);
        return n;
    }
};

class BandPass : public IirEffect
{
public:
    BandPass() : IirEffect ("Band-pass", { hertz ("Centre", 40, 16000, 1000), plain ("Q", "", 0.2f, 20, 1.0f, 2, 1.5f) }) {}
protected:
    int design (double r, Stages& out) const override { out[0] = Biquad::bandPass (r, nyquistSafe (r, get (0)), get (1)); return 1; }
};

class HumRemover : public IirEffect
{
public:
    HumRemover() : IirEffect ("Notch / Hum Remover", {
        choice ("Mains hum", { "50 Hz", "60 Hz" }, 0), plain ("Harmonics", "", 1, 8, 4, 0), plain ("Q (narrowness)", "", 5, 100, 30, 0, 30) }) {}
protected:
    int design (double r, Stages& out) const override
    {
        int n = 0;
        const float base = get (0) < 0.5f ? 50.0f : 60.0f;
        for (int k = 1; k <= (int) get (1); ++k)
            if (base * (float) k < r * 0.45) out[(size_t) n++] = Biquad::notch (r, base * (float) k, get (2));
        return n;
    }
};

// ---------------------------------------------------------------------------------------- dynamics
// A one-pole envelope follower with separate rise and fall times (a pole of e^(-2 pi 1000 / (rate * ms)) each)
struct Ballistics
{
    float attack = 0, release = 0;
    void set (double rate, float attackMs, float releaseMs)
    {
        auto pole = [rate] (float ms) { return ms < 1.0e-3f ? 0.0f : (float) std::exp (-2.0 * pi * 1000.0 / rate / ms); };
        attack = pole (attackMs);
        release = pole (releaseMs);
    }
    float run (float x, float& state) const
    {
        const float c = x > state ? attack : release;
        state = x + c * (state - x);
        return state;
    }
};

// Compressor: a hard-knee downward compressor, per channel; the level is the peak envelope, and above the threshold
// the gain is (level / threshold)^(1 / ratio - 1)
class Compressor : public Effect
{
public:
    Compressor() : Effect ("Compressor", { decibels ("Threshold", -60, 0, -18), plain ("Ratio", ":1", 1, 20, 4, 1, 4),
                                           millis ("Attack", 0.1f, 200, 10), millis ("Release", 10, 2000, 150), decibels ("Makeup", 0, 24, 0) }) {}
    // 1.6.0: the level is the highest peak of the last 15 ms - longer than one cycle of even a deep voice (70 Hz) - so
    // the gain no longer rises and falls with each cycle of the waveform (that ripple was audible distortion: 24-36 dB
    // under the voice in Wuv's chains), then the attack / release envelope; one level for all channels (linked: the
    // stereo image stays put). The threshold still refers to peaks, so settings keep their meaning.
    void prepare (double r, int, int) override { rate = r; window.reserve (span() + 1); reset(); }
    void reset() override { state = 0.0f; window.clear(); count = 0; }
    void process (Buffer& b) override
    {
        ballistics.set (rate, get (2), get (3));
        const float threshold = dbToGain (get (0), -200.0f), inverse = 1.0f / threshold, exponent = 1.0f / get (1) - 1.0f;
        const float makeup = dbToGain (get (4));
        const std::int64_t span = this->span();
        for (int i = 0; i < b.numFrames(); ++i)
        {
            float x = 0.0f;
            for (int c = 0; c < b.numChannels(); ++c) x = std::max (x, std::abs (b.sampleAt (c, i)));
            // the highest of the last `span` samples: a queue of falling values (each sample enters and leaves once)
            while (! window.empty() && window.back().second <= x) window.popBack();
            window.pushBack (count, x);
            while (window.front().first <= count - span) window.popFront();
            ++count;
            const float e = ballistics.run (window.front().second, state);
            const float gain = (e < threshold ? 1.0f : std::pow (e * inverse, exponent)) * makeup;
            for (int c = 0; c < b.numChannels(); ++c) b.setSampleAt (c, i, b.sampleAt (c, i) * gain);
        }
    }
private:
    double rate = 48000.0;
    Ballistics ballistics;
    float state = 0.0f;
    SlidingQueue<float> window;
    std::int64_t count = 0;
    std::int64_t span() const { return std::max<std::int64_t> (1, (std::int64_t) std::lround (rate * 0.015)); }
};

class Limiter : public Effect
{
public:
    // a peak limiter: gain follows the peak instantly down, recovers with the release; output never above the ceiling
    Limiter() : Effect ("Limiter", { decibels ("Input gain", 0, 24, 0), decibels ("Ceiling", -24, 0, -1), millis ("Release", 1, 1000, 80) }) {}
    void prepare (double r, int, int) override { rate = r; reset(); }
    void reset() override { gain = 1.0f; }
    void process (Buffer& b) override
    {
        const float in = dbToGain (get (0)), ceiling = dbToGain (get (1));
        const float rel = std::exp (-1.0f / (float) (rate * get (2) / 1000.0));
        for (int i = 0; i < b.numFrames(); ++i)
        {
            float peak = 0.0f;
            for (int c = 0; c < b.numChannels(); ++c) peak = std::max (peak, std::abs (b.sampleAt (c, i) * in));
            const float target = peak > ceiling ? ceiling / peak : 1.0f;
            gain = target < gain ? target : target + (gain - target) * rel;
            for (int c = 0; c < b.numChannels(); ++c) b.setSampleAt (c, i, b.sampleAt (c, i) * in * gain);
        }
    }
private:
    double rate = 48000.0;
    float gain = 1.0f;
};

// Brickwall (1.6.0, the owner): a true-peak limiter that never distorts, even pushed hard. How:
//  - peaks are found between the samples too: each interval is also measured at 7 points (1/8 .. 7/8 of the way) by
//    a 32-tap windowed-sinc interpolation (8x oversampling; 16 taps / 4 points missed noise's peaks by 2 dB), so the
//    output stays under the ceiling as a D/A converter or an MP3 decoder will see it;
//  - the gain each moment needs comes back up along a release (Auto: slower the longer and deeper it has limited, so
//    it never follows the waveform's own swings), then is held at the lowest value needed over the look-ahead and
//    smoothed by two moving averages spanning it: every change is a slow bell-shaped curve, already complete when the
//    peak arrives (the held value covers every sample the averages reach back to, so the peak can't slip through);
//  - one gain for all channels (the stereo image stays put).
// The sound is delayed by the look-ahead plus 16 samples; renderWhole lines it up.
class Brickwall : public Effect
{
public:
    Brickwall() : Effect ("Brickwall", { decibels ("Gain", 0, 24, 0), plain ("Ceiling", "dBTP", -12, 0, -1, 1),
                                         millis ("Release", 5, 1000, 100), choice ("Auto release", { "Off", "On" }, 1),
                                         plain ("Look-ahead", "ms", 1, 10, 5, 1), choice ("Style", { "Transparent", "Loud" }, 0) }) {}
    static constexpr int half = 32, points = 8;   // interpolation reach each side (taps = 2 * half); points per interval
    void prepare (double r, int ch, int) override
    {
        rate = r;
        channels = std::max (1, ch);
        // the interpolation kernels for f / points of the way from sample n to n+1 (taps n-15 .. n+16; Blackman window)
        for (int f = 1; f < points; ++f)
            for (int k = 0; k < 2 * half; ++k)
            {
                const double t = (double) (k - (half - 1)) - (double) f / points;   // distance from the point to tap k
                const double w = 0.42 + 0.5 * std::cos (pi * t / half) + 0.08 * std::cos (2 * pi * t / half);
                kernel[(size_t) f - 1][(size_t) k] = (float) ((t == 0 ? 1.0 : std::sin (pi * t) / (pi * t)) * w);
            }
        // the most any point can reach, as a multiple of the loudest sample it reads (1.7.0): while that stays under
        // the ceiling the points needn't be measured (the result is the same: no gain change)
        reach = 1.0f;
        for (const auto& kf : kernel)
        {
            float sum = 0.0f;
            for (float v : kf) sum += std::abs (v);
            reach = std::max (reach, sum * 1.001f);
        }
        // room for the longest look-ahead, made here (1.7.0): changing the look-ahead while playing allocates nothing
        const int most = windowFor (specs[4].max);
        history.assign ((size_t) channels, std::vector<float> ((size_t) ring, 0.0f));
        loudest.assign ((size_t) channels, {});
        for (auto& q : loudest) q.reserve (2 * half + 1);
        delay.assign ((size_t) channels, std::vector<float> ((size_t) (most + 2 * half + 4), 0.0f));
        mins.reserve (most + 1);
        avg1.assign ((size_t) (most / 2), 1.0); avg2.assign ((size_t) (most / 2), 1.0);
        reset();
    }
    void reset() override
    {
        const int w = window();
        for (auto& h : history) std::fill (h.begin(), h.end(), 0.0f);
        for (auto& q : loudest) q.clear();
        for (auto& d : delay) std::fill (d.begin(), d.end(), 0.0f);
        dlen = w + 2 * half + 4;
        mins.clear();
        std::fill (avg1.begin(), avg1.end(), 1.0); std::fill (avg2.begin(), avg2.end(), 1.0);
        sum1 = sum2 = (double) (w / 2);
        count = 0; at1 = at2 = 0;
        release = 1.0; reductionDb = 0.0; lastInterval = 0.0f;
        builtFor = w;
        deepest = 1.0f;
    }
    float takeLowestGain() override { return deepest.exchange (1.0f); }
    int latency() const { return window() - 1 + half; }
    int latencySamples() const override { return latency(); }
    void process (Buffer& b) override
    {
        if (window() != builtFor) reset();
        const int w = window(), h = w / 2;
        const float gainIn = dbToGain (get (0)), ceiling = dbToGain (get (1)) * 0.9977f;   // (0.02 dB to spare)
        const bool autoRelease = get (3) >= 0.5f, loud = get (5) >= 0.5f;
        const double grAverage = 1.0 - std::exp (-1.0 / (0.5 * rate));   // the auto release's memory: 0.5 s
        const int ch = std::min (b.numChannels(), channels);
        float blockDeepest = 1.0f;
        for (int i = 0; i < b.numFrames(); ++i)
        {
            const std::int64_t n = count++;
            // 1. the newest sample (after Gain) into the history; the one `half` samples back is measured now
            for (int c = 0; c < ch; ++c) history[(size_t) c][(size_t) (n % ring)] = b.sampleAt (c, i) * gainIn;
            float interval = 0.0f;   // the highest peak from sample m to m+1 (m = n - half), between them included
            for (int c = 0; c < ch; ++c)
            {
                const auto& x = history[(size_t) c];
                auto tap = [&] (int k) { const std::int64_t j = n - 2 * half + 1 + k; return j < 0 ? 0.0f : x[(size_t) (j % ring)]; };
                float p = std::abs (tap (half - 1));
                auto& q = loudest[(size_t) c];   // the loudest of the 2 * half samples the points read
                const float newest = std::abs (x[(size_t) (n % ring)]);
                while (! q.empty() && q.back().second <= newest) q.popBack();
                q.pushBack (n, newest);
                while (q.front().first <= n - 2 * half) q.popFront();
                if (q.front().second * reach < ceiling) { interval = std::max (interval, p); continue; }   // (nothing can be over)
                for (int f = 0; f < points - 1; ++f)
                {
                    float v = 0.0f;
                    for (int k = 0; k < 2 * half; ++k) v += kernel[(size_t) f][(size_t) k] * tap (k);
                    p = std::max (p, std::abs (v));
                }
                interval = std::max (interval, p);
            }
            const float peak = std::max (interval, lastInterval);   // sample m touches the intervals on both sides
            lastInterval = interval;
            const double needed = peak > ceiling ? ceiling / peak : 1.0;
            // 2. release: down at once, back up gradually
            double releaseMs = get (2);
            if (autoRelease)
                releaseMs = loud ? std::min (400.0, 30.0 + 15.0 * reductionDb) : std::min (1000.0, 80.0 + 40.0 * reductionDb);
            release = std::min (needed, release + (1.0 - release) * (1.0 - std::exp (-1.0 / (releaseMs * 0.001 * rate))));
            reductionDb += (-20.0 * std::log10 (std::max (release, 1.0e-6)) - reductionDb) * grAverage;
            // 3. the lowest needed over the look-ahead (a queue of rising values), then two moving averages
            while (! mins.empty() && mins.back().second >= release) mins.popBack();
            mins.pushBack (n, release);
            while (mins.front().first <= n - w) mins.popFront();
            const double held = mins.front().second;
            sum1 += held - avg1[(size_t) at1]; avg1[(size_t) at1] = held; at1 = (at1 + 1) % h;
            const double a1 = sum1 / h;
            sum2 += a1 - avg2[(size_t) at2]; avg2[(size_t) at2] = a1; at2 = (at2 + 1) % h;
            if ((n & 4095) == 0) { sum1 = 0; for (int k = 0; k < h; ++k) sum1 += avg1[(size_t) k]; sum2 = 0; for (int k = 0; k < h; ++k) sum2 += avg2[(size_t) k]; }   // (no drift)
            const float gain = (float) std::min (1.0, sum2 / h);
            blockDeepest = std::min (blockDeepest, gain);
            // 4. the sound, delayed to meet its gain: the sample `latency` back
            const std::int64_t back = n - (w - 1 + half);
            for (int c = 0; c < ch; ++c)
            {
                auto& d = delay[(size_t) c];
                d[(size_t) (n % dlen)] = b.sampleAt (c, i) * gainIn;
                const float v = back < 0 ? 0.0f : d[(size_t) (back % dlen)] * gain;
                b.setSampleAt (c, i, std::clamp (v, -1.0f, 1.0f));   // (never reached: the gain is already under the ceiling)
            }
        }
        for (float old = deepest.load(); blockDeepest < old && ! deepest.compare_exchange_weak (old, blockDeepest);) {}
    }
    bool renderWhole (const Buffer& in, double r, Buffer& out, bool) const override
    {
        Brickwall fresh;
        fresh.copyParamsFrom (*this);
        fresh.prepare (r, in.numChannels(), 4096);
        const int n = in.numFrames(), late = fresh.latency();
        Buffer work (in.numChannels(), n + late);
        for (int c = 0; c < in.numChannels(); ++c) work.copyIn (c, 0, in, c, 0, n);
        for (int pos = 0; pos < work.numFrames(); pos += 4096)
        {
            Buffer view (work.channelPointers(), work.numChannels(), pos, std::min (4096, work.numFrames() - pos));
            fresh.process (view);
        }
        out.resize (in.numChannels(), n);
        for (int c = 0; c < in.numChannels(); ++c) out.copyIn (c, 0, work, c, late, n);
        return true;
    }
    std::string summary() const override
    {
        return "ceiling " + valueText (1) + (get (0) > 0.05f ? ", +" + valueText (0) : std::string()) + ", " + valueText (5);
    }
private:
    int window() const { return windowFor (get (4)); }
    int windowFor (float ms) const { return std::max (4, 2 * (int) std::lround (ms * 0.001 * rate / 2.0)); }   // even
    static constexpr int ring = 256;
    double rate = 48000.0;
    int channels = 1, builtFor = 0, at1 = 0, at2 = 0;
    std::array<std::array<float, 2 * half>, points - 1> kernel {};
    std::vector<std::vector<float>> history, delay;
    std::vector<SlidingQueue<float>> loudest;
    float reach = 1.0f;
    SlidingQueue<double> mins;
    int dlen = 0;
    std::vector<double> avg1, avg2;
    double sum1 = 0, sum2 = 0, release = 1.0, reductionDb = 0.0;
    float lastInterval = 0.0f;
    std::int64_t count = 0;
    std::atomic<float> deepest { 1.0f };
};

// Noise gate: a downward expander, per channel; the level is an RMS estimate (instant rise, 50 ms fall) smoothed by
// the attack / release envelope, and under the threshold the gain is (level / threshold)^(ratio - 1)
class NoiseGate : public Effect
{
public:
    NoiseGate() : Effect ("Noise Gate", { decibels ("Threshold", -90, 0, -50), plain ("Ratio", ":1", 1, 40, 10, 1, 10),
                                          millis ("Attack", 0.1f, 100, 1), millis ("Release", 5, 1000, 100) }) {}
    void prepare (double r, int ch, int) override
    {
        rate = r;
        rms.assign ((size_t) std::max (1, ch), 0.0f);
        env.assign ((size_t) std::max (1, ch), 0.0f);
        rmsBallistics.set (r, 0.0f, 50.0f);
    }
    void reset() override { std::fill (rms.begin(), rms.end(), 0.0f); std::fill (env.begin(), env.end(), 0.0f); }
    void process (Buffer& b) override
    {
        ballistics.set (rate, get (2), get (3));
        const float threshold = dbToGain (get (0), -200.0f), inverse = 1.0f / threshold, exponent = get (1) - 1.0f;
        for (int c = 0; c < b.numChannels() && c < (int) env.size(); ++c)
        {
            float* p = b.writeChannel (c);
            for (int i = 0; i < b.numFrames(); ++i)
            {
                const float level = std::sqrt (rmsBallistics.run (p[i] * p[i], rms[(size_t) c]));
                const float e = ballistics.run (level, env[(size_t) c]);
                const float gain = e > threshold ? 1.0f : std::pow (e * inverse, exponent);
                p[i] *= gain;
            }
        }
    }
private:
    double rate = 48000.0;
    Ballistics ballistics, rmsBallistics;
    std::vector<float> rms, env;
};

// De-esser: listens to the band where "s" and "sh" sounds live (a high-pass at Frequency) and, when it goes over the
// threshold, dips everything from Frequency up with a high shelf by the overshoot, up to Max reduction. With nothing
// to reduce the shelf is at 0 dB, so the sound passes exactly as it was. Both channels are reduced together, so the
// stereo image doesn't wander.
class DeEsser : public Effect
{
public:
    DeEsser() : Effect ("De-esser", { plain ("Frequency", "Hz", 3000, 12000, 6500, 0, 6500), decibels ("Threshold", -60, 0, -30),
                                      decibels ("Max reduction", 0, 20, 8),
                                      choice ("Listen to", { "De-essed audio", "The S band only (to check)" }, 0) }) {}
    void prepare (double r, int ch, int) override
    {
        rate = r;
        detect.assign ((size_t) std::max (1, ch), {});
        shelf.assign ((size_t) std::max (1, ch), {});
        designedFor = -1.0f;
        reset();
    }
    void reset() override
    {
        for (auto& st : detect) st = {};
        for (auto& st : shelf) st = {};
        envelope = 0.0f;
        gainDb = 0.0f;
        shelfDb = 0.0f;
        setShelf (0.0f);
    }
    void process (Buffer& b) override
    {
        if (std::abs (get (0) - designedFor) > 0.5f) { designDetector (get (0)); setShelf (shelfDb); }
        const float threshold = dbToGain (get (1));
        const float maxCut = get (2);
        const bool listen = (int) get (3) == 1;
        const float att = std::exp (-1.0f / (float) (rate * 0.0005)), rel = std::exp (-1.0f / (float) (rate * 0.06));
        const int ch = std::min (b.numChannels(), (int) detect.size());
        for (int i = 0; i < b.numFrames(); ++i)
        {
            float level = 0.0f;
            for (int c = 0; c < ch; ++c)
            {
                const float hi = detect[(size_t) c].run (b.sampleAt (c, i), h);
                level = std::max (level, std::abs (hi));
                if (listen) b.setSampleAt (c, i, hi);
            }
            envelope = level > envelope ? level + (envelope - level) * att : level + (envelope - level) * rel;
            // over the threshold: the band comes down by the overshoot (like a 1:infinity compressor), within the limit
            const float target = envelope > threshold ? -std::min (maxCut, gainToDb (envelope / threshold)) : 0.0f;
            gainDb = target < gainDb ? target + (gainDb - target) * att : target + (gainDb - target) * rel;
            if (listen) continue;
            if (std::abs (gainDb - shelfDb) > 0.05f || (gainDb == 0.0f) != (shelfDb == 0.0f)) setShelf (gainDb);
            if (shelfDb == 0.0f && shelfIdle) continue;   // exactly transparent
            for (int c = 0; c < ch; ++c) b.setSampleAt (c, i, shelf[(size_t) c].run (b.sampleAt (c, i), s));
        }
    }

private:
    struct Coefs { float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    struct State
    {
        float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        float run (float x, const Coefs& k)
        {
            const float y = k.b0 * x + k.b1 * x1 + k.b2 * x2 - k.a1 * y1 - k.a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return y;
        }
    };
    std::vector<State> detect, shelf;
    Coefs h, s;
    double rate = 48000.0;
    float designedFor = -1, envelope = 0, gainDb = 0, shelfDb = 0;
    bool shelfIdle = true;
    // RBJ biquads, computed here (no allocation: this may run on the audio thread)
    void designDetector (float freq)
    {
        const double w = 2.0 * pi * std::min ((double) freq, rate * 0.45) / rate;
        const double alpha = std::sin (w) / (2.0 * 0.7071), cw = std::cos (w), a0 = 1.0 + alpha;
        h.b0 = (float) ((1.0 + cw) / 2.0 / a0); h.b1 = (float) (-(1.0 + cw) / a0); h.b2 = h.b0;
        h.a1 = (float) (-2.0 * cw / a0); h.a2 = (float) ((1.0 - alpha) / a0);
        designedFor = freq;
    }
    void setShelf (float db)
    {
        shelfDb = db;
        if (db == 0.0f)
        {
            // back to transparent: let the filter's memory follow the signal so re-entry is smooth
            s = {};
            shelfIdle = true;
            for (auto& st : shelf) st = {};
            return;
        }
        shelfIdle = false;
        const double A = std::pow (10.0, db / 40.0);
        // the shelf's corner sits a little under Frequency, so the full reduction applies from Frequency up
        const double corner = 0.6 * std::max (designedFor, 1000.0f);
        const double w = 2.0 * pi * std::min (corner, rate * 0.45) / rate;
        const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * 0.7071), sq = 2.0 * std::sqrt (A) * alpha;
        const double a0 = (A + 1) - (A - 1) * cw + sq;
        s.b0 = (float) (A * ((A + 1) + (A - 1) * cw + sq) / a0);
        s.b1 = (float) (-2 * A * ((A - 1) + (A + 1) * cw) / a0);
        s.b2 = (float) (A * ((A + 1) + (A - 1) * cw - sq) / a0);
        s.a1 = (float) (2 * ((A - 1) - (A + 1) * cw) / a0);
        s.a2 = (float) (((A + 1) - (A - 1) * cw - sq) / a0);
    }
};

// ---------------------------------------------------------------------------------------- time and modulation
class Delay : public Effect
{
public:
    Delay() : Effect ("Delay / Echo", { millis ("Time", 1, 2000, 350), percent ("Feedback", 35), percent ("Mix", 30) }) {}
    void prepare (double r, int ch, int) override
    {
        rate = r;
        lines.assign ((size_t) ch, std::vector<float> ((size_t) (r * 2.1) + 2, 0.0f));
        pos = 0;
    }
    void reset() override { for (auto& l : lines) std::fill (l.begin(), l.end(), 0.0f); pos = 0; }
    void process (Buffer& b) override
    {
        if (lines.empty()) return;
        const int len = (int) lines[0].size();
        const int d = std::clamp ((int) std::lround (get (0) / 1000.0 * rate), 1, len - 1);
        const float fb = pct (get (1)), mix = pct (get (2));
        int p = pos;
        for (int i = 0; i < b.numFrames(); ++i)
        {
            for (int c = 0; c < b.numChannels() && c < (int) lines.size(); ++c)
            {
                auto& line = lines[(size_t) c];
                const float delayed = line[(size_t) ((p - d + len) % len)];
                const float x = b.sampleAt (c, i);
                line[(size_t) p] = x + delayed * fb;
                b.setSampleAt (c, i, x * (1.0f - mix) + delayed * mix);
            }
            p = (p + 1) % len;
        }
        pos = p;
    }
    double tailSeconds() const override
    {
        const double fb = std::max (0.01, (double) pct (get (1)));
        return std::min (30.0, get (0) / 1000.0 * (1.0 + std::log (0.001) / std::log (fb)));
    }
private:
    double rate = 48000.0;
    std::vector<std::vector<float>> lines;
    int pos = 0;
};

// The modulation effects' parts: the LFO is a sine whose phase runs in single precision; a setting changed from where
// it was glides there over 50 ms, linearly, so a turned knob doesn't zipper. Each effect starts its glides from fixed
// starting values (below), which is part of how Wuv's chorus, flanger and phaser have always sounded.
constexpr float twoPiF = 6.28318530717958647692f, piF = 3.14159265358979323846f;

struct Lfo
{
    float phase = 0.0f;
    float baseIncrement = 0.0f;                    // 2 pi / its sample rate
    void prepare (double rate) { baseIncrement = twoPiF / (float) rate; phase = 0.0f; }
    float next (float hz)
    {
        const float last = phase;
        float n = last + baseIncrement * hz;
        while (n >= twoPiF) n -= twoPiF;
        phase = n;
        return std::sin (last - piF);
    }
};

struct Glide
{
    float current = 0, target = 0, step = 0;
    int countdown = 0, steps = 0;
    void prepare (double rate, float start, double seconds = 0.05) { steps = (int) std::floor (seconds * rate); current = target = start; countdown = 0; }
    void to (float t)
    {
        if (t == target) return;
        if (steps <= 0) { current = target = t; return; }
        target = t;
        countdown = steps;
        step = (target - current) / (float) countdown;
    }
    float next()
    {
        if (countdown <= 0) return target;
        if (--countdown > 0) current += step;
        else current = target;
        return current;
    }
};

// Chorus and Flanger: a modulated delay line (linear interpolation) read through a delay that moves with the LFO (centre delay +- up
// to 20 ms x depth / 2, never under 1 ms), its output fed back negatively, mixed linearly with the dry sound
class Chorus : public Effect
{
public:
    Chorus (bool flangerIn) : Effect (flangerIn ? "Flanger" : "Chorus", {
        plain ("Rate", "Hz", 0.05f, 5, flangerIn ? 0.25f : 0.8f, 2, 0.6f), percent ("Depth", flangerIn ? 70.0f : 30.0f),
        millis ("Delay", flangerIn ? 1.0f : 5.0f, flangerIn ? 10.0f : 40.0f, flangerIn ? 2.5f : 15.0f),
        plain ("Feedback", "%", -95, 95, flangerIn ? 60.0f : 0.0f, 0), percent ("Mix", 50) }) {}
    void prepare (double r, int ch, int) override
    {
        rate = r;
        const int length = (int) std::ceil ((20.0 * 1.0 * 0.5 + 100.0) * r / 1000.0) + 1;
        lines.assign ((size_t) std::max (1, ch), std::vector<float> ((size_t) length, 0.0f));
        last.assign ((size_t) std::max (1, ch), 0.0f);
        feedback.assign ((size_t) std::max (1, ch), {});
        reset();
    }
    void reset() override
    {
        for (auto& l : lines) std::fill (l.begin(), l.end(), 0.0f);
        std::fill (last.begin(), last.end(), 0.0f);
        pos = 0;
        lfo.prepare (rate);
        frequency.prepare (rate, 1.0f);          // starting values: rate 1 Hz, depth 0.25, feedback 0, mix 0.5
        volume.prepare (rate, 0.25f * 0.5f);
        for (auto& f : feedback) f.prepare (rate, 0.0f);
        dry.prepare (rate, 0.5f);
        wet.prepare (rate, 0.5f);
    }
    void process (Buffer& b) override
    {
        if (lines.empty()) return;
        frequency.to (get (0));
        volume.to (pct (get (1)) * 0.5f);
        for (auto& f : feedback) f.to (get (3) / 100.0f);
        dry.to (1.0f - pct (get (4)));
        wet.to (pct (get (4)));
        const float centre = get (2);
        const int len = (int) lines[0].size();
        const int ch = std::min (b.numChannels(), (int) lines.size());
        for (int i = 0; i < b.numFrames(); ++i)
        {
            const float lfoMs = std::max (1.0f, 20.0f * (lfo.next (frequency.next()) * volume.next()) + centre);
            const float d = std::clamp ((float) (lfoMs * rate / 1000.0), 0.0f, (float) (len - 2));
            const int whole = (int) std::floor (d);
            const float frac = d - (float) whole;
            const float dg = dry.next(), wg = wet.next();
            for (int c = 0; c < ch; ++c)
            {
                auto& line = lines[(size_t) c];
                const float x = b.sampleAt (c, i);
                line[(size_t) pos] = x - last[(size_t) c];
                const float a = line[(size_t) ((pos - whole + len) % len)], z = line[(size_t) ((pos - whole - 1 + 2 * len) % len)];
                const float out = a + frac * (z - a);
                last[(size_t) c] = out * feedback[(size_t) c].next();
                b.setSampleAt (c, i, out * wg + x * dg);
            }
            pos = (pos + 1) % len;
        }
    }
    double tailSeconds() const override { return 0.2; }
private:
    double rate = 48000.0;
    std::vector<std::vector<float>> lines;
    std::vector<float> last;
    int pos = 0;
    Lfo lfo;
    Glide frequency, volume, dry, wet;
    std::vector<Glide> feedback;
};

// Phaser: six first-order all-pass stages (topology-preserving form) whose corner sweeps with the LFO on a log scale from 20 Hz
// to 20 kHz around the centre (depth / 2 of the range each way), updated every 4 samples (the LFO runs at a quarter
// of the rate), fed back negatively, mixed linearly with the dry sound
class Phaser : public Effect
{
public:
    Phaser() : Effect ("Phaser", { plain ("Rate", "Hz", 0.05f, 5, 0.5f, 2, 0.6f), percent ("Depth", 60), hertz ("Centre", 100, 5000, 1000),
                                   plain ("Feedback", "%", -95, 95, 50, 0), percent ("Mix", 50) }) {}
    static constexpr int stages = 6, updateEvery = 4;
    void prepare (double r, int ch, int) override
    {
        rate = r;
        state.assign ((size_t) std::max (1, ch), std::array<float, stages> {});
        last.assign ((size_t) std::max (1, ch), 0.0f);
        feedback.assign ((size_t) std::max (1, ch), {});
        reset();
    }
    void reset() override
    {
        for (auto& st : state) st.fill (0.0f);
        std::fill (last.begin(), last.end(), 0.0f);
        lfo.prepare (rate / updateEvery);
        frequency.prepare (rate / updateEvery, 1.0f);   // starting values: rate 1 Hz, depth 0.5, feedback 0, mix 0.5
        volume.prepare (rate / updateEvery, 0.5f * 0.5f);
        for (auto& f : feedback) f.prepare (rate, 0.0f);
        dry.prepare (rate, 0.5f);
        wet.prepare (rate, 0.5f);
        counter = 0;
        setCorner (1000.0f);
    }
    void process (Buffer& b) override
    {
        const float top = (float) std::min (20000.0, 0.49 * rate);
        const float lo = std::log10 (20.0f), hi = std::log10 (top);
        const float centre = (std::log10 (get (2)) - lo) / (hi - lo);
        frequency.to (get (0));
        volume.to (pct (get (1)) * 0.5f);
        for (auto& f : feedback) f.to (get (3) / 100.0f);
        dry.to (1.0f - pct (get (4)));
        wet.to (pct (get (4)));
        const int ch = std::min (b.numChannels(), (int) state.size());
        for (int i = 0; i < b.numFrames(); ++i)
        {
            if (counter == 0)
            {
                const float v = std::clamp (lfo.next (frequency.next()) * volume.next() + centre, 0.0f, 1.0f);
                setCorner (std::pow (10.0f, v * (hi - lo) + lo));
            }
            counter = (counter + 1) % updateEvery;
            const float dg = dry.next(), wg = wet.next();
            for (int c = 0; c < ch; ++c)
            {
                const float x = b.sampleAt (c, i);
                float y = x - last[(size_t) c];
                for (auto& s1 : state[(size_t) c])
                {
                    // a first-order all-pass (topology-preserving): low-pass part v + s, all-pass = 2 lp - input
                    const float v = g * (y - s1), lp = v + s1;
                    s1 = lp + v;
                    y = 2.0f * lp - y;
                }
                last[(size_t) c] = y * feedback[(size_t) c].next();
                b.setSampleAt (c, i, y * wg + x * dg);
            }
        }
    }
private:
    double rate = 48000.0;
    std::vector<std::array<float, stages>> state;
    std::vector<float> last;
    Lfo lfo;
    Glide frequency, volume, dry, wet;
    std::vector<Glide> feedback;
    int counter = 0;
    float g = 0.0f;
    void setCorner (float hz)
    {
        const float t = (float) std::tan (pi * hz / rate);
        g = t / (1.0f + t);
    }
};

class Tremolo : public Effect
{
public:
    Tremolo() : Effect ("Tremolo", { plain ("Rate", "Hz", 0.5f, 20, 5, 1, 4), percent ("Depth", 50), choice ("Shape", { "Smooth (sine)", "Choppy (square)" }, 0) }) {}
    void prepare (double r, int, int) override { rate = r; phase = 0.0; }
    void reset() override { phase = 0.0; }
    void process (Buffer& b) override
    {
        const double inc = get (0) / rate;
        const float depth = pct (get (1));
        const bool square = get (2) > 0.5f;
        for (int i = 0; i < b.numFrames(); ++i)
        {
            const double s = std::sin ((2.0 * pi) * phase);
            const float lfo = square ? (float) std::tanh (s * 8.0) : (float) s;   // -1..1 (square: softened, no clicks)
            const float g = 1.0f - depth * 0.5f * (1.0f + lfo);
            for (int c = 0; c < b.numChannels(); ++c) b.setSampleAt (c, i, b.sampleAt (c, i) * g);
            phase += inc;
            if (phase >= 1.0) phase -= 1.0;
        }
    }
private:
    double rate = 48000.0, phase = 0.0;
};

// Reverb: Freeverb (Jezar at Dreampoint, 2000, public domain), with its published tunings: per pair of channels, 8 parallel comb
// filters with damping, then 4 all-passes in series, the right channel's delays 23 samples longer; room size sets the
// combs' feedback (0.7 .. 0.98), damping their low-pass, width how much the two sides cross
class Freeverb
{
public:
    void prepare (double rate)
    {
        static const int combs[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 }, allpasses[4] = { 556, 441, 341, 225 };
        const double scale = rate / 44100.0;
        for (int side = 0; side < 2; ++side)
        {
            for (int k = 0; k < 8; ++k) comb[side][k].size ((int) ((combs[k] + side * 23) * scale));
            for (int k = 0; k < 4; ++k) allpass[side][k].size ((int) ((allpasses[k] + side * 23) * scale));
        }
    }
    void reset()
    {
        for (auto& s : comb) for (auto& c : s) c.clear();
        for (auto& s : allpass) for (auto& a : s) a.clear();
    }
    // its settings glide over 10 ms, from fixed starting values (room 0.5, damping 0.5, wet 0.33, dry 0.4, width 1)
    void startGlides (double rate)
    {
        damp.prepare (rate, 0.5f * 0.4f, 0.01);
        feedback.prepare (rate, 0.5f * 0.28f + 0.7f, 0.01);
        dryGain.prepare (rate, 0.4f * 2.0f, 0.01);
        wet1.prepare (rate, 0.5f * 0.33f * 3.0f * 2.0f, 0.01);
        wet2.prepare (rate, 0.0f, 0.01);
    }
    void set (float roomSize, float damping, float width, float wet, float dry)
    {
        feedback.to (roomSize * 0.28f + 0.7f);
        damp.to (damping * 0.4f);
        const float w = wet * 3.0f;
        wet1.to (0.5f * w * (1.0f + width));
        wet2.to (0.5f * w * (1.0f - width));
        dryGain.to (dry * 2.0f);
    }
    void processStereo (float* left, float* right, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float input = (left[i] + right[i]) * gain;
            const float d = damp.next(), fb = feedback.next();
            float outL = 0.0f, outR = 0.0f;
            for (int k = 0; k < 8; ++k) { outL += comb[0][k].run (input, d, fb); outR += comb[1][k].run (input, d, fb); }
            for (int k = 0; k < 4; ++k) { outL = allpass[0][k].run (outL); outR = allpass[1][k].run (outR); }
            const float dg = dryGain.next(), w1 = wet1.next(), w2 = wet2.next();
            const float l = left[i], r = right[i];
            left[i] = outL * w1 + outR * w2 + l * dg;
            right[i] = outR * w1 + outL * w2 + r * dg;
        }
    }
    void processMono (float* x, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float input = x[i] * gain;
            const float d = damp.next(), fb = feedback.next();
            float out = 0.0f;
            for (int k = 0; k < 8; ++k) out += comb[0][k].run (input, d, fb);
            for (int k = 0; k < 4; ++k) out = allpass[0][k].run (out);
            const float dg = dryGain.next(), w1 = wet1.next();
            wet2.next();
            x[i] = out * w1 + x[i] * dg;
        }
    }
private:
    struct Comb
    {
        std::vector<float> buf;
        int at = 0;
        float last = 0.0f;
        void size (int n) { buf.assign ((size_t) std::max (1, n), 0.0f); at = 0; last = 0.0f; }
        void clear() { std::fill (buf.begin(), buf.end(), 0.0f); last = 0.0f; }
        float run (float x, float damp, float feedback)
        {
            const float out = buf[(size_t) at];
            last = out * (1.0f - damp) + last * damp;
            buf[(size_t) at] = x + last * feedback;
            at = (at + 1) % (int) buf.size();
            return out;
        }
    };
    struct AllPass
    {
        std::vector<float> buf;
        int at = 0;
        void size (int n) { buf.assign ((size_t) std::max (1, n), 0.0f); at = 0; }
        void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
        float run (float x)
        {
            const float held = buf[(size_t) at];
            buf[(size_t) at] = x + held * 0.5f;
            at = (at + 1) % (int) buf.size();
            return held - x;
        }
    };
    Comb comb[2][8];
    AllPass allpass[2][4];
    static constexpr float gain = 0.015f;
    Glide damp, feedback, dryGain, wet1, wet2;
};

class Reverb : public Effect
{
public:
    Reverb() : Effect ("Reverb", { percent ("Room size", 60), percent ("Damping", 40), percent ("Width", 100), percent ("Wet", 30), percent ("Dry", 80) }) {}
    void prepare (double r, int ch, int) override
    {
        reverbs.assign ((size_t) ((ch + 1) / 2), {});
        for (auto& v : reverbs) { v.prepare (r); v.startGlides (r); }
        rate = r;
    }
    void reset() override { for (auto& r : reverbs) { r.reset(); r.startGlides (rate); } }
    void process (Buffer& b) override
    {
        for (size_t k = 0; k < reverbs.size(); ++k)
        {
            auto& r = reverbs[k];
            r.set (pct (get (0)), pct (get (1)), pct (get (2)), pct (get (3)), pct (get (4)));
            const int c0 = (int) k * 2;
            if (c0 + 1 < b.numChannels()) r.processStereo (b.writeChannel (c0), b.writeChannel (c0 + 1), b.numFrames());
            else if (c0 < b.numChannels()) r.processMono (b.writeChannel (c0), b.numFrames());
        }
    }
    double tailSeconds() const override { return 1.5 + 8.0 * pct (get (0)); }
private:
    std::vector<Freeverb> reverbs;
    double rate = 48000.0;
};

// ---------------------------------------------------------------------------------------- distortion
class Saturation : public Effect
{
public:
    Saturation() : Effect ("Saturation", { decibels ("Drive", 0, 36, 12), percent ("Mix", 100), decibels ("Output", -24, 6, -6) }) {}
    void prepare (double, int, int) override {}
    void reset() override {}
    void process (Buffer& b) override
    {
        const float drive = dbToGain (get (0)), mix = pct (get (1)), out = dbToGain (get (2));
        const float norm = 1.0f / std::tanh (drive);   // a full-scale input stays near full scale
        for (int c = 0; c < b.numChannels(); ++c)
        {
            float* p = b.writeChannel (c);
            for (int i = 0; i < b.numFrames(); ++i)
                p[i] = (p[i] * (1.0f - mix) + std::tanh (p[i] * drive) * norm * mix) * out;
        }
    }
};

class BitCrusher : public Effect
{
public:
    BitCrusher() : Effect ("Bit Crusher", { plain ("Bits", "", 1, 16, 8, 0), plain ("Downsample", "x", 1, 32, 1, 0), percent ("Mix", 100) }) {}
    void prepare (double, int ch, int) override { held.assign ((size_t) ch, 0.0f); counter = 0; }
    void reset() override { std::fill (held.begin(), held.end(), 0.0f); counter = 0; }
    void process (Buffer& b) override
    {
        const float steps = std::pow (2.0f, get (0) - 1.0f);
        const int every = std::max (1, (int) get (1));
        const float mix = pct (get (2));
        for (int i = 0; i < b.numFrames(); ++i)
        {
            const bool take = counter == 0;
            counter = (counter + 1) % every;
            for (int c = 0; c < b.numChannels() && c < (int) held.size(); ++c)
            {
                const float x = b.sampleAt (c, i);
                if (take) held[(size_t) c] = std::round (x * steps) / steps;
                b.setSampleAt (c, i, x * (1.0f - mix) + held[(size_t) c] * mix);
            }
        }
    }
private:
    std::vector<float> held;
    int counter = 0;
};

// ---------------------------------------------------------------------------------------- Pitch and Time
// Pitch Shift with Signalsmith Stretch. The preview runs it as a stream (so it is heard ~0.1 s late); Apply renders
// the whole selection in one go (stretchAudio), which lines up exactly and has clean ends.
class PitchShift : public Effect
{
public:
    PitchShift() : Effect ("Pitch Shift", {
        plain ("Semitones", "st", -24, 24, 0, 0),
        plain ("Fine tune", "cents", -100, 100, 0, 0),
        choice ("Formants", { "Move with the pitch", "Keep (better for voices)" }, 0) }) {}
    double semitones() const { return get (0) + get (1) / 100.0; }
    void prepare (double r, int ch, int maxBlock) override
    {
        channels = std::max (1, ch);
        stretch.presetDefault (channels, (float) r);
        scratch.resize (channels, std::max (1, maxBlock));
        appliedSemis = std::numeric_limits<double>::quiet_NaN();
        appliedFormants = -1;
    }
    void reset() override { stretch.reset(); }
    void process (Buffer& b) override
    {
        const double s = semitones();
        const int f = (int) get (2);
        if (! (std::abs (s - appliedSemis) < 1.0e-9) || f != appliedFormants)
        {
            stretch.setTransposeSemitones ((float) s);
            stretch.setFormantFactor (1.0f, f == 1);
            appliedSemis = s;
            appliedFormants = f;
        }
        const int n = std::min (b.numFrames(), scratch.numFrames());
        const int ch = std::min (b.numChannels(), channels);
        for (int c = 0; c < ch; ++c) scratch.copyIn (c, 0, b, c, 0, n);
        for (int c = ch; c < channels; ++c) scratch.clear (c, 0, n);
        Buffer outView (b.channelPointers(), ch, 0, n);
        if (ch == channels)
            stretch.process (scratch.constChannelPointers(), n, outView.channelPointers(), n);
    }
    bool renderWhole (const Buffer& in, double rate, Buffer& out, bool) const override
    {
        out = stretchAudio (in, rate, in.numFrames(), semitones(), (int) get (2) == 1);
        return true;
    }

private:
    signalsmith::stretch::SignalsmithStretch<float> stretch;
    Buffer scratch;
    int channels = 2;
    double appliedSemis = 0;
    int appliedFormants = -1;
};

// ---------------------------------------------------------------------------------------- Restoration
class NoiseReduction : public Effect
{
public:
    NoiseReduction() : Effect ("Noise Reduction", {
        plain ("Reduction", "dB", 0, 40, 15, 1),
        plain ("Above noise", "dB", 0, 20, 6, 1),
        plain ("Smoothing", "Hz", 0, 1000, 150, 0, 150),
        millis ("Release", 10, 500, 100),
        choice ("Listen to", { "Cleaned audio", "Removed noise (to check)" }, 0) }) {}
    std::shared_ptr<const NoiseProfile> profile;

    void prepare (double r, int ch, int) override { denoiser.prepare (r, ch, profile); }
    void reset() override { denoiser.reset(); }
    void process (Buffer& b) override { denoiser.process (b, settings()); }
    bool renderWhole (const Buffer& in, double rate, Buffer& out, bool) const override
    {
        // the stream is latency() samples late: dropped from the start. 1.6.1: the denoiser starts open and settles in
        // ~100 ms, so the first moments of a file went through uncleaned (a burst at the start once a loud chain lifts
        // the room): before the start it now hears the first 0.5 s mirrored (no jump where they meet), after the end
        // the last 0.5 s mirrored - both are dropped
        SpectralDenoiser d;
        // no profile given (a chain, Repeat on another file): estimate it from the quietest moments of this audio
        d.prepare (rate, in.numChannels(), profile != nullptr ? profile : captureNoiseProfile (in, rate, -1, true));
        const int n = in.numFrames(), lat = SpectralDenoiser::latency();
        const int pad = std::min (n > 1 ? n - 1 : 0, (int) (rate * 0.5));
        Buffer work (in.numChannels(), pad + n + pad + lat);
        work.clear();
        for (int c = 0; c < in.numChannels(); ++c)
        {
            for (int i = 0; i < pad; ++i) work.setSampleAt (c, i, in.sampleAt (c, pad - i));             // x[pad] .. x[1]
            work.copyIn (c, pad, in, c, 0, n);
            for (int i = 0; i < pad; ++i) work.setSampleAt (c, pad + n + i, in.sampleAt (c, n - 2 - i));  // x[n-2] ..
        }
        d.process (work, settings());
        out.resize (in.numChannels(), n);
        for (int c = 0; c < in.numChannels(); ++c) out.copyIn (c, 0, work, c, pad + lat, n);
        return true;
    }
    std::string note() const override
    {
        if (profile == nullptr) return "No noise profile yet: select a few seconds of noise only, then Capture Noise Profile.";
        if (profile->automatic) return "Noise estimated from the quietest moments here. Better: select noise only, then Capture Noise Profile.";
        return "Noise profile captured from " + number (profile->seconds, 1) + " s of noise.";
    }
    void copyStateFrom (const Effect& o) override
    {
        if (auto* nr = dynamic_cast<const NoiseReduction*> (&o)) profile = nr->profile;
    }

private:
    SpectralDenoiser denoiser;
    SpectralDenoiser::Settings settings() const
    {
        return { get (0), get (1), get (2), get (3), (int) get (4) == 1 };
    }
};

// Click removal needs to look a little ahead and behind, so the preview runs it on overlapping chunks (chunk + context
// on both sides), which delays it by chunk + context; Apply repairs the whole selection at once.
class ClickRemoval : public Effect
{
public:
    ClickRemoval() : Effect ("Click Removal", {
        percent ("Sensitivity", 50),
        plain ("Longest click", "ms", 0.1f, 5.0f, 1.5f, 1),
        choice ("Listen to", { "Repaired audio", "Removed clicks (to check)" }, 0),
        choice ("Mouth clicks", { "Off", "On (tongue / lip clicks in pauses)" }, 0) }) {}
    // context: mouth clicks are judged against +-0.2 s around them (0.19.0); preview runs that much later
    static constexpr int chunk = 2048, context = 8192;
    // digital ticks (rebuilt sample by sample), then mouth clicks (turned down to the room); "Listen to" = both removed
    // (live: `spare` holds the original for Listen and `memory` gives the repairs their working arrays, both made in
    // prepare(); offline: nullptr, from the heap)
    static void clean (Buffer& b, double r, const Effect& fx, Buffer* spare = nullptr, std::pmr::memory_resource* memory = nullptr)
    {
        const bool listen = (int) fx.get (2) == 1, mouth = (int) fx.get (3) == 1;
        if (! listen)
        {
            repairClicks (b, r, -1, fx.get (0), fx.get (1), false, memory);
            if (mouth) removeMouthClicks (b, r, -1, fx.get (0), false, memory);
            return;
        }
        Buffer copy;
        if (spare == nullptr) copy = b;
        else for (int c = 0; c < b.numChannels(); ++c) spare->copyIn (c, 0, b, c, 0, b.numFrames());
        const Buffer& original = spare == nullptr ? copy : *spare;
        repairClicks (b, r, -1, fx.get (0), fx.get (1), false, memory);
        if (mouth) removeMouthClicks (b, r, -1, fx.get (0), false, memory);
        for (int c = 0; c < b.numChannels(); ++c)   // what was taken out
        {
            b.multiply (c, 0, b.numFrames(), -1.0f);
            b.addIn (c, 0, original, c, 0, b.numFrames());
        }
    }

    void prepare (double r, int ch, int maxBlock) override
    {
        rate = r;
        channels = std::max (1, ch);
        window.resize (channels, chunk + 2 * context);
        spare.resize (channels, chunk + 2 * context);
        // the repairs' working memory for one chunk (~40 bytes per sample and channel, see Restoration.h), with room
        // to spare; it starts afresh for every chunk (1.7.0: nothing allocated while the sound plays)
        const std::size_t frames = (std::size_t) (chunk + 2 * context);
        arena.assign (frames * (std::size_t) (64 * channels + 16) + (1u << 18), std::byte {});
        pool.emplace (arena.data(), arena.size(), std::pmr::new_delete_resource());
        inQ.assign ((size_t) channels, {});
        outQ.assign ((size_t) channels, {});
        for (int c = 0; c < channels; ++c)
        {
            inQ[(size_t) c].reserve ((size_t) (chunk + 2 * context + maxBlock + 16));
            outQ[(size_t) c].reserve ((size_t) (chunk + context + chunk + maxBlock + 16));
        }
        reset();
    }
    void reset() override
    {
        for (int c = 0; c < channels; ++c)
        {
            inQ[(size_t) c].assign ((size_t) context, 0.0f);            // silence "before" the start
            outQ[(size_t) c].assign ((size_t) (chunk + context), 0.0f);  // the delay
        }
    }
    void process (Buffer& b) override
    {
        const int n = b.numFrames();
        const int ch = std::min (b.numChannels(), channels);
        for (int c = 0; c < ch; ++c)
            inQ[(size_t) c].insert (inQ[(size_t) c].end(), b.readChannel (c), b.readChannel (c) + n);
        while ((int) inQ[0].size() >= chunk + 2 * context)
        {
            for (int c = 0; c < ch; ++c) window.copyIn (c, 0, inQ[(size_t) c].data(), chunk + 2 * context);
            Buffer view (window.channelPointers(), ch, 0, chunk + 2 * context);
            clean (view, rate, *this, &spare, &*pool);
            pool->release();
            for (int c = 0; c < ch; ++c)
            {
                outQ[(size_t) c].insert (outQ[(size_t) c].end(), window.readChannel (c, context), window.readChannel (c, context + chunk));
                inQ[(size_t) c].erase (inQ[(size_t) c].begin(), inQ[(size_t) c].begin() + chunk);
            }
        }
        for (int c = 0; c < ch; ++c)
        {
            std::copy (outQ[(size_t) c].begin(), outQ[(size_t) c].begin() + n, b.writeChannel (c));
            outQ[(size_t) c].erase (outQ[(size_t) c].begin(), outQ[(size_t) c].begin() + n);
        }
    }
    bool renderWhole (const Buffer& in, double r, Buffer& out, bool) const override
    {
        out = in;
        clean (out, r, *this);
        return true;
    }

private:
    double rate = 44100;
    int channels = 2;
    Buffer window, spare;
    std::vector<std::byte> arena;
    std::optional<std::pmr::monotonic_buffer_resource> pool;
    std::vector<std::vector<float>> inQ, outQ;
public:
    int latencySamples() const override { return chunk + context; }   // the live preview is this much late
};
} // namespace

const std::vector<EffectInfo>& builtInEffects()
{
    // Wuv's, then the other apps' (AppEffects.cpp), each group in menu order
    static const std::vector<EffectInfo> list = []
    {
        std::vector<EffectInfo> own {
        { "Dynamics", "Compressor" }, { "Dynamics", "Limiter" }, { "Dynamics", "Brickwall" }, { "Dynamics", "Noise Gate" }, { "Dynamics", "De-esser" },
        { "EQ and Filters", "Parametric EQ" }, { "EQ and Filters", "Graphic EQ" }, { "EQ and Filters", "High-pass" },
        { "EQ and Filters", "Low-pass" }, { "EQ and Filters", "Band-pass" }, { "EQ and Filters", "Notch / Hum Remover" },
        { "Time and Modulation", "Delay / Echo" }, { "Time and Modulation", "Reverb" }, { "Time and Modulation", "Chorus" },
        { "Time and Modulation", "Flanger" }, { "Time and Modulation", "Phaser" }, { "Time and Modulation", "Tremolo" },
        { "Distortion", "Saturation" }, { "Distortion", "Bit Crusher" },
        { "Pitch and Time", "Pitch Shift" },
        { "Restoration", "Noise Reduction" }, { "Restoration", "Click Removal" } };
        std::vector<EffectInfo> all;
        for (const char* group : { "Dynamics", "EQ and Filters", "Time and Modulation", "Distortion", "Pitch and Time", "Restoration" })
        {
            for (const auto& e : own) if (e.group == group) all.push_back (e);
            for (const auto& e : appEffects()) if (e.group == group) all.push_back (e);
        }
        return all;
    }();
    return list;
}

std::unique_ptr<Effect> createBuiltIn (const std::string& n)
{
    if (n == "Compressor") return std::make_unique<Compressor>();
    if (n == "Limiter") return std::make_unique<Limiter>();
    if (n == "Brickwall") return std::make_unique<Brickwall>();
    if (n == "Noise Gate") return std::make_unique<NoiseGate>();
    if (n == "De-esser") return std::make_unique<DeEsser>();
    if (n == "Parametric EQ") return std::make_unique<ParametricEq>();
    if (n == "Graphic EQ") return std::make_unique<GraphicEq>();
    if (n == "High-pass") return std::make_unique<PassFilter> (true);
    if (n == "Low-pass") return std::make_unique<PassFilter> (false);
    if (n == "Band-pass") return std::make_unique<BandPass>();
    if (n == "Notch / Hum Remover") return std::make_unique<HumRemover>();
    if (n == "Delay / Echo") return std::make_unique<Delay>();
    if (n == "Reverb") return std::make_unique<Reverb>();
    if (n == "Chorus") return std::make_unique<Chorus> (false);
    if (n == "Flanger") return std::make_unique<Chorus> (true);
    if (n == "Phaser") return std::make_unique<Phaser>();
    if (n == "Tremolo") return std::make_unique<Tremolo>();
    if (n == "Saturation") return std::make_unique<Saturation>();
    if (n == "Bit Crusher") return std::make_unique<BitCrusher>();
    if (n == "Pitch Shift") return std::make_unique<PitchShift>();
    if (n == "Noise Reduction") return std::make_unique<NoiseReduction>();
    if (n == "Click Removal") return std::make_unique<ClickRemoval>();
    if (auto e = createAppEffect (n)) return e;
    if (auto e = createChannelStripEffect (n)) return e;
    if (auto e = createResonanceEffect (n)) return e;
    if (n == "Deep Bass") return createDeepBass();   // (1.13.0; listed by bassEffects())
    if (n == "Bass Fuzz") return createBassFuzz();   // (1.16.0)
    return nullptr;
}

bool setNoiseProfile (Effect& e, std::shared_ptr<const NoiseProfile> p)
{
    auto* nr = dynamic_cast<NoiseReduction*> (&e);
    if (nr != nullptr) nr->profile = std::move (p);
    return nr != nullptr;
}

std::shared_ptr<const NoiseProfile> noiseProfileOf (const Effect& e)
{
    auto* nr = dynamic_cast<const NoiseReduction*> (&e);
    return nr != nullptr ? nr->profile : nullptr;
}

} // namespace fx
