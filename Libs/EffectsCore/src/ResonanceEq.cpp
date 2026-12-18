// Resonance EQ (1.11.0): see include/EffectsCore/ResonanceEq.h for what it is and where the sound comes from.
#include "EffectsCore/ResonanceEq.h"
#include "EffectsCore/PopGuard.h"
#include "EffectsCore/ChannelStrip.h"
#include "EffectsCore/Dsp.h"
#include "Matched.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>

namespace fx
{
namespace
{
using namespace detail;
using namespace resonance;

constexpr int numBands = ResonanceView::bands;
constexpr double wideQ = 1.41;           // the detector's reference band: about an octave (at most half the band's Q)
constexpr float rangeDb = 6.0f;          // a dynamic band cuts all of its cut this far over its threshold
constexpr int updateEvery = 16;          // samples between re-designs while something moves

ParamSpec spec (const std::string& n, const std::string& unit, float lo, float hi, float def, int decimals, float skew = 0)
{
    return { n, unit, lo, hi, def, skew, {}, decimals };
}
ParamSpec options (const std::string& n, std::vector<std::string> c, int def) { return { n, {}, 0, (float) c.size() - 1, (float) def, 0, std::move (c), 0 }; }

std::vector<ParamSpec> makeParams()
{
    std::vector<ParamSpec> p;
    // (bands 9-12, added later: between the first eight)
    const float spread[numBands] = { 80, 160, 315, 630, 1250, 2500, 5000, 10000, 120, 450, 900, 1800 };
    for (int k = 0; k < numBands; ++k)
    {
        const std::string b = "Band " + std::to_string (k + 1);
        p.push_back (options (b, { "Off", "On" }, 0));
        p.push_back (spec (b + " frequency", "Hz", 20, 20000, spread[k], 0, 632.5f));
        // (its gain, cut or boost: 0 dB in the middle; the owner, 2026-12-16. The name stays: songs keep it)
        p.push_back (spec (b + " cut", "dB", -24, 24, 0, 1));   // (1.11.1: 0 dB, was -6; the owner: CLEAR puts every cut at 0)
        p.push_back (spec (b + " Q", "", 1, 40, 8, 1, 8));
        p.push_back (options (b + " mode", { "Static", "Dynamic" }, 0));
        p.push_back (spec (b + " threshold", "dB", 0, 24, 6, 1));
    }
    p.push_back (spec ("Depth", "%", 0, 150, 100, 0));
    p.push_back (spec ("Attack", "ms", 1, 100, 10, 1, 10));
    p.push_back (spec ("Release", "ms", 10, 1000, 150, 0, 100));
    std::vector<std::string> listen { "Off" };
    for (int k = 0; k < numBands; ++k) listen.push_back ("Band " + std::to_string (k + 1));
    p.push_back (options ("Listen", listen, 0));
    p.push_back (spec ("Output", "dB", -12, 12, 0, 1));
    return p;
}

// A bell of `db` (cuts and boosts alike) at f: the analog bell's poles mapped exactly (as matched() does), the
// response equal to the analog one at 0 Hz, at half the sample rate and at f itself (closed form: cheap enough to
// re-design every few samples). A cut is the boost by as much, inverted.
Biquad centreMatchedBell (double db, double q, double f, double rate)
{
    if (db == 0.0) return {};
    const double g = std::pow (10.0, std::abs (db) / 20.0);
    const Analog h = analogBell (g, q);
    f = std::clamp (f, 1.0, rate * 0.47);
    const double w0 = 2.0 * pi * f / rate;
    Biquad c;
    const double p = -h.d1 / (2 * h.d2), disc = p * p - h.d0 / h.d2;
    if (disc < 0)
    {
        const double r = std::exp (p * w0), w = std::sqrt (-disc) * w0;
        c.a1 = -2 * r * std::cos (w); c.a2 = r * r;
    }
    else
    {
        const double e1 = std::exp ((p + std::sqrt (disc)) * w0), e2 = std::exp ((p - std::sqrt (disc)) * w0);
        c.a1 = -(e1 + e2); c.a2 = e1 * e2;
    }
    // |H|^2 = (B0 phi0 + B1 phi1 + B2 phi2) / (A0 phi0 + A1 phi1 + A2 phi2), phi1 = sin^2 (w / 2), phi0 = 1 - phi1,
    // phi2 = 4 phi0 phi1: B0 from 0 Hz, B1 from half the sample rate, B2 so that |H (w0)| = g exactly
    const double A0 = (1 + c.a1 + c.a2) * (1 + c.a1 + c.a2), A1 = (1 - c.a1 + c.a2) * (1 - c.a1 + c.a2), A2 = -4 * c.a2;
    const double phi1 = std::sin (w0 / 2) * std::sin (w0 / 2), phi0 = 1 - phi1, phi2 = 4 * phi0 * phi1;
    const double B0 = A0 * h.power (0), B1 = A1 * h.power (pi / w0);
    const double B2 = phi2 > 0 ? (g * g * (A0 * phi0 + A1 * phi1 + A2 * phi2) - B0 * phi0 - B1 * phi1) / phi2 : 0.0;
    const double s0 = std::sqrt (B0), s1 = std::sqrt (B1), W = 0.5 * (s0 + s1);
    c.b0 = 0.5 * (W + std::sqrt (std::max (0.0, W * W + B2)));
    c.b1 = 0.5 * (s0 - s1);
    c.b2 = W - c.b0;
    return db < 0 ? inverted (c) : c;
}

std::complex<double> responseOf (const Biquad& c, double f, double r)
{
    const std::complex<double> z1 = std::polar (1.0, -2.0 * pi * f / r), z2 = z1 * z1;
    return (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
}

class ResonanceEq : public Effect, public BandView, public ResonanceView
{
public:
    ResonanceEq() : Effect ("Resonance EQ", makeParams()) {}

    void prepare (double r, int ch, int) override
    {
        rate = r;
        channels = std::clamp (ch, 1, 16);
        for (auto& b : band) b.eq.assign ((size_t) channels, {});
        listenState.assign ((size_t) channels, {});
        glide = (float) std::exp (-1000.0 / (20.0 * r));   // 20 ms
        reset();
    }
    void reset() override
    {
        for (int k = 0; k < numBands; ++k)
        {
            auto& b = band[(size_t) k];
            for (auto& s : b.eq) s.clear();
            b.narrow.clear(); b.wide.clear();
            b.pn = b.pw = 0.0;
            b.hz = get (bandParam (k, frequency));
            b.q = get (bandParam (k, q));
            b.full = fullCut (k);
            b.cut = isDynamic (k) ? 0.0f : b.full;
            b.designedCut = 1.0f;   // (none yet)
            b.detectorsFor = -1.0f;
            b.running = false;
            b.cutNow = b.cut;
            b.standOut = 0.0f;
            design (k, true);
        }
        listenBand = (int) get (listen);
        listenMix = listenBand > 0 ? 1.0f : 0.0f;
        for (auto& s : listenState) s.clear();
        designListen();
        out = dbToGain (get (output));
        countdown = 0;
    }
    double tailSeconds() const override { return 0.5; }
    void process (Buffer& buffer) override
    {
        const int n = buffer.numFrames(), ch = std::min (buffer.numChannels(), channels);
        if (ch <= 0) return;
        const float outTarget = dbToGain (get (output));
        const float listenStep = (float) (1.0 / (0.01 * rate));   // 10 ms in or out
        for (int i = 0; i < n; ++i)
        {
            if (countdown-- <= 0) { countdown = updateEvery - 1; update(); }
            if (anyDynamic)
            {
                double m = 0.0;
                for (int c = 0; c < ch; ++c) m += buffer.sampleAt (c, i);
                m /= ch;
                for (auto& b : band)
                {
                    if (! b.detecting) continue;
                    const double yn = b.narrow.run (m), yw = b.wide.run (m);
                    b.pn += (yn * yn - b.pn) * b.average;
                    b.pw += (yw * yw - b.pw) * b.average;
                }
            }
            for (int c = 0; c < ch; ++c)
            {
                const float in = buffer.sampleAt (c, i);
                double x = in;
                for (auto& b : band)
                    if (b.running) x = b.eq[(size_t) c].run (x);
                float y = (float) x;
                if (listenMix > 0.0f)
                {
                    const float heard = (float) listenState[(size_t) c].run (in);
                    y = y + (heard - y) * listenMix;
                }
                buffer.setSampleAt (c, i, y * out);
            }
            out = outTarget + glide * (out - outTarget);
            // Listen: fades out, changes band while silent, fades in (never a click)
            const int wanted = (int) get (listen);
            if (wanted != listenBand)
            {
                listenMix = std::max (0.0f, listenMix - listenStep);
                if (listenMix <= 0.0f) { listenBand = wanted; for (auto& s : listenState) s.clear(); designListen(); }
            }
            else if (listenBand > 0 && listenMix < 1.0f) listenMix = std::min (1.0f, listenMix + listenStep);
        }
    }
    double magnitudeAt (double f, double r) const override
    {
        double m = dbToGain (get (output));
        for (int k = 0; k < numBands; ++k) m *= bandMagnitudeAt (k, f, r);
        return m;
    }
    std::string summary() const override
    {
        std::string s;
        for (int k = 0; k < numBands; ++k)
        {
            if (! bandActive (k)) continue;
            char part[80];
            std::snprintf (part, sizeof part, "%d Hz %.1f dB%s", (int) std::lround (get (bandParam (k, frequency))),
                           fullCut (k), isDynamic (k) ? " (dynamic)" : "");
            s += (s.empty() ? "" : ", ") + std::string (part);
        }
        return s.empty() ? "flat (no change)" : s;
    }

    // BandView: each band as set (a dynamic band at its whole cut)
    int bandCount() const override { return fx::ResonanceView::bands; }
    std::string bandName (int k) const override { return "Band " + std::to_string (std::clamp (k, 0, numBands - 1) + 1); }
    bool bandActive (int k) const override { return k >= 0 && k < numBands && get (bandParam (k, on)) >= 0.5f && fullCut (k) != 0.0f; }
    double bandMagnitudeAt (int k, double f, double r) const override
    {
        if (! bandActive (k)) return 1.0;
        return std::abs (responseOf (centreMatchedBell (fullCut (k), get (bandParam (k, q)), get (bandParam (k, frequency)), r), f, r));
    }
    // ResonanceView
    // (1.11.2, the owner: "after CLEAR the graph's line still shows the bands lowered") from the settings as they are
    // now, not only from what the sound last did (a host stops calling process() while its transport is stopped): a
    // band off cuts nothing, a Static band its whole cut (or boost), a Dynamic one what it cut last, never past its
    // whole cut
    float cutNowDb (int k) const override
    {
        if (! bandActive (k)) return 0.0f;
        const float full = fullCut (k);
        if (! isDynamic (k)) return full;
        const float c = band[(size_t) k].cutNow.load (std::memory_order_relaxed);
        return full < 0.0f ? std::clamp (c, full, 0.0f) : std::clamp (c, 0.0f, full);
    }
    float standOutDb (int k) const override { return k >= 0 && k < numBands ? band[(size_t) k].standOut.load (std::memory_order_relaxed) : 0.0f; }
    double liveMagnitudeAt (double f, double r) const override
    {
        double m = dbToGain (get (output));
        for (int k = 0; k < numBands; ++k)
        {
            const float c = cutNowDb (k);   // (1.11.2: boosts drawn too; before only cuts were)
            if (c != 0.0f) m *= std::abs (responseOf (centreMatchedBell (c, get (bandParam (k, q)), get (bandParam (k, frequency)), r), f, r));
        }
        return m;
    }

private:
    struct Band
    {
        std::vector<Section> eq;      // per channel
        Section narrow, wide;         // the detector (on the channels' average)
        double pn = 0, pw = 0;        // their power
        double wq = wideQ;
        float hz = 1000, q = 8, full = 0, cut = 0, designedCut = 1, designedHz = 0, designedQ = 0, detectorsFor = -1;
        float average = 0.01f;
        bool running = false, detecting = false;
        std::atomic<float> cutNow { 0.0f }, standOut { 0.0f };
    };
    std::array<Band, numBands> band;
    std::vector<Section> listenState;
    double rate = 48000.0;
    int channels = 2, countdown = 0, listenBand = 0;
    float glide = 0.99f, out = 1.0f, listenMix = 0.0f;
    bool anyDynamic = false;

    bool isDynamic (int k) const { return get (bandParam (k, mode)) >= 0.5f; }
    float fullCut (int k) const
    {
        if (get (bandParam (k, on)) < 0.5f) return 0.0f;
        return std::clamp (get (bandParam (k, cut)) * get (depth) / 100.0f, -36.0f, 36.0f);
    }
    static bool approach (float& now, float to, float amount, bool logarithmic)
    {
        if (now == to) return false;
        if (logarithmic) now = std::exp (std::log (to) + amount * (std::log (now) - std::log (to)));
        else now = to + amount * (now - to);
        if (std::abs (now - to) < (logarithmic ? to * 1.0e-4f : 1.0e-3f)) now = to;
        return true;
    }
    void design (int k, bool force)
    {
        auto& b = band[(size_t) k];
        const bool moved = b.hz != b.designedHz || b.q != b.designedQ;
        if (force || moved || std::abs (b.cut - b.designedCut) > 0.002f)
        {
            const auto c = centreMatchedBell (b.cut, b.q, b.hz, rate);
            for (auto& s : b.eq) s.set (c);
            b.designedCut = b.cut;
        }
        if (force || moved || b.detectorsFor < 0.0f)
        {
            const double f = std::clamp ((double) b.hz, 10.0, rate * 0.45);
            b.narrow.set (Biquad::bandPass (rate, f, b.q));
            b.wq = std::min (wideQ, 0.5 * b.q);
            b.wide.set (Biquad::bandPass (rate, f, b.wq));
            // the power is averaged over at least two cycles of the band (a narrow band's power ripples at twice its
            // frequency) and at least the attack time
            const double seconds = std::max (get (attack) / 1000.0, 2.0 / f);
            b.average = (float) (1.0 - std::exp (-1.0 / (seconds * rate)));
            b.detectorsFor = b.hz;
            if (listenBand == k + 1) designListen();
        }
        b.designedHz = b.hz;
        b.designedQ = b.q;
    }
    void designListen()
    {
        if (listenBand <= 0) return;
        const auto& b = band[(size_t) listenBand - 1];
        const auto c = Biquad::bandPass (rate, std::clamp ((double) b.hz, 10.0, rate * 0.45), b.q);
        for (auto& s : listenState) s.set (c);
    }
    void update()
    {
        const float step = std::pow (glide, (float) updateEvery);
        const float atk = (float) std::exp (-1000.0 * updateEvery / (get (attack) * rate));
        const float rel = (float) std::exp (-1000.0 * updateEvery / (get (release) * rate));
        anyDynamic = false;
        for (int k = 0; k < numBands; ++k)
        {
            auto& b = band[(size_t) k];
            const bool isOn = get (bandParam (k, on)) >= 0.5f, dynamic = isDynamic (k);
            approach (b.hz, get (bandParam (k, frequency)), step, true);
            approach (b.q, get (bandParam (k, q)), step, true);
            approach (b.full, fullCut (k), step, false);
            b.detecting = isOn && dynamic;
            anyDynamic = anyDynamic || b.detecting;
            float target = b.full;
            if (b.detecting)
            {
                // how far the narrow band stands out of the sound around it (the wide band without it): an evenly
                // spread sound gives the two a ratio of rho / (1 - rho), rho the ratio of their bandwidths, = 0 dB
                const double rho = b.wq / b.q, around = std::max (b.pw - b.pn, b.pw * 1.0e-4);
                const double ratio = (b.pn + 1.0e-20) / (around + 1.0e-20) * (1.0 - rho) / rho;
                const float over = b.pw > 1.0e-10 ? (float) (10.0 * std::log10 (ratio)) : 0.0f;
                b.standOut.store (over, std::memory_order_relaxed);
                const float amount = std::clamp ((over - get (bandParam (k, threshold))) / rangeDb, 0.0f, 1.0f);
                target = b.full * amount;
                b.cut = target + (target < b.cut ? atk : rel) * (b.cut - target);
                if (std::abs (b.cut - target) < 1.0e-3f) b.cut = target;
            }
            else
            {
                b.standOut.store (0.0f, std::memory_order_relaxed);
                approach (b.cut, target, step, false);
                if (! isOn) { b.pn = b.pw = 0.0; b.narrow.clear(); b.wide.clear(); }
            }
            const bool wasRunning = b.running;
            b.running = b.cut != 0.0f;
            if (b.running && ! wasRunning) for (auto& s : b.eq) s.clear();   // from flat: the section starts as a fresh one
            if (b.running || b.detecting || listenBand == k + 1) design (k, false);
            b.cutNow.store (b.cut, std::memory_order_relaxed);
        }
    }
};
} // namespace

const std::vector<EffectInfo>& resonanceEffects()
{
    static const std::vector<EffectInfo> list { { "Resonance", "Resonance EQ" }, { "Resonance", "Pop Guard" } };   // (Pop Guard: 1.12.0)
    return list;
}

std::unique_ptr<Effect> createResonanceEffect (const std::string& name)
{
    if (name == "Resonance EQ") return std::make_unique<ResonanceEq>();
    if (name == "Pop Guard") return createPopGuard();
    return nullptr;
}
} // namespace fx
