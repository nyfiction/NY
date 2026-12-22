// Channel-strip effects (EffectsCore 1.7.0, 2026-12-11), made for Ox. See include/EffectsCore/ChannelStrip.h.
//
//   Channel EQ          high-pass and low-pass (clean Butterworth 6-48 dB/oct, or Mug Synth's filters and high-pass
//                       versions of them), low and high bands (shelf or bell), low-mid and high-mid bells
//   Channel Compressor  soft knee, peak or RMS, feed-forward or feedback, auto release, sidechain filter and key input,
//                       stereo link, auto makeup, parallel mix
//   Channel Gate        gate (with hysteresis and hold) or downward expander; key filters and key input
//   Console Drive       gentle saturation at twice the rate (Console, Tube, Tape, Iron)
//   Channel Limiter     three modes: Zero (no delay), Fast (~0.4 ms), Brickwall (the library's true-peak limiter)
//   Channel Ducker      (1.10.0) turns the sound down by a set depth while a key (another track: a kick) plays
//
// Where the sound comes from (all written for this library):
//  - the EQ's filters are "matched" second-order sections: the poles are the analog prototype's poles mapped exactly
//    (z = e^(sT)), and the zeros are chosen so the response equals the analog one at 0 Hz and at half the sample rate
//    and follows it (least squares) around the band's frequency (the magnitude-matching idea described by Martin
//    Vicanek, "Matched Second Order Digital Filters", 2016). Bells and shelves keep their analog shape up to the top of the range instead of being squeezed
//    towards half the sample rate as the bilinear transform squeezes them;
//  - the analog prototypes are the usual second-order bell, shelf, low- and high-pass (Butterworth for the slopes);
//  - dynamics: a gain computer with a quadratic soft knee (Giannoulis, Massberg and Reiss, "Digital Dynamic Range
//    Compressor Design", 2012) and attack / release smoothing of the gain reduction in decibels;
//  - Console Drive's oversampling: two parallel chains of first-order all-pass sections in z^-2 (a polyphase IIR
//    half-band filter, Valenzuela and Constantinides 1983), its coefficients from the elliptic design (Jacobi theta
//    series): almost no delay, unlike a linear-phase filter;
//  - Mug Synth's ladder, Vintage ladder and 12 dB filter come unchanged from Filters.h; their high-pass versions here
//    are written the same way (zero-delay feedback, one solve per sample).
#include "EffectsCore/ChannelStrip.h"
#include "EffectsCore/Dsp.h"
#include "EffectsCore/Filters.h"
#include "Matched.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>

namespace fx
{
std::unique_ptr<Effect> createBuiltIn (const std::string& name);   // (the Brickwall inside Channel Limiter)

namespace
{
ParamSpec level (const std::string& n, float lo, float hi, float def) { return { n, "dB", lo, hi, def, 0, {}, 1 }; }
ParamSpec freq (const std::string& n, float lo, float hi, float def) { return { n, "Hz", lo, hi, def, std::sqrt (lo * hi), {}, 0 }; }
ParamSpec time (const std::string& n, float lo, float hi, float def) { return { n, "ms", lo, hi, def, std::sqrt (lo * hi), {}, 1 }; }
ParamSpec amount (const std::string& n, float def) { return { n, "%", 0, 100, def, 0, {}, 0 }; }
ParamSpec value (const std::string& n, const std::string& unit, float lo, float hi, float def, int decimals, float skew = 0)
{
    return { n, unit, lo, hi, def, skew, {}, decimals };
}
ParamSpec options (const std::string& n, std::vector<std::string> c, int def) { return { n, {}, 0, (float) c.size() - 1, (float) def, 0, std::move (c), 0 }; }
ParamSpec onOff (const std::string& n, bool def) { return options (n, { "Off", "On" }, def ? 1 : 0); }

float decibels (float gain) { return gain > 1.0e-10f ? 20.0f * std::log10 (gain) : -200.0f; }
float fromDecibels (float db) { return std::exp (db * 0.11512925f); }   // 10^(db / 20)
// a one-pole smoothing coefficient for a time in ms (0: no smoothing)
float poleFor (double rate, double ms) { return ms <= 0.0 ? 0.0f : (float) std::exp (-1000.0 / (ms * rate)); }

// ------------------------------------------------------------------------------------------------ matched design
// the matched design (analog prototypes, matched(), inverted(), butterworth(), Section): src/Matched.h
using namespace detail;


// ------------------------------------------------------------------------------------------------ filter characters
// Mug Synth's filters expect a synth's levels; a mix's peaks reach full scale, so they get the signal 12 dB lower
// (their saturation then colours instead of distorting) and give it back after
constexpr float characterHeadroom = 0.25f;

// A four-pole high-pass ladder (the high-pass relative of Mug's Ladder24): four one-pole high-pass stages with the
// output fed back to the input, solved for each sample (zero-delay feedback); the input to the loop saturates.
// Each stage: hp = (1 - G) (x - s), its state moving as a one-pole low-pass's does. `mismatch` and `wander` make the
// Vintage version (each stage a little off, the corner drifting slowly).
struct LadderHighPass24
{
    float s[4] {};
    float mismatch[4] { 1, 1, 1, 1 };
    void reset() { s[0] = s[1] = s[2] = s[3] = 0.0f; }
    float process (float x, float g, float k)   // g = tan (pi fc / rate); k: feedback 0 .. ~4
    {
        float H[4], G[4];
        for (int i = 0; i < 4; ++i) { const float gi = g * mismatch[i]; G[i] = gi / (1.0f + gi); H[i] = 1.0f - G[i]; }
        // y4 = P u + S: P the four stages' gain, S what their states add
        float P = 1.0f, S = 0.0f;
        for (int i = 0; i < 4; ++i) { S = H[i] * S - H[i] * s[i]; P *= H[i]; }
        float y = std::tanh ((x - k * S) / (1.0f + k * P));
        for (int i = 0; i < 4; ++i)
        {
            const float v = (y - s[i]) * G[i], lp = v + s[i];
            s[i] = lp + v;
            y = y - lp;
        }
        return y * (1.0f + 0.35f * k);
    }
};

// A state-variable high-pass, 12 dB (the high-pass output of Mug's 12 dB filter, with its input saturation)
struct SynthHighPass12
{
    float s1 = 0, s2 = 0;
    void reset() { s1 = s2 = 0; }
    float process (float x, float cutoffHz, float emphasis, double rate)
    {
        const float g = std::tan (filters::piF * filters::corner (cutoffHz, rate) / (float) rate);
        const float k = 2.0f - 1.85f * emphasis;
        x = std::tanh (x);
        const float hp = (x - (k + g) * s1 - s2) / (1.0f + k * g + g * g);
        const float bp = g * hp + s1;
        s1 = g * hp + bp;
        const float lp = g * bp + s2;
        s2 = g * bp + lp;
        return hp;
    }
};

// The Vintage high-pass: the ladder at twice the rate (Mug's half-band filters, as its Vintage ladder), each stage
// up to 3 % off, the corner wandering slowly, a whisper of noise
struct VintageHighPass24
{
    LadderHighPass24 ladder;
    filters::Upsampler2x up;
    filters::Downsampler2x down;
    filters::SlowDrift wander;
    filters::Xorshift32 random;
    explicit VintageHighPass24 (uint32_t seed = 11) : wander (seed * 7u + 5u), random (seed * 17u + 3u)
    {
        filters::HalfBand::coefficients();
        filters::Xorshift32 r (seed * 97u + 29u);
        for (auto& m : ladder.mismatch) m = 1.0f + 0.03f * r.bipolar();
    }
    void reset() { ladder.reset(); up.reset(); down.reset(); }
    float process (float x, float cutoffHz, float k, double rate)
    {
        const float fc = std::clamp (cutoffHz * (1.0f + 0.015f * wander.process (rate)), 10.0f, (float) rate * 0.45f);
        const float g = std::tan (filters::piF * fc / (float) (2.0 * rate));
        float a, b;
        up.process (x + 3.0e-6f * random.bipolar(), a, b);
        const float ya = ladder.process (a, g, k), yb = ladder.process (b, g, k);
        return down.process (ya, yb);
    }
};

// ------------------------------------------------------------------------------------------------ Channel EQ
const std::vector<std::string> passTypes { "6 dB", "12 dB", "18 dB", "24 dB", "36 dB", "48 dB",
                                           "12 dB (Bright)", "24 dB (Ladder)", "24 dB Vintage" };
constexpr int cleanTypes = 6;
constexpr int typeBright = 6, typeLadder = 7, typeVintage = 8;
int orderOf (int type) { static const int o[] = { 1, 2, 3, 4, 6, 8 }; return o[std::clamp (type, 0, cleanTypes - 1)]; }

// One high-pass or low-pass slot: its own state for every type, so a type change can cross-fade from the old one
struct PassChannel
{
    std::array<Section, 5> clean;
    filters::Ladder24 ladderLow;
    filters::SynthLowPass12 csLow;
    filters::VintageLadder24 vintageLow;
    LadderHighPass24 ladderHigh;
    SynthHighPass12 csHigh;
    VintageHighPass24 vintageHigh;
    explicit PassChannel (uint32_t seed) : vintageLow (seed), vintageHigh (seed + 101u) {}
    void clearType (int type)
    {
        if (type < cleanTypes) for (auto& s : clean) s.clear();
        else if (type == typeBright) { csLow.reset(); csHigh.reset(); }
        else if (type == typeLadder) { ladderLow.reset(); ladderHigh.reset(); }
        else { vintageLow.reset(); vintageHigh.reset(); }
    }
};

class ChannelEq : public Effect, public BandView
{
public:
    enum Index { hpfOn, hpfFreq, hpfType, hpfRes, lpfOn, lpfFreq, lpfType, lpfRes,
                 lowGain, lowFreq, lowShape, lowQ, lmGain, lmFreq, lmQ, hmGain, hmFreq, hmQ,
                 highGain, highFreq, highShape, highQ, qStyle, output, count };
    ChannelEq() : Effect ("Channel EQ", {
        onOff ("HPF", false), freq ("HPF frequency", 16, 2000, 80), options ("HPF type", passTypes, 2), amount ("HPF resonance", 0),
        onOff ("LPF", false), freq ("LPF frequency", 500, 20000, 16000), options ("LPF type", passTypes, 1), amount ("LPF resonance", 0),
        level ("Low", -18, 18, 0), freq ("Low frequency", 20, 800, 100), options ("Low shape", { "Shelf", "Bell" }, 0),
        value ("Low Q", "", 0.3f, 4, 0.71f, 2, 1.0f),
        level ("Low-mid", -18, 18, 0), freq ("Low-mid frequency", 40, 4000, 400), value ("Low-mid Q", "", 0.3f, 8, 1.0f, 2, 1.0f),
        level ("High-mid", -18, 18, 0), freq ("High-mid frequency", 400, 18000, 2500), value ("High-mid Q", "", 0.3f, 8, 1.0f, 2, 1.0f),
        level ("High", -18, 18, 0), freq ("High frequency", 1000, 20000, 8000), options ("High shape", { "Shelf", "Bell" }, 0),
        value ("High Q", "", 0.3f, 4, 0.71f, 2, 1.0f),
        options ("Q style", { "Proportional (analog)", "Constant" }, 0), level ("Output", -12, 12, 0) }) {}

    void prepare (double r, int ch, int) override
    {
        rate = r;
        channels = std::max (1, ch);
        for (auto* p : { &high, &low })
        {
            p->state.clear();
            for (int c = 0; c < channels; ++c) p->state.emplace_back (59u + (uint32_t) c * 389u + 23u);
        }
        for (auto& b : bands) { b.state.assign ((size_t) channels, {}); b.old.assign ((size_t) channels, {}); }
        glide = poleFor (r, 20.0);
        fadeStep = (float) (1.0 / (0.02 * r));
        reset();
    }
    void reset() override
    {
        for (auto* p : { &high, &low })
        {
            for (auto& s : p->state) for (int t = 0; t < (int) passTypes.size(); ++t) s.clearType (t);
            p->type = p->oldType = (int) get (p == &high ? hpfType : lpfType);
            p->fade = 1.0f;
            p->on = get (p == &high ? hpfOn : lpfOn) >= 0.5f ? 1.0f : 0.0f;
            p->hz = get (p == &high ? hpfFreq : lpfFreq);
            p->res = res (p == &high ? hpfRes : lpfRes);
            designPass (*p, p == &high);
        }
        for (int i = 0; i < 4; ++i)
        {
            auto& b = bands[(size_t) i];
            for (auto& s : b.state) s.clear();
            b.fade = 1.0f;
            b.now = target (i);
            b.active = b.now.db != 0.0f;
            designBand (i);
            wasShelf[(size_t) i] = isShelf (i);
        }
        out = fromDecibels (get (output));
        countdown = 0;
    }
    int latencySamples() const override
    {
        // Mug's Vintage ladder (and its high-pass relative) run at twice the rate through linear-phase half-band
        // filters: 31 samples late; every other type has no delay
        const bool vh = get (hpfOn) >= 0.5f && (int) get (hpfType) == typeVintage, vl = get (lpfOn) >= 0.5f && (int) get (lpfType) == typeVintage;
        return vh || vl ? 31 : 0;
    }
    void process (Buffer& b) override
    {
        const int n = b.numFrames(), ch = std::min (b.numChannels(), channels);
        const float outTarget = fromDecibels (get (output));
        for (int i = 0; i < n; ++i)
        {
            if (countdown-- <= 0) { countdown = 15; update(); }   // settings glide: re-designed every 16 samples while moving
            for (int c = 0; c < ch; ++c)
            {
                float x = b.sampleAt (c, i);
                x = runPass (high, true, c, x);
                for (auto& band : bands)
                {
                    if (! band.active) continue;
                    const float y = (float) band.state[(size_t) c].run (x);
                    x = band.fade >= 1.0f ? y : y * band.fade + (float) band.old[(size_t) c].run (x) * (1.0f - band.fade);
                }
                x = runPass (low, false, c, x);
                b.setSampleAt (c, i, x * out);
            }
            out = outTarget + glide * (out - outTarget);
            for (auto& band : bands) if (band.fade < 1.0f) band.fade = std::min (1.0f, band.fade + fadeStep);
            stepPass (high, true);
            stepPass (low, false);
        }
    }
    double magnitudeAt (double f, double r) const override
    {
        double m = fromDecibels (get (output));
        if (get (hpfOn) >= 0.5f) m *= passMagnitude (true, f, r);
        if (get (lpfOn) >= 0.5f) m *= passMagnitude (false, f, r);
        for (int i = 0; i < 4; ++i) m *= std::abs (bandResponse (i, target (i), f, r));
        return m;
    }
    // BandView: 0 HPF, 1 Low, 2 Low-mid, 3 High-mid, 4 High, 5 LPF
    int bandCount() const override { return 6; }
    std::string bandName (int band) const override
    {
        static const char* names[] = { "HPF", "Low", "Low-mid", "High-mid", "High", "LPF" };
        return names[std::clamp (band, 0, 5)];
    }
    bool bandActive (int band) const override
    {
        if (band == 0) return get (hpfOn) >= 0.5f;
        if (band == 5) return get (lpfOn) >= 0.5f;
        return std::abs (target (band - 1).db) > 0.01f;
    }
    double bandMagnitudeAt (int band, double f, double r) const override
    {
        if (band == 0) return get (hpfOn) >= 0.5f ? passMagnitude (true, f, r) : 1.0;
        if (band == 5) return get (lpfOn) >= 0.5f ? passMagnitude (false, f, r) : 1.0;
        return std::abs (bandResponse (band - 1, target (band - 1), f, r));
    }
    std::string summary() const override
    {
        std::string s;
        auto add = [&s] (const std::string& part) { s += (s.empty() ? "" : ", ") + part; };
        if (get (hpfOn) >= 0.5f) add ("HPF " + valueText (hpfFreq));
        static const char* names[] = { "low", "low-mid", "high-mid", "high" };
        for (int i = 0; i < 4; ++i)
            if (std::abs (target (i).db) > 0.05f) add (std::string (names[i]) + " " + valueText (bandGain (i)));
        if (get (lpfOn) >= 0.5f) add ("LPF " + valueText (lpfFreq));
        return s.empty() ? "flat (no change)" : s;
    }

private:
    struct BandSetting { float hz = 1000, db = 0, q = 1; };
    struct Band
    {
        std::vector<Section> state, old;   // old: the shape before a shelf / bell switch, faded out over 20 ms
        BandSetting now;
        bool active = false;
        float fade = 1.0f;
    };
    struct Pass
    {
        std::vector<PassChannel> state;
        int type = 0, oldType = 0, sections = 0;
        bool firstOrder = false;
        float fade = 1.0f, on = 0.0f, hz = 1000, res = 0;
    };
    double rate = 48000.0;
    int channels = 2, countdown = 0;
    float glide = 0.0f, out = 1.0f, fadeStep = 0.001f;
    std::array<Band, 4> bands;
    Pass high, low;

    static int bandGain (int i) { static const int g[] = { lowGain, lmGain, hmGain, highGain }; return g[i]; }
    float res (int index) const { return get (index) / 100.0f; }
    BandSetting target (int i) const
    {
        static const int f[] = { lowFreq, lmFreq, hmFreq, highFreq }, q[] = { lowQ, lmQ, hmQ, highQ };
        return { get (f[i]), get (bandGain (i)), get (q[i]) };
    }
    bool isShelf (int i) const { return (i == 0 && get (lowShape) < 0.5f) || (i == 3 && get (highShape) < 0.5f); }
    // Proportional Q (as analog consoles): gentle, wide curves at small gains, narrower as the gain grows (the set Q
    // is reached at 9 dB); Constant: the Q as set
    // the band's section, designed from whichever of boost or cut has its poles lower (a high shelf's boost has them
    // at sqrt (gain) x f, beyond half the sample rate for a high band: the cut's are under f), the other made by inverting
    Biquad bandSection (int i, const BandSetting& s, double r) const
    {
        const bool highShelf = i == 3 && isShelf (i);
        BandSetting design = s;
        design.db = highShelf ? -std::abs (s.db) : std::abs (s.db);
        const auto c = matched (bandPrototype (i, design), s.hz, r);
        return design.db != s.db ? inverted (c) : c;
    }
    Analog bandPrototype (int i, const BandSetting& s) const
    {
        const double g = std::pow (10.0, s.db / 20.0);
        if (isShelf (i)) return i == 0 ? analogLowShelf (g, s.q) : analogHighShelf (g, s.q);
        const double q = get (qStyle) < 0.5f ? s.q * std::max (0.5, 0.5 + std::abs (s.db) / 18.0) : s.q;
        return analogBell (g, q);
    }
    std::complex<double> bandResponse (int i, const BandSetting& s, double f, double r) const
    {
        if (s.db == 0.0f) return 1.0;
        const auto c = bandSection (i, s, r);
        const std::complex<double> z1 = std::polar (1.0, -2.0 * pi * f / r), z2 = z1 * z1;
        return (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
    }
    void designBand (int i)
    {
        auto& b = bands[(size_t) i];
        if (! b.active) return;
        const auto c = bandSection (i, b.now, rate);
        for (auto& s : b.state) s.set (c);
    }
    // each setting moves 1/16 of a 20 ms glide per update: frequencies and Q in octaves, gains in decibels
    static bool approach (float& now, float to, float amount, bool logarithmic)
    {
        if (now == to) return false;
        if (logarithmic) now = std::exp (std::log (to) + amount * (std::log (now) - std::log (to)));
        else now = to + amount * (now - to);
        if (std::abs (now - to) < (logarithmic ? to * 1.0e-4f : 1.0e-3f)) now = to;
        return true;
    }
    void update()
    {
        const float step = std::pow (glide, 16.0f);
        for (int i = 0; i < 4; ++i)
        {
            const bool shelf = isShelf (i);
            shapeChanged[(size_t) i] = shelf != wasShelf[(size_t) i];
            wasShelf[(size_t) i] = shelf;
        }
        for (int i = 0; i < 4; ++i)
        {
            auto& b = bands[(size_t) i];
            const auto t = target (i);
            bool moved = approach (b.now.hz, t.hz, step, true);
            moved = approach (b.now.db, t.db, step, false) || moved;
            moved = approach (b.now.q, t.q, step, true) || moved;
            if (! moved && ! shapeChanged[(size_t) i]) continue;
            const bool wasActive = b.active;
            b.active = b.now.db != 0.0f;
            if (! b.active) continue;
            if (! wasActive) for (auto& s : b.state) s.clear();
            else if (shapeChanged[(size_t) i]) { std::copy (b.state.begin(), b.state.end(), b.old.begin()); b.fade = 0.0f; }
            designBand (i);
        }
        for (auto* p : { &high, &low })
        {
            const bool isHigh = p == &high;
            const float hz = get (isHigh ? hpfFreq : lpfFreq), r = res (isHigh ? hpfRes : lpfRes);
            const bool moved = approach (p->hz, hz, step, true);
            p->res = r;
            const int type = (int) get (isHigh ? hpfType : lpfType);
            if (type != p->type && p->fade >= 1.0f)   // a new type: cross-fade from the old over 20 ms
            {
                p->oldType = p->type;
                p->type = type;
                p->fade = 0.0f;
                for (auto& s : p->state) s.clearType (type);
                designPass (*p, isHigh);
            }
            else if (moved) designPass (*p, isHigh);
        }
    }
    std::array<bool, 4> shapeChanged {}, wasShelf { true, false, false, true };

    void designPass (Pass& p, bool isHigh)
    {
        if (p.type >= cleanTypes) return;
        double qs[4];
        p.sections = butterworth (orderOf (p.type), qs, p.firstOrder);
        for (auto& st : p.state)
        {
            int k = 0;
            if (p.firstOrder) st.clean[(size_t) k++].set (matched (isHigh ? analogHighPass1() : analogLowPass1(), p.hz, rate));
            for (int s = 0; s < p.sections; ++s)
                st.clean[(size_t) k++].set (matched (isHigh ? analogHighPass (qs[s]) : analogLowPass (qs[s]), p.hz, rate));
        }
    }
    float runType (Pass& p, bool isHigh, int c, int type, float x)
    {
        auto& st = p.state[(size_t) c];
        if (type < cleanTypes)
        {
            double y = x;
            const int stages = p.sections + (p.firstOrder ? 1 : 0);
            for (int s = 0; s < stages; ++s) y = st.clean[(size_t) s].run (y);
            return (float) y;
        }
        const float in = x * characterHeadroom, k = 3.6f * p.res;
        float y;
        if (type == typeBright)
            y = isHigh ? st.csHigh.process (in, p.hz, 0.9f * p.res, rate) : st.csLow.process (in, p.hz, 0.9f * p.res, rate);
        else if (type == typeLadder)
            y = isHigh ? st.ladderHigh.process (in, std::tan (filters::piF * filters::corner (p.hz, rate) / (float) rate), k)
                       : st.ladderLow.process (in, p.hz, k, rate);
        else
            y = isHigh ? st.vintageHigh.process (in, p.hz, k, rate) : st.vintageLow.process (in, p.hz, k, rate);
        return y / characterHeadroom;
    }
    float runPass (Pass& p, bool isHigh, int c, float x)
    {
        const bool wanted = get (isHigh ? hpfOn : lpfOn) >= 0.5f;
        if (p.on <= 0.0f && ! wanted) return x;
        if (p.on <= 0.0f) p.state[(size_t) c].clearType (p.type);   // switched on: from silence
        float y = runType (p, isHigh, c, p.type, x);
        if (p.fade < 1.0f) y = y * p.fade + runType (p, isHigh, c, p.oldType, x) * (1.0f - p.fade);
        return p.on >= 1.0f ? y : x + (y - x) * p.on;
    }
    void stepPass (Pass& p, bool isHigh)
    {
        const float move = (float) (1.0 / (0.02 * rate));   // 20 ms
        const bool wanted = get (isHigh ? hpfOn : lpfOn) >= 0.5f;
        if (p.on <= 0.0f && wanted) p.on = 1.0e-6f;
        p.on = std::clamp (p.on + (wanted ? move : -move), 0.0f, 1.0f);
        if (p.fade < 1.0f) p.fade = std::min (1.0f, p.fade + move);
    }
    // the response for drawing: the clean types exactly; Mug's filters by their linear model (as at low levels)
    double passMagnitude (bool isHigh, double f, double r) const
    {
        const int type = (int) get (isHigh ? hpfType : lpfType);
        const double fc = std::clamp ((double) get (isHigh ? hpfFreq : lpfFreq), 10.0, r * 0.45), rs = res (isHigh ? hpfRes : lpfRes);
        if (type < cleanTypes)
        {
            double qs[4];
            bool first = false;
            const int pairs = butterworth (orderOf (type), qs, first);
            const std::complex<double> z1 = std::polar (1.0, -2.0 * pi * f / r), z2 = z1 * z1;
            double m = 1.0;
            auto add = [&] (const Biquad& c) { m *= std::abs ((c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2)); };
            if (first) add (matched (isHigh ? analogHighPass1() : analogLowPass1(), fc, r));
            for (int s = 0; s < pairs; ++s) add (matched (isHigh ? analogHighPass (qs[s]) : analogLowPass (qs[s]), fc, r));
            return m;
        }
        // the zero-delay filters follow the analog model at the pre-warped frequency (the Vintage ones run at twice the rate)
        const double run = type == typeVintage ? 2.0 * r : r;
        const double w = std::tan (pi * std::min (f, r * 0.4999) / run) / std::tan (pi * fc / run);
        const std::complex<double> s (0.0, w);
        if (type == typeBright)
        {
            const double k = 2.0 - 1.85 * 0.9 * rs;
            return std::abs ((isHigh ? s * s : std::complex<double> (1.0)) / (s * s + k * s + 1.0));
        }
        const double k = 3.6 * rs;
        const std::complex<double> stage = isHigh ? s / (1.0 + s) : 1.0 / (1.0 + s), four = stage * stage * stage * stage;
        return std::abs (four / (1.0 + k * four)) * (1.0 + 0.35 * k);
    }
};

// ------------------------------------------------------------------------------------------------ dynamics parts
// How far a level is over the threshold, with the knee: 0 below, the overshoot above, and between them (within half
// the knee width each side) a quadratic that joins the two smoothly
float overshoot (float levelDb, float thresholdDb, float kneeDb)
{
    const float d = levelDb - thresholdDb;
    if (kneeDb <= 0.0f) return std::max (0.0f, d);
    if (2.0f * d < -kneeDb) return 0.0f;
    if (2.0f * d > kneeDb) return d;
    const float t = d + 0.5f * kneeDb;
    return t * t / (2.0f * kneeDb);
}

// A key signal's filters (a second-order high-pass and low-pass, matched), per channel
struct KeyFilter
{
    Section high, low;
    bool useHigh = false, useLow = false;
    void design (double rate, float highHz, float lowHz)
    {
        useHigh = highHz > 20.5f;
        useLow = lowHz < 19999.0f;
        if (useHigh) high.set (matched (analogHighPass (0.7071), highHz, rate));
        if (useLow) low.set (matched (analogLowPass (0.7071), lowHz, rate));
    }
    float run (float x)
    {
        double y = x;
        if (useHigh) y = high.run (y);
        if (useLow) y = low.run (y);
        return (float) y;
    }
    void clear() { high.clear(); low.clear(); }
};

void lowerTo (std::atomic<float>& deepest, float g)
{
    for (float old = deepest.load(); g < old && ! deepest.compare_exchange_weak (old, g);) {}
}

// ------------------------------------------------------------------------------------------------ Channel Compressor
class ChannelCompressor : public Effect, public SidechainInput, public DynamicsView
{
public:
    enum Index { threshold, ratio, knee, attack, release, autoRelease, detector, character, keyHighPass, keySource,
                 link, makeup, autoMakeup, mix, count };
    ChannelCompressor() : Effect ("Channel Compressor", {
        level ("Threshold", -60, 0, -18), value ("Ratio", ":1", 1, 20, 4, 1, 4), level ("Knee", 0, 24, 6),
        time ("Attack", 0.05f, 100, 10), time ("Release", 20, 2000, 150), onOff ("Auto release", false),
        options ("Detector", { "Peak", "RMS" }, 0), options ("Character", { "Clean (feed-forward)", "Smooth (feedback)", "Tube (1.5 ms look-ahead)" }, 0),
        freq ("Sidechain high-pass", 20, 500, 20), options ("Sidechain", { "Internal", "External" }, 0),
        amount ("Stereo link", 100), level ("Makeup", 0, 24, 0), onOff ("Auto makeup", false), amount ("Mix", 100) }) {}

    void prepare (double r, int ch, int) override
    {
        rate = r;
        channels = std::max (1, ch);
        perChannel.assign ((size_t) channels, {});
        holdSpan = std::max<std::int64_t> (1, (std::int64_t) std::lround (0.01 * r));
        for (auto& p : perChannel) p.held.reserve ((int) holdSpan + 1);
        tube.prepare (r, channels);
        reset();
    }
    // Tube (1.18.0) looks 1.5 ms ahead to catch peaks cleanly: the only character with a delay
    int latencySamples() const override { return get (character) >= 1.5f ? tube.lookAhead : 0; }
    void reset() override
    {
        for (auto& p : perChannel) { p.key.clear(); p.held.clear(); p.meanSquare = p.reduction = p.lastOut = 0.0f; }
        frame = 0;
        designedFor = -1.0f;
        averageReduction = 0.0f;
        makeupNow = makeupTarget();
        mixNow = get (mix) / 100.0f;
        deepest = 1.0f;
        detected = -200.0f;
        reduction = 0.0f;
        tube.reset();
        wasTube = get (character) >= 1.5f;
        switchFade = 1.0f;
    }
    void setSidechain (const Buffer* k) override { key = k; }
    float takeLowestGain() override { return deepest.exchange (1.0f); }
    float detectorDb() const override { return detected.load(); }
    float gainDb() const override { return -reduction.load(); }
    float curveDb (float in) const override
    {
        const float k = get (character) >= 1.5f ? get (knee) * Tube::kneeScale : get (knee);
        return in - overshoot (in, get (threshold), k) * (1.0f - 1.0f / get (ratio)) + makeupTarget();
    }
    std::string summary() const override
    {
        return valueText (threshold) + ", " + valueText (ratio) + ", " + (get (character) < 0.5f ? "clean" : get (character) < 1.5f ? "smooth" : "tube");
    }

    void process (Buffer& b) override
    {
        const int n = b.numFrames(), ch = std::min (b.numChannels(), channels);
        const bool tubeNow = get (character) >= 1.5f;
        if (tubeNow != wasTube && switchFade <= 0.0f)
        {   // silent for a moment: the other path starts from rest, its delay already in place
            wasTube = tubeNow;
            if (tubeNow) tube.reset(); else for (auto& p : perChannel) { p.held.clear(); p.meanSquare = p.reduction = p.lastOut = 0.0f; }
        }
        if (wasTube) { processTube (b, n, ch, tubeNow); return; }
        if (std::abs (get (keyHighPass) - designedFor) > 0.01f)
        {
            designedFor = get (keyHighPass);
            for (auto& p : perChannel) p.key.design (rate, designedFor, 20000.0f);
        }
        const bool feedback = get (character) >= 0.5f, rms = get (detector) >= 0.5f;
        const bool external = ! feedback && get (keySource) >= 0.5f && key != nullptr && key->numFrames() >= n && key->numChannels() > 0;
        const float t = get (threshold), w = get (knee), slope = feedback ? std::min (60.0f, get (ratio) - 1.0f) : 1.0f - 1.0f / get (ratio);
        // a feedback loop needs an attack of at least 1 ms to stay steady at high ratios
        const float att = poleFor (rate, std::max (get (attack), feedback ? 1.0f : 0.0f));
        const float rmsPole = poleFor (rate, 25.0), averagePole = poleFor (rate, 500.0), glide = poleFor (rate, 20.0);
        const float linked = get (link) / 100.0f, mixTarget = get (mix) / 100.0f, makeupTo = makeupTarget();
        const bool autoRel = get (autoRelease) >= 0.5f;
        const float fadeStep = (float) (1.0 / (0.005 * rate));
        float levels[8], blockDeepest = 1.0f, blockLevel = -200.0f;
        for (int i = 0; i < n; ++i)
        {
            // 1. what the detector hears, per channel (dB)
            float loudest = -200.0f;
            for (int c = 0; c < ch && c < 8; ++c)
            {
                auto& p = perChannel[(size_t) c];
                float x = feedback ? p.lastOut : external ? key->sampleAt (std::min (c, key->numChannels() - 1), i) : b.sampleAt (c, i);
                x = p.key.run (x);
                if (rms) { p.meanSquare = x * x + rmsPole * (p.meanSquare - x * x); levels[c] = 10.0f * std::log10 (p.meanSquare + 1.0e-20f); }
                else
                {
                    // Peak: the highest of the last 10 ms (a cycle of the rectified wave down to 50 Hz), so the gain
                    // doesn't rise and fall with the waveform itself (that ripple is distortion, and it would keep
                    // the gain short of the curve on steady sounds); rises still count at once
                    const float a = std::abs (x);
                    while (! p.held.empty() && p.held.back().second <= a) p.held.popBack();
                    p.held.pushBack (frame, a);
                    while (p.held.front().first <= frame - holdSpan) p.held.popFront();
                    levels[c] = decibels (p.held.front().second);
                }
                loudest = std::max (loudest, levels[c]);
            }
            blockLevel = std::max (blockLevel, loudest);
            // 2. the gain reduction each channel needs, smoothed (attack while it deepens, release while it recovers)
            float relMs = get (release);
            if (autoRel) relMs *= std::clamp (0.33f + averageReduction / 4.0f, 0.33f, 3.0f);   // longer, deeper: slower
            const float rel = poleFor (rate, relMs);
            float most = 0.0f;
            for (int c = 0; c < ch && c < 8; ++c)
            {
                auto& p = perChannel[(size_t) c];
                const float heard = loudest * linked + levels[c] * (1.0f - linked);
                const float wanted = overshoot (heard, t, w) * slope;
                p.reduction = wanted + (wanted > p.reduction ? att : rel) * (p.reduction - wanted);
                most = std::max (most, p.reduction);
            }
            averageReduction = most + averagePole * (averageReduction - most);
            makeupNow = makeupTo + glide * (makeupNow - makeupTo);
            mixNow = mixTarget + glide * (mixNow - mixTarget);
            // 3. the gain, and the dry signal mixed back in
            switchFade = tubeNow ? std::max (0.0f, switchFade - fadeStep) : std::min (1.0f, switchFade + fadeStep);
            for (int c = 0; c < ch; ++c)
            {
                auto& p = perChannel[(size_t) std::min (c, 7)];
                const float x = b.sampleAt (c, i), g = fromDecibels (-p.reduction);
                p.lastOut = x * g;
                const float wet = p.lastOut * fromDecibels (makeupNow);
                b.setSampleAt (c, i, (mixNow >= 1.0f ? wet : x + (wet - x) * mixNow) * switchFade);
            }
            blockDeepest = std::min (blockDeepest, fromDecibels (-most));
            ++frame;
        }
        key = nullptr;
        lowerTo (deepest, blockDeepest);
        detected = blockLevel;
        float now = 0.0f;
        for (int c = 0; c < ch && c < 8; ++c) now = std::max (now, perChannel[(size_t) c].reduction);
        reduction = now;
    }

private:
    struct PerChannel
    {
        KeyFilter key;
        SlidingQueue<float> held;
        float meanSquare = 0.0f, reduction = 0.0f, lastOut = 0.0f;
    };

    // Tube (1.18.0, made for Ox; measured on the owner's tube compressor-limiter with a drive pushed, and fitted to it on
    // tones, drums, bass and voice): a very wide soft knee into a ceiling; the lows (under 247 Hz) and the rest each
    // ridden by their own detector, which follows the wave with no hold, so the gain ripples inside low cycles (grit in
    // the lows only, levelling off) while higher notes stay clean; over 2 kHz hardly any reduction (the top stays open);
    // nothing split while the two gains agree (x times the high gain, plus the low band's and the top's differences only:
    // the crossovers never smear a hit); then peaks caught 1.5 ms ahead and let go in 2 ms (clean, no pumping highs).
    struct Tube
    {
        static constexpr float kneeScale = 3.0569f;
        struct Section { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
                         double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
        struct Lane { Section low[2], high[2], top[2]; };
        struct Band { double env = 0, slow = 0, fast = 0; };
        std::vector<Lane> lanes;
        Band band[2];
        std::vector<double> delayed, dryDelayed;   // channels x (lookAhead + 1), interleaved by position
        std::vector<double> needs, ramps;          // lookAhead + 1 each: the ceiling's needed gain, its lowest ahead
        SlidingQueue<double> lowest;
        double rampSum = 0, ceilingGain = 1, rate = 48000;
        int lookAhead = 72, channels = 2, warming = 0;   // warming: samples until the delayed output is real
        std::int64_t at = 0;
        Section design (double fc, bool high) const
        {
            const double w0 = 2 * 3.14159265358979 * fc / rate, c = std::cos (w0), al = std::sin (w0) / (2 * 0.70710678), a0 = 1 + al;
            Section s; s.b0 = (high ? (1 + c) / 2 : (1 - c) / 2) / a0; s.b1 = (high ? -(1 + c) : (1 - c)) / a0; s.b2 = s.b0;
            s.a1 = -2 * c / a0; s.a2 = (1 - al) / a0; return s;
        }
        void prepare (double r, int ch)
        {
            rate = r; channels = std::max (1, ch);
            lookAhead = std::max (1, (int) std::lround (0.0015 * r));
            lanes.assign ((size_t) channels, {});
            delayed.assign ((size_t) (channels * (lookAhead + 1)), 0.0);
            dryDelayed.assign (delayed.size(), 0.0);
            needs.assign ((size_t) (lookAhead + 1), 1.0);
            ramps.assign ((size_t) (lookAhead + 1), 0.0);
            lowest.reserve (lookAhead + 2);
            reset();
        }
        void reset()
        {
            for (auto& l : lanes)
                for (int k = 0; k < 2; ++k)
                {
                    l.low[k] = design (247.0, false); l.high[k] = design (247.0, true); l.top[k] = design (2002.0, true);
                }
            band[0] = band[1] = {};
            std::fill (delayed.begin(), delayed.end(), 0.0);
            std::fill (dryDelayed.begin(), dryDelayed.end(), 0.0);
            std::fill (needs.begin(), needs.end(), 1.0);
            std::fill (ramps.begin(), ramps.end(), 0.0);
            lowest.clear(); rampSum = 0; ceilingGain = 1; at = 0; warming = lookAhead + (int) std::lround (0.005 * rate);
        }
    } tube;
    bool wasTube = false;
    float switchFade = 1.0f;

    void processTube (Buffer& b, int n, int ch, bool tubeNow)
    {
        const double t = get (threshold), w = get (knee) * Tube::kneeScale, slope = 1.0 - 1.0 / get (ratio);
        const auto pole = [this] (double ms) { return ms <= 0.0 ? 0.0 : std::exp (-1000.0 / (ms * rate)); };
        const double attLow = pole (get (attack)), attHigh = pole (get (attack) / 30.0);
        const double relLow = pole (get (release)), relHigh = pole (get (release));
        const double fastLow = pole (0.3142), fastHigh = pole (2.324), ceilRel = pole (2.0), share = 0.5591, topDepth = 0.0087;
        const double ceiling = 0.70794578;   // -3 dBFS
        const float mixTarget = get (mix) / 100.0f, makeupTo = makeupTarget(), glide = poleFor (rate, 20.0);
        const float fadeStep = (float) (1.0 / (0.005 * rate));
        const int L = tube.lookAhead, span = L + 1;
        float blockDeepest = 1.0f, blockLevel = -200.0f;
        auto over = [&] (double x) { return (double) overshoot ((float) x, (float) t, (float) w); };
        for (int i = 0; i < n; ++i)
        {
            makeupNow = makeupTo + glide * (makeupNow - makeupTo);
            mixNow = mixTarget + glide * (mixNow - mixTarget);
            double x[8] = {}, low[8] = {}, high[8] = {}, top[8] = {}, aLow = 0, aHigh = 0;
            for (int c = 0; c < ch && c < 8; ++c)
            {
                auto& l = tube.lanes[(size_t) c];
                x[c] = b.sampleAt (c, i);
                low[c] = l.low[1].run (l.low[0].run (x[c]));
                high[c] = l.high[1].run (l.high[0].run (x[c]));
                top[c] = l.top[1].run (l.top[0].run (x[c]));
                aLow = std::max (aLow, std::abs (low[c])); aHigh = std::max (aHigh, std::abs (high[c]));
            }
            blockLevel = std::max (blockLevel, decibels ((float) std::max (aLow, aHigh)));
            double red[2];
            for (int k = 0; k < 2; ++k)
            {
                auto& s = tube.band[k];
                const double a = k == 0 ? aLow : aHigh, fast = k == 0 ? fastLow : fastHigh;
                s.env = a > s.env ? a : a + fast * (s.env - a);
                const double want = over (20.0 * std::log10 (s.env + 1.0e-12)) * slope;
                const double att = k == 0 ? attLow : attHigh, rel = k == 0 ? relLow : relHigh;
                s.fast = want > s.fast ? want + att * (s.fast - want) : want + fast * (s.fast - want);
                s.slow = want > s.slow ? want + att * (s.slow - want) : want + rel * (s.slow - want);
                red[k] = share * s.fast + (1.0 - share) * s.slow;
            }
            const double mk = fromDecibels (makeupNow);
            const double gLow = std::pow (10.0, -red[0] / 20.0) * mk, gHigh = std::pow (10.0, -red[1] / 20.0) * mk;
            const double gTop = std::pow (10.0, -topDepth * red[1] / 20.0) * mk;
            // the ceiling: what this sample needs, the lowest of the next 1.5 ms, ramped over that time
            double y[8] = {}, peak = 0;
            for (int c = 0; c < ch && c < 8; ++c)
            {
                y[c] = x[c] * gHigh + low[c] * (gLow - gHigh) + top[c] * (gTop - gHigh);
                peak = std::max (peak, std::abs (y[c]));
            }
            const double need = peak > ceiling ? ceiling / peak : 1.0;
            const int slot = (int) (tube.at % span);
            tube.needs[(size_t) slot] = need;
            while (! tube.lowest.empty() && tube.lowest.back().second >= need) tube.lowest.popBack();
            tube.lowest.pushBack (tube.at, need);
            while (tube.lowest.front().first < tube.at - L) tube.lowest.popFront();
            const double lowestNow = tube.lowest.front().second;   // over the delayed sample's next 1.5 ms
            tube.rampSum += lowestNow - tube.ramps[(size_t) slot];   // (the mean of the last span values)
            tube.ramps[(size_t) slot] = lowestNow;
            const int oldest = (int) ((tube.at + 1) % span);
            const double wantGain = std::min (lowestNow, tube.rampSum / (double) std::min<std::int64_t> (tube.at + 1, span));
            tube.ceilingGain = wantGain < tube.ceilingGain ? wantGain : wantGain + ceilRel * (tube.ceilingGain - wantGain);
            // out: the sample of 1.5 ms ago
            for (int c = 0; c < ch && c < 8; ++c)
            {
                const size_t in = (size_t) (slot * tube.channels + c), out = (size_t) (oldest * tube.channels + c);
                tube.delayed[in] = y[c]; tube.dryDelayed[in] = x[c];
                const double wet = (L == 0 ? y[c] : tube.delayed[out]) * tube.ceilingGain;
                const double dry = L == 0 ? x[c] : tube.dryDelayed[out];
                b.setSampleAt (c, i, (float) ((mixNow >= 1.0f ? wet : dry + (wet - dry) * mixNow) * switchFade));
            }
            // (after a switch: silent until the delayed output and the band filters have settled, then a 5 ms fade in)
            if (tube.warming > 0) { --tube.warming; switchFade = 0.0f; }
            else switchFade = tubeNow ? std::min (1.0f, switchFade + fadeStep) : std::max (0.0f, switchFade - fadeStep);
            ++tube.at;
            const float most = (float) std::max (red[0], red[1]) + std::max (0.0f, -decibels ((float) tube.ceilingGain));
            blockDeepest = std::min (blockDeepest, fromDecibels (-most));
            for (auto& p : perChannel) p.reduction = most;
        }
        key = nullptr;
        lowerTo (deepest, blockDeepest);
        detected = blockLevel;
        reduction = perChannel.empty() ? 0.0f : perChannel[0].reduction;
    }
    double rate = 48000.0;
    int channels = 2;
    std::int64_t holdSpan = 480, frame = 0;
    std::vector<PerChannel> perChannel;
    const Buffer* key = nullptr;
    float designedFor = -1.0f, averageReduction = 0.0f, makeupNow = 0.0f, mixNow = 1.0f;
    std::atomic<float> deepest { 1.0f }, detected { -200.0f }, reduction { 0.0f };
    // Auto makeup gives back half of what a full-scale level loses
    float makeupTarget() const
    {
        float m = get (makeup);
        if (get (autoMakeup) >= 0.5f) m += 0.5f * overshoot (0.0f, get (threshold), get (knee)) * (1.0f - 1.0f / get (ratio));
        return m;
    }
};

// ------------------------------------------------------------------------------------------------ Channel Gate
class ChannelGate : public Effect, public SidechainInput, public DynamicsView
{
public:
    enum Index { mode, threshold, range, ratio, attack, hold, release, hysteresis, keyHighPass, keyLowPass, keySource, listen, count };
    ChannelGate() : Effect ("Channel Gate", {
        options ("Mode", { "Gate", "Expander" }, 0), level ("Threshold", -80, 0, -45), level ("Range", 0, 80, 40),
        value ("Ratio", ":1", 1, 8, 2, 1, 2), time ("Attack", 0.05f, 50, 0.5f), time ("Hold", 0, 500, 50),
        time ("Release", 5, 2000, 150), level ("Hysteresis", 0, 12, 4),
        freq ("Key high-pass", 20, 2000, 20), freq ("Key low-pass", 1000, 20000, 20000),
        options ("Key", { "Internal", "External" }, 0), options ("Listen", { "Off", "Key (to tune its filters)" }, 0) }) {}

    void prepare (double r, int ch, int) override
    {
        rate = r;
        channels = std::max (1, ch);
        filters.assign ((size_t) channels, {});
        reset();
    }
    void reset() override
    {
        for (auto& f : filters) f.clear();
        designed[0] = designed[1] = -1.0f;
        envelope = 0.0f;
        gain = get (range) > 0.0f ? -get (range) : 0.0f;
        open = false;
        holdLeft = 0;
        deepest = 1.0f;
        detected = -200.0f;
        now = gain;
    }
    void setSidechain (const Buffer* k) override { key = k; }
    float takeLowestGain() override { return deepest.exchange (1.0f); }
    float detectorDb() const override { return detected.load(); }
    float gainDb() const override { return now.load(); }
    float curveDb (float in) const override { return in + staticGain (in, in > get (threshold)); }
    std::string summary() const override { return valueText (mode) + ", " + valueText (threshold) + ", range " + valueText (range); }

    void process (Buffer& b) override
    {
        const int n = b.numFrames(), ch = std::min (b.numChannels(), channels);
        if (get (keyHighPass) != designed[0] || get (keyLowPass) != designed[1])
        {
            designed[0] = get (keyHighPass);
            designed[1] = get (keyLowPass);
            for (auto& f : filters) f.design (rate, designed[0], designed[1]);
        }
        const bool external = get (keySource) >= 0.5f && key != nullptr && key->numFrames() >= n && key->numChannels() > 0;
        const bool listening = get (listen) >= 0.5f, gate = get (mode) < 0.5f;
        const float t = get (threshold), closeAt = t - get (hysteresis);
        const float att = poleFor (rate, get (attack)), rel = poleFor (rate, get (release)), fall = poleFor (rate, 20.0);
        const int holdSamples = (int) std::lround (get (hold) * 0.001 * rate);
        float blockDeepest = 1.0f, blockLevel = -200.0f;
        for (int i = 0; i < n; ++i)
        {
            // the key's peak level (instant rise, 20 ms fall), the loudest channel
            float peak = 0.0f;
            for (int c = 0; c < ch; ++c)
            {
                const float x = external ? key->sampleAt (std::min (c, key->numChannels() - 1), i) : b.sampleAt (c, i);
                const float k = filters[(size_t) c].run (x);
                peak = std::max (peak, std::abs (k));
                if (listening) b.setSampleAt (c, i, k);
            }
            envelope = peak > envelope ? peak : peak + fall * (envelope - peak);
            const float levelDb = decibels (envelope);
            blockLevel = std::max (blockLevel, levelDb);
            // open above the threshold; closed again only under threshold - hysteresis, once the hold has passed
            if (levelDb > t) { open = true; holdLeft = holdSamples; }
            else if (holdLeft > 0) --holdLeft;
            else if (! gate || levelDb < closeAt) open = false;
            float wanted = gate ? (open ? 0.0f : -get (range)) : (open || holdLeft > 0 ? 0.0f : staticGain (levelDb, false));
            if (! gate && holdLeft > 0) wanted = std::max (wanted, gain);   // the expander holds its gain too
            gain = wanted + (wanted > gain ? att : rel) * (gain - wanted);
            if (listening) continue;
            const float g = fromDecibels (gain);
            for (int c = 0; c < ch; ++c) b.setSampleAt (c, i, b.sampleAt (c, i) * g);
            blockDeepest = std::min (blockDeepest, g);
        }
        key = nullptr;
        lowerTo (deepest, blockDeepest);
        detected = blockLevel;
        now = gain;
    }

private:
    double rate = 48000.0;
    int channels = 2, holdLeft = 0;
    std::vector<KeyFilter> filters;
    const Buffer* key = nullptr;
    float designed[2] { -1, -1 }, envelope = 0.0f, gain = 0.0f;
    bool open = false;
    std::atomic<float> deepest { 1.0f }, detected { -200.0f }, now { 0.0f };
    // the gain (dB) for a steady level: a gate is open or closed; an expander turns down by (ratio - 1) dB for every
    // dB under the threshold, down to the range
    float staticGain (float levelDb, bool isOpen) const
    {
        if (get (mode) < 0.5f) return isOpen ? 0.0f : -get (range);
        const float under = get (threshold) - levelDb;
        return under <= 0.0f ? 0.0f : -std::min (get (range), under * (get (ratio) - 1.0f));
    }
};

// ------------------------------------------------------------------------------------------------ Channel Ducker
// (1.10.0, 2026-12-14, made for Ox: a bass ducked by the kick.) Listens only to the key (the sidechain): with none it
// leaves the sound alone. The key's level is followed (instant rise, 10 ms fall) against its own recent peak, which
// falls 6 dB a second: the ducker fires while the key is within Trigger dB of that peak (and above -60 dBFS), so a
// quiet and a loud kick track duck alike without a threshold to set. While it fires (and for Hold after) the gain
// goes to -Depth dB in Attack; then it comes back in Release (time constants of a one-pole smoother in decibels).
// No delay; nothing allocates in process().
class ChannelDucker : public Effect, public SidechainInput
{
public:
    enum Index { depth, attack, hold, release, trigger, count };
    ChannelDucker() : Effect ("Channel Ducker", {
        level ("Depth", 0, 12, 4), time ("Attack", 0.1f, 20, 1), time ("Hold", 0, 200, 10), time ("Release", 20, 1000, 120),
        level ("Trigger", 3, 30, 12) }) {}

    void prepare (double r, int ch, int) override
    {
        rate = r;
        channels = std::max (1, ch);
        reset();
    }
    void reset() override
    {
        envelope = 0.0f;
        peakDb = -200.0f;
        gain = 0.0f;
        firing = false;
        holdLeft = 0;
        deepest = 1.0f;
    }
    void setSidechain (const Buffer* k) override { key = k; }
    float takeLowestGain() override { return deepest.exchange (1.0f); }
    std::string summary() const override { return "depth " + valueText (depth) + ", release " + valueText (release); }

    void process (Buffer& b) override
    {
        const int n = b.numFrames(), ch = std::min (b.numChannels(), channels);
        const bool keyed = key != nullptr && key->numFrames() >= n && key->numChannels() > 0;
        const float att = poleFor (rate, get (attack)), rel = poleFor (rate, get (release)), fall = poleFor (rate, 10.0);
        const float peakFall = (float) (6.0 / rate), down = -get (depth), within = get (trigger);
        const int holdSamples = (int) std::lround (get (hold) * 0.001 * rate);
        float blockDeepest = 1.0f;
        for (int i = 0; i < n; ++i)
        {
            float level = 0.0f;
            if (keyed)
                for (int c = 0; c < key->numChannels(); ++c) level = std::max (level, std::abs (key->sampleAt (c, i)));
            envelope = level > envelope ? level : level + fall * (envelope - level);
            const float levelDb = decibels (envelope);
            peakDb = std::max (levelDb, peakDb - peakFall);
            const float fireAt = std::max (peakDb - within, -60.0f);
            if (levelDb > fireAt) { firing = true; holdLeft = holdSamples; }
            else if (holdLeft > 0) --holdLeft;
            else if (levelDb < fireAt - 3.0f) firing = false;   // (3 dB of hysteresis)
            const float wanted = firing || holdLeft > 0 ? down : 0.0f;
            gain = wanted + (wanted < gain ? att : rel) * (gain - wanted);
            if (gain > -0.0001f) continue;
            const float g = fromDecibels (gain);
            for (int c = 0; c < ch; ++c) b.setSampleAt (c, i, b.sampleAt (c, i) * g);
            blockDeepest = std::min (blockDeepest, g);
        }
        key = nullptr;
        lowerTo (deepest, blockDeepest);
    }

private:
    double rate = 48000.0;
    int channels = 2, holdLeft = 0;
    const Buffer* key = nullptr;
    float envelope = 0.0f, peakDb = -200.0f, gain = 0.0f;
    bool firing = false;
    std::atomic<float> deepest { 1.0f };
};

// ------------------------------------------------------------------------------------------------ Console Drive
// The polyphase IIR half-band filter: two chains of first-order all-passes in z^-2; `count` sections in all,
// alternately in each chain. Coefficients from the elliptic design (the nome q from the transition width, then each
// section's coefficient from the Jacobi theta series).
std::vector<double> halfBandCoefficients (int count, double transition)
{
    const double t = std::tan ((1.0 - 2.0 * transition) * pi / 4.0), k = t * t;
    const double kk = std::pow (1.0 - k * k, 0.25), e = 0.5 * (1.0 - kk) / (1.0 + kk), e4 = std::pow (e, 4.0);
    const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
    const int order = 2 * count + 1;
    std::vector<double> c ((size_t) count);
    for (int i = 0; i < count; ++i)
    {
        const int m = i + 1;
        double num = 0.0, den = 0.0;
        for (int j = 0; j < 20; ++j) num += (j % 2 ? -1.0 : 1.0) * std::pow (q, j * (j + 1)) * std::sin ((2 * j + 1) * m * pi / order);
        for (int j = 1; j < 20; ++j) den += (j % 2 ? -1.0 : 1.0) * std::pow (q, j * j) * std::cos (2 * j * m * pi / order);
        const double w = 2.0 * std::pow (q, 0.25) * num / (1.0 + 2.0 * den), w2 = w * w;
        const double x = std::sqrt ((1.0 - w2 * k) * (1.0 - w2 / k)) / (1.0 + w2);
        c[(size_t) i] = (1.0 - x) / (1.0 + x);
    }
    return c;
}

struct AllPassChain
{
    static constexpr int most = 6;
    double c[most] {}, x1[most] {}, y1[most] {};
    int n = 0;
    double run (double x)
    {
        for (int i = 0; i < n; ++i)
        {
            const double y = c[i] * (x - y1[i]) + x1[i];
            x1[i] = x;
            y1[i] = y;
            x = y;
        }
        return x;
    }
    void clear() { for (int i = 0; i < most; ++i) x1[i] = y1[i] = 0.0; }
};

// 2x up and down with the half-band filter (10 sections: images and aliases ~100 dB down, flat to 20 kHz at 44.1 kHz)
struct IirOversampler
{
    AllPassChain upEven, upOdd, downEven, downOdd;
    double heldOdd = 0.0;
    IirOversampler()
    {
        static const auto coefs = halfBandCoefficients (10, 0.0255);
        for (int i = 0; i < 10; ++i)
        {
            auto& up = i % 2 == 0 ? upEven : upOdd;
            auto& down = i % 2 == 0 ? downEven : downOdd;
            up.c[up.n++] = coefs[(size_t) i];
            down.c[down.n++] = coefs[(size_t) i];
        }
    }
    void clear() { upEven.clear(); upOdd.clear(); downEven.clear(); downOdd.clear(); heldOdd = 0.0; }
    void up (double x, double& first, double& second) { first = upEven.run (x); second = upOdd.run (x); }
    double down (double first, double second)
    {
        const double y = 0.5 * (downEven.run (first) + downOdd.run (heldOdd));
        heldOdd = second;
        return y;
    }
};

class ConsoleDrive : public Effect, public DriveView
{
public:
    enum Index { drive, character, outputLevel, mix, count };
    ConsoleDrive() : Effect ("Console Drive", { amount ("Drive", 30), options ("Character", { "Console", "Tube", "Tape", "Iron" }, 0),
                                                level ("Output", -12, 12, 0), amount ("Mix", 100) }) {}
    void prepare (double r, int ch, int) override
    {
        rate = r;
        channels = std::max (1, ch);
        state.assign ((size_t) channels, {});
        reset();
    }
    void reset() override
    {
        for (auto& s : state) for (auto& p : s.path) p.clear();
        live = 0;
        fade = 1.0f;
        voice[0] = voicing ((int) get (character));
        for (auto& s : state) s.path[0].design (voice[0], rate);
        driveNow = driveGain();
        outNow = fromDecibels (get (outputLevel));
        mixNow = get (mix) / 100.0f;
    }
    std::string summary() const override { return valueText (character) + ", " + valueText (drive); }
    float shapeAt (float x) const override
    {
        const auto v = voicing ((int) get (character));
        const double g = driveGain(), tb = std::tanh (v.bias);
        return (float) ((std::tanh (g * x + v.bias) - tb) / (g * (1.0 - tb * tb)));
    }
    float takeInputPeak() override { return inputPeak.exchange (0.0f); }
    void process (Buffer& b) override
    {
        const int type = (int) get (character), ch = std::min (b.numChannels(), channels);
        float loudest = 0.0f;
        for (int c = 0; c < ch; ++c) loudest = std::max (loudest, b.peak (c, 0, b.numFrames()));
        for (float old = inputPeak.load(); loudest > old && ! inputPeak.compare_exchange_weak (old, loudest);) {}
        if (type != voice[live].type && fade >= 1.0f)
        {
            // a new character: a copy of the running path takes it on, and the sound cross-fades to it over 20 ms
            const int next = 1 - live;
            voice[next] = voicing (type);
            for (auto& s : state) { s.path[next] = s.path[live]; s.path[next].design (voice[next], rate); }
            live = next;
            fade = 0.0f;
        }
        const float glide = poleFor (rate, 20.0), driveTo = driveGain(), outTo = fromDecibels (get (outputLevel)), mixTo = get (mix) / 100.0f;
        const float fadeStep = (float) (1.0 / (0.02 * rate));
        const double dcPole = std::exp (-2.0 * pi * 2.0 / rate);   // 2 Hz: -0.04 dB at 20 Hz
        for (int i = 0; i < b.numFrames(); ++i)
        {
            driveNow = driveTo + glide * (driveNow - driveTo);
            outNow = outTo + glide * (outNow - outTo);
            mixNow = mixTo + glide * (mixNow - mixTo);
            for (int c = 0; c < ch; ++c)
            {
                auto& s = state[(size_t) c];
                const float dry = b.sampleAt (c, i);
                double y = s.path[live].run (dry, voice[live], driveNow, dcPole);
                if (fade < 1.0f) y = y * fade + s.path[1 - live].run (dry, voice[1 - live], driveNow, dcPole) * (1.0f - fade);
                const float wet = (float) y * outNow;
                b.setSampleAt (c, i, mixNow >= 1.0f ? wet : dry + (wet - dry) * mixNow);
            }
            if (fade < 1.0f) fade = std::min (1.0f, fade + fadeStep);
        }
    }
private:
    // Tape: the highs are lifted into the curve and lowered after it (they saturate first, as on tape), plus the
    // replay head's low bump; Iron: the lows are lifted into it instead (a transformer's core saturates with the bass);
    // Tube: a strongly uneven curve (even harmonics); Console: a slightly uneven one
    struct Voicing { int type = 0; float bias = 0.0f; bool emphasis = false, bump = false; };
    static Voicing voicing (int type)
    {
        return { type, type == 1 ? 0.3f : type == 3 ? 0.12f : type == 0 ? 0.08f : 0.0f, type == 2 || type == 3, type == 2 };
    }
    struct Path
    {
        IirOversampler over;
        Section pre, post, head;
        double dc = 0.0;
        void clear() { over.clear(); pre.clear(); post.clear(); head.clear(); dc = 0.0; }
        void design (const Voicing& v, double rate)
        {
            if (v.type == 2) { pre.set (matched (analogHighShelf (fromDecibels (5), 0.6), 6000, rate)); post.set (matched (analogHighShelf (fromDecibels (-5), 0.6), 6000, rate)); }
            if (v.type == 3) { pre.set (matched (analogLowShelf (fromDecibels (6), 0.6), 120, rate)); post.set (matched (analogLowShelf (fromDecibels (-6), 0.6), 120, rate)); }
            head.set (matched (analogBell (fromDecibels (1.2f), 1.0), 75, rate));
        }
        // the curve: tanh around a bias point, scaled so quiet sounds pass at their own level, at twice the rate
        double run (double x, const Voicing& v, double g, double dcPole)
        {
            const double tb = std::tanh (v.bias), norm = 1.0 / (g * (1.0 - tb * tb));
            auto curve = [&] (double u) { return (std::tanh (g * u + v.bias) - tb) * norm; };
            if (v.emphasis) x = pre.run (x);
            double a, b;
            over.up (x, a, b);
            double y = over.down (curve (a), curve (b));
            if (v.emphasis) y = post.run (y);
            if (v.bump) y = head.run (y);
            dc = y + dcPole * (dc - y);   // what the uneven curve adds at 0 Hz, taken out
            return y - dc;
        }
    };
    struct PerChannel { Path path[2]; };
    double rate = 48000.0;
    int channels = 2, live = 0;
    Voicing voice[2];
    float fade = 1.0f;
    std::vector<PerChannel> state;
    float driveNow = 1.0f, outNow = 1.0f, mixNow = 1.0f;
    std::atomic<float> inputPeak { 0.0f };
    // Drive 0 % feeds a full-scale peak into the curve at a quarter of its knee (a trace of colour); 100 % pushes it 24 dB further
    float driveGain() const { return 0.25f * fromDecibels (0.24f * get (drive)); }
};

// ------------------------------------------------------------------------------------------------ Channel Limiter
class ChannelLimiter : public Effect
{
public:
    enum Index { gainIn, ceiling, releaseTime, autoRelease, mode, lookAhead, style };
    ChannelLimiter() : Effect ("Channel Limiter", {
        level ("Gain", 0, 24, 0), value ("Ceiling", "dBTP", -12, 0, -1, 1), time ("Release", 5, 1000, 100), onOff ("Auto release", true),
        options ("Mode", { "Zero (no delay)", "Fast (0.4 ms)", "Brickwall (true peak)" }, 0),
        value ("Look-ahead", "ms", 1, 10, 5, 1), options ("Style", { "Transparent", "Loud" }, 0) }),
        brickwall (createBuiltIn ("Brickwall")) {}

    void prepare (double r, int ch, int maxBlock) override
    {
        rate = r;
        channels = std::max (1, ch);
        window = std::max (8, (int) std::lround (0.0003 * r));
        delayLength = window - 1 + taps / 2;
        history.assign ((size_t) channels, std::vector<float> ((size_t) ring, 0.0f));
        delay.assign ((size_t) channels, std::vector<float> ((size_t) (delayLength + 1), 0.0f));
        mins.assign ((size_t) (window + 1), {});
        average.assign ((size_t) window, 1.0);
        for (int f = 1; f < 4; ++f)   // windowed-sinc kernels for the points 1/4, 1/2, 3/4 of the way to the next sample
            for (int k = 0; k < taps; ++k)
            {
                const double t = (double) (k - (taps / 2 - 1)) - f / 4.0;
                const double w = 0.42 + 0.5 * std::cos (pi * t / (taps / 2)) + 0.08 * std::cos (2 * pi * t / (taps / 2));
                kernel[(size_t) f - 1][(size_t) k] = (float) (std::sin (pi * t) / (pi * t) * w);
            }
        sync();
        brickwall->prepare (r, ch, maxBlock);
        reset();
    }
    void reset() override
    {
        for (auto& h : history) std::fill (h.begin(), h.end(), 0.0f);
        for (auto& d : delay) std::fill (d.begin(), d.end(), 0.0f);
        std::fill (average.begin(), average.end(), 1.0);
        sum = window;
        head = queued = 0;
        at = 0;
        n = 0;
        gain = recovering = 1.0;
        reductionDb = 0.0;
        lastInterval = 0.0f;
        deepest = 1.0f;
        runningMode = (int) get (mode);
        brickwall->reset();
        switchFade = 1.0f;
        falling = rising = false;
    }
    int latencySamples() const override
    {
        const int m = (int) get (mode);
        return m == 0 ? 0 : m == 1 ? delayLength : brickwall->latencySamples();
    }
    float takeLowestGain() override
    {
        const float own = deepest.exchange (1.0f), other = brickwall->takeLowestGain();
        return std::min (own, other);
    }
    std::string summary() const override { return "ceiling " + valueText (ceiling) + ", " + valueText (mode); }

    void process (Buffer& b) override
    {
        // a new mode is a new delay: it can't join seamlessly, so the sound dips (5 ms out, the switch, 5 ms in)
        // instead of jumping
        const int wanted = (int) get (mode);
        if (wanted != runningMode && switchFade <= 0.0f) { reset(); switchFade = 0.0f; rising = true; }
        else if (wanted != runningMode && ! falling && ! rising) { falling = true; }
        else if (wanted == runningMode && switchFade < 1.0f && ! rising) { falling = false; rising = true; }   // (switched back)
        if (runningMode == 2) { sync(); brickwall->process (b); }
        else processOwn (b);
        const float step = (float) (1.0 / (0.005 * rate));
        if (falling || rising)
            for (int i = 0; i < b.numFrames(); ++i)
            {
                switchFade = std::clamp (switchFade + (falling ? -step : step), 0.0f, 1.0f);
                for (int c = 0; c < b.numChannels(); ++c) b.setSampleAt (c, i, b.sampleAt (c, i) * switchFade);
                if (rising && switchFade >= 1.0f) rising = false;
            }
        if (falling && switchFade <= 0.0f) falling = false;   // the next block starts in the new mode
    }
    void processOwn (Buffer& b)
    {
        const int ch = std::min (b.numChannels(), channels);
        const float in = fromDecibels (get (gainIn)), limit = fromDecibels (get (ceiling));
        const float knee = limit * fromDecibels (runningMode == 0 ? -1.0f : -0.3f);   // the safety curve starts here
        const bool autoRel = get (autoRelease) >= 0.5f, loud = get (style) >= 0.5f;
        const double averagePole = 1.0 - std::exp (-1.0 / (0.5 * rate)), attackPole = std::exp (-1.0 / (0.0001 * rate));
        float blockDeepest = 1.0f;
        for (int i = 0; i < b.numFrames(); ++i)
        {
            float peak = 0.0f;
            if (runningMode == 0)
                for (int c = 0; c < ch; ++c) peak = std::max (peak, std::abs (b.sampleAt (c, i) * in));
            else
                peak = measure (b, i, ch, in);
            const double needed = peak > limit ? limit / peak : 1.0;
            double relMs = get (releaseTime);
            if (autoRel) relMs = loud ? std::min (400.0, 30.0 + 15.0 * reductionDb) : std::min (1000.0, 80.0 + 40.0 * reductionDb);
            const double up = 1.0 - std::exp (-1.0 / (relMs * 0.001 * rate));
            double g;
            if (runningMode == 0)
            {
                // Zero: down within a tenth of a millisecond, back up along the release
                recovering = needed < recovering ? needed + attackPole * (recovering - needed) : std::min (needed, recovering + (1.0 - recovering) * up);
                g = recovering;
            }
            else
            {
                // Fast: the lowest gain needed over the look-ahead, then one moving average across it (a short ramp,
                // finished when the peak arrives)
                recovering = std::min (needed, recovering + (1.0 - recovering) * up);
                while (queued > 0 && mins[(size_t) back()].second >= recovering) --queued;
                mins[(size_t) slot (queued)] = { n, recovering };
                ++queued;
                while (mins[(size_t) head].first <= n - window) { head = slot (1); --queued; }
                const double held = mins[(size_t) head].second;
                sum += held - average[(size_t) at];
                average[(size_t) at] = held;
                at = (at + 1) % window;
                if ((n & 4095) == 0) { sum = 0; for (double v : average) sum += v; }
                g = std::min (1.0, sum / window);
            }
            reductionDb += (-20.0 * std::log10 (std::max (recovering, 1.0e-6)) - reductionDb) * averagePole;
            blockDeepest = std::min (blockDeepest, (float) g);
            for (int c = 0; c < ch; ++c)
            {
                float x;
                if (runningMode == 0) x = b.sampleAt (c, i) * in;
                else
                {
                    auto& d = delay[(size_t) c];
                    const int len = (int) d.size();
                    d[(size_t) (n % len)] = b.sampleAt (c, i) * in;
                    const std::int64_t from = n - delayLength;
                    x = from < 0 ? 0.0f : d[(size_t) (from % len)];
                }
                b.setSampleAt (c, i, safety ((float) (x * g), knee, limit));
            }
            ++n;
        }
        lowerTo (deepest, blockDeepest);
    }

private:
    static constexpr int taps = 8, ring = 16;
    double rate = 48000.0;
    int channels = 2, window = 8, delayLength = 11, runningMode = 0;
    std::vector<std::vector<float>> history, delay;
    std::vector<std::pair<std::int64_t, double>> mins;
    std::vector<double> average;
    std::array<std::array<float, taps>, 3> kernel {};
    double sum = 0, gain = 1.0, recovering = 1.0, reductionDb = 0.0;
    int head = 0, queued = 0, at = 0;
    std::int64_t n = 0;
    float lastInterval = 0.0f;
    std::atomic<float> deepest { 1.0f };
    std::unique_ptr<Effect> brickwall;
    float switchFade = 1.0f;
    bool falling = false, rising = false;

    int slot (int k) const { const int s = head + k, len = (int) mins.size(); return s >= len ? s - len : s; }
    int back() const { return slot (queued - 1); }
    // the highest peak around the sample `taps / 2` back: the samples and 3 points between each pair
    float measure (const Buffer& b, int i, int ch, float in)
    {
        float interval = 0.0f;
        for (int c = 0; c < ch; ++c)
        {
            auto& h = history[(size_t) c];
            h[(size_t) (n % ring)] = b.sampleAt (c, i) * in;
            auto tap = [&] (int k) { const std::int64_t j = n - taps + 1 + k; return j < 0 ? 0.0f : h[(size_t) (j % ring)]; };
            float p = std::abs (tap (taps / 2 - 1));
            for (int f = 0; f < 3; ++f)
            {
                float v = 0.0f;
                for (int k = 0; k < taps; ++k) v += kernel[(size_t) f][(size_t) k] * tap (k);
                p = std::max (p, std::abs (v));
            }
            interval = std::max (interval, p);
        }
        const float peak = std::max (interval, lastInterval);
        lastInterval = interval;
        return peak;
    }
    // under the knee the sound passes untouched; above it, a smooth curve that never reaches past the ceiling (it
    // catches what the gain let through: peaks between the samples, the first moments of a sudden peak)
    static float safety (float x, float knee, float limit)
    {
        const float a = std::abs (x);
        if (a <= knee) return x;
        const float room = limit - knee, y = knee + room * std::tanh ((a - knee) / room);
        return x < 0 ? -y : y;
    }
    void sync()
    {
        static const char* shared[] = { "Gain", "Ceiling", "Release", "Auto release", "Look-ahead", "Style" };
        static const int mine[] = { gainIn, ceiling, releaseTime, autoRelease, lookAhead, style };
        for (int k = 0; k < 6; ++k)
            if (const int i = brickwall->paramIndex (shared[k]); i >= 0) brickwall->set (i, get (mine[k]));
    }
};
} // namespace

const std::vector<EffectInfo>& channelStripEffects()
{
    static const std::vector<EffectInfo> list { { "Channel Strip", "Channel EQ" }, { "Channel Strip", "Channel Compressor" },
                                                { "Channel Strip", "Channel Gate" }, { "Channel Strip", "Console Drive" },
                                                { "Channel Strip", "Channel Limiter" }, { "Channel Strip", "Channel Ducker" } };
    return list;
}

std::unique_ptr<Effect> createChannelStripEffect (const std::string& name)
{
    if (name == "Channel EQ") return std::make_unique<ChannelEq>();
    if (name == "Channel Compressor") return std::make_unique<ChannelCompressor>();
    if (name == "Channel Gate") return std::make_unique<ChannelGate>();
    if (name == "Console Drive") return std::make_unique<ConsoleDrive>();
    if (name == "Channel Limiter") return std::make_unique<ChannelLimiter>();
    if (name == "Channel Ducker") return std::make_unique<ChannelDucker>();
    return nullptr;
}
} // namespace fx
