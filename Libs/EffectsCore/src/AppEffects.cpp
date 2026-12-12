// Effects from the owner's other apps (EffectsCore 1.1.0, 2026-12-09: "add the effects used by Chop, Jung and Mug"),
// rewritten as library effects. Each keeps its app's maths and constants, so it sounds as it does there:
//
//   Chop (0.48.1, the guitar effects panel: one knob each)  Guitar Drive, Guitar Chorus, Guitar Delay, Plate Reverb,
//                                                           and Chop's output limiter (Look-ahead Limiter)
//   Mug Synth (its stereo output section)                   Stereo Width, Vintage Chorus, Ping-Pong Delay, Hall Reverb
//   Jung (its drum and bass voices)                         Soft Drive, State-Variable Filter, Ladder Filter (with
//                                                           Mug Synth's ladder as its other style), Bass EQ, Bass Compressor
//
// Stereo effects given one channel run it as both sides and write back the average.
#include "EffectsCore/AppEffects.h"
#include "EffectsCore/Dsp.h"
#include "EffectsCore/Filters.h"
#include "EffectsCore/StereoBlocks.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace fx
{
namespace
{
ParamSpec amountParam (const std::string& n, float def) { return { n, "%", 0, 100, def, 0, {}, 0 }; }
ParamSpec dbParam (const std::string& n, float lo, float hi, float def) { return { n, "dB", lo, hi, def, 0, {}, 1 }; }
ParamSpec hzParam (const std::string& n, float lo, float hi, float def) { return { n, "Hz", lo, hi, def, std::sqrt (lo * hi), {}, 0 }; }
ParamSpec msParam (const std::string& n, float lo, float hi, float def, float skew) { return { n, "ms", lo, hi, def, skew, {}, 0 }; }
ParamSpec pick (const std::string& n, std::vector<std::string> c, int def) { return { n, {}, 0, (float) c.size() - 1, (float) def, 0, std::move (c), 0 }; }

// Runs a stereo frame function over a buffer: (l, r) in, (l, r) out; one channel = both sides, then averaged
template <typename Fn>
void stereoFrames (Buffer& b, Fn&& frame)
{
    const int n = b.numFrames();
    if (b.numChannels() <= 0 || n <= 0) return;
    float* left = b.writeChannel (0);
    float* right = b.numChannels() > 1 ? b.writeChannel (1) : nullptr;
    for (int i = 0; i < n; ++i)
    {
        double l = left[i], r = right != nullptr ? right[i] : left[i];
        frame (l, r);
        if (right != nullptr) { left[i] = (float) l; right[i] = (float) r; }
        else left[i] = (float) (0.5 * (l + r));
    }
}

// ------------------------------------------------------------------------------------------------ shared parts
// A biquad in double precision (Chop's): cookbook low-pass, transposed direct form II
struct DoubleLowPass
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void design (double fc, double fs, double q)
    {
        const double w = 2.0 * pi * fc / fs, c = std::cos (w), alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
        b0 = (1.0 - c) / 2.0 / a0;
        b1 = (1.0 - c) / a0;
        b2 = b0;
        a1 = -2.0 * c / a0;
        a2 = (1.0 - alpha) / a0;
    }
    double run (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void clear() { z1 = z2 = 0.0; }
};

// One-pole low-pass in double (its high-pass = x - low (x))
struct Smoother
{
    double a = 0.0, z = 0.0;
    void corner (double fc, double fs) { a = std::exp (-2.0 * pi * fc / fs); }
    double low (double x) { return z = x + a * (z - x); }
    double high (double x) { return x - low (x); }
    void clear() { z = 0.0; }
};

// Chop's delay line: write the newest, read `delay` frames back (linear between frames)
struct TapLine
{
    std::vector<float> data;
    int at = 0;
    void size (int frames) { data.assign ((size_t) std::max (4, frames + 4), 0.0f); at = 0; }
    void push (float x) { data[(size_t) at] = x; if (++at == (int) data.size()) at = 0; }
    float tap (double delay) const
    {
        const int n = (int) data.size();
        const double d = std::clamp (delay, 1.0, (double) n - 3.0);
        const int whole = (int) d;
        const double frac = d - whole;
        int p0 = at - whole;
        if (p0 < 0) p0 += n;
        int p1 = p0 - 1;
        if (p1 < 0) p1 += n;
        return (float) (data[(size_t) p0] + frac * (data[(size_t) p1] - data[(size_t) p0]));
    }
    void clear() { std::fill (data.begin(), data.end(), 0.0f); at = 0; }
};

// ------------------------------------------------------------------------------------------------ Chop
// Chop's one-knob effects: Amount glides (30 ms) to where it is set; at 0 (and faded out) the effect stops and forgets
// its state, so 0 is the sound exactly as it came in
class OneKnob : public Effect
{
public:
    using Effect::Effect;
    void prepare (double r, int, int) override
    {
        rate = r > 0.0 ? r : 48000.0;
        glide = 1.0 - std::exp (-1.0 / (0.03 * rate));
        setUp();
        reset();
    }
    void reset() override { level = 0.0; running = false; forget(); }
    void process (Buffer& b) override
    {
        const double target = get (0) / 100.0;
        if (target <= 0.0 && ! running) return;
        stereoFrames (b, [&] (double& l, double& r)
        {
            if (target <= 0.0 && ! running) return;
            running = true;
            level += (target - level) * glide;
            if (target <= 0.0 && level < 1.0e-5) { level = 0.0; running = false; forget(); return; }
            frame (l, r, level);
        });
    }
protected:
    double rate = 48000.0, glide = 0.001, level = 0.0;
    bool running = false;
    virtual void setUp() = 0;
    virtual void forget() = 0;
    virtual void frame (double& l, double& r, double amount) = 0;
};

// Guitar Drive: the highs cut before the clipping (6.5 -> 3.5 kHz), soft clipping x / sqrt(1 + x^2) slightly biased
// (even harmonics) at 4x the rate between 8th-order low-passes, +3..+30 dB into it, level-compensated (a -22 dBFS
// part keeps its level), a DC blocker, then a 24 dB/oct treble cut (7.5 -> 4 kHz as it gets heavier) that Tone moves
// (x 1/2.8 .. x 2.8); under 5 % blended in from the clean sound
class GuitarDrive : public OneKnob
{
public:
    GuitarDrive() : OneKnob ("Guitar Drive", { amountParam ("Amount", 50), amountParam ("Tone", 50) }) {}
private:
    std::array<std::array<DoubleLowPass, 4>, 2> up, down;
    std::array<std::array<DoubleLowPass, 2>, 2> tone;
    std::array<Smoother, 2> dcBlock, preCut;
    double toneNow = 0.5, toneHz = 0.0;
    void setUp() override
    {
        static constexpr double qs[4] { 0.50979558, 0.60134489, 0.89997622, 2.56291545 };   // 8th-order Butterworth
        for (int c = 0; c < 2; ++c)
        {
            for (int k = 0; k < 4; ++k)
            {
                up[(size_t) c][(size_t) k].design (0.45 * rate, 4.0 * rate, qs[k]);
                down[(size_t) c][(size_t) k].design (0.45 * rate, 4.0 * rate, qs[k]);
            }
            dcBlock[(size_t) c].corner (10.0, rate);
        }
    }
    void forget() override
    {
        for (int c = 0; c < 2; ++c)
        {
            for (auto& f : up[(size_t) c]) f.clear();
            for (auto& f : down[(size_t) c]) f.clear();
            for (auto& f : tone[(size_t) c]) f.clear();
            dcBlock[(size_t) c].clear();
            preCut[(size_t) c].clear();
        }
        toneNow = get (1) / 100.0;
        toneHz = 0.0;
    }
    void frame (double& l, double& r, double a) override
    {
        const double gain = std::pow (10.0, (3.0 + 27.0 * std::pow (a, 1.3)) / 20.0);
        auto curve = [] (double x) { return x / std::sqrt (1.0 + x * x); };
        const double bias = 0.2 * a, offset = curve (bias);
        const double makeup = 0.08 / curve (gain * 0.08);
        const double blend = std::min (1.0, a / 0.05);
        preCut[0].corner (6500.0 - 3000.0 * a, rate);
        preCut[1].a = preCut[0].a;
        toneNow += (get (1) / 100.0 - toneNow) * glide;
        const double hz = std::clamp ((7500.0 - 3500.0 * a) * std::pow (2.0, (toneNow - 0.5) * 3.0), 500.0, 0.45 * rate);
        if (std::abs (hz - toneHz) > 0.002 * hz)
        {
            toneHz = hz;
            for (auto& ch : tone)
            {
                const double z1 = ch[0].z1, z2 = ch[0].z2, y1 = ch[1].z1, y2 = ch[1].z2;   // (the filters keep their state)
                ch[0].design (hz, rate, 0.5412);
                ch[1].design (hz, rate, 1.3066);
                ch[0].z1 = z1; ch[0].z2 = z2; ch[1].z1 = y1; ch[1].z2 = y2;
            }
        }
        double* io[2] { &l, &r };
        for (int c = 0; c < 2; ++c)
        {
            const double dry = *io[c];
            const double in = preCut[(size_t) c].low (dry);
            double out = 0.0;
            for (int k = 0; k < 4; ++k)   // 4x: the sample, then three zeros (x4 keeps the level), filtered
            {
                double u = k == 0 ? 4.0 * in : 0.0;
                for (auto& f : up[(size_t) c]) u = f.run (u);
                double y = (curve (gain * u + bias) - offset) * makeup;
                for (auto& f : down[(size_t) c]) y = f.run (y);
                if (k == 0) out = y;
            }
            out = dcBlock[(size_t) c].high (out);
            for (auto& f : tone[(size_t) c]) out = f.run (out);
            *io[c] = dry + blend * (out - dry);
        }
    }
};

// Guitar Chorus: two delays of 7 ms + up to 4 ms swept at 0.8 Hz, left and right a quarter cycle apart (wide); the wet
// up to half the level as Amount grows
class GuitarChorus : public OneKnob
{
public:
    GuitarChorus() : OneKnob ("Guitar Chorus", { amountParam ("Amount", 50) }) {}
private:
    std::array<TapLine, 2> lines;
    double phase = 0.0;
    void setUp() override { for (auto& l : lines) l.size ((int) (0.03 * rate)); }
    void forget() override { for (auto& l : lines) l.clear(); phase = 0.0; }
    void frame (double& l, double& r, double a) override
    {
        const double depth = (1.5 + 2.5 * a) * 0.001 * rate, base = 0.007 * rate, wet = 0.5 * a, dry = 1.0 - 0.25 * a;
        phase += 2.0 * pi * 0.8 / rate;
        if (phase > 2.0 * pi) phase -= 2.0 * pi;
        double* io[2] { &l, &r };
        for (int c = 0; c < 2; ++c)
        {
            auto& line = lines[(size_t) c];
            const double d = base + depth * 0.5 * (1.0 + std::sin (phase + (c == 0 ? 0.0 : 0.5 * pi)));
            const double w = line.tap (d);
            line.push ((float) *io[c]);
            *io[c] = dry * *io[c] + wet * w;
        }
    }
};

// Guitar Delay: ping-pong at 375 ms (the first echo left), each repeat darker and thinner (3.5 kHz low-pass, 120 Hz
// high-pass in the loop); feedback 0.2 -> 0.65 and the echoes' level grow together with Amount
class GuitarDelay : public OneKnob
{
public:
    GuitarDelay() : OneKnob ("Guitar Delay", { amountParam ("Amount", 50) }) {}
    double tailSeconds() const override { return 6.0; }
private:
    std::array<TapLine, 2> lines;
    std::array<Smoother, 2> darker, thinner;
    double frames = 0.0;
    void setUp() override
    {
        frames = 0.375 * rate;
        for (int c = 0; c < 2; ++c)
        {
            lines[(size_t) c].size ((int) frames + 2);
            darker[(size_t) c].corner (3500.0, rate);
            thinner[(size_t) c].corner (120.0, rate);
        }
    }
    void forget() override { for (int c = 0; c < 2; ++c) { lines[(size_t) c].clear(); darker[(size_t) c].clear(); thinner[(size_t) c].clear(); } }
    void frame (double& l, double& r, double a) override
    {
        const double feedback = 0.2 + 0.45 * a, wet = 0.5 * a;
        const double readL = lines[0].tap (frames), readR = lines[1].tap (frames);
        const double in = 0.5 * (l + r);
        const double backL = thinner[0].high (darker[0].low (readR)) * feedback;   // each side gets the other's repeats
        const double backR = thinner[1].high (darker[1].low (readL)) * feedback;
        lines[0].push ((float) (in + backL));
        lines[1].push ((float) backR);
        l += wet * readL;
        r += wet * readR;
    }
};

// Plate Reverb (Chop's guitar reverb): 20 ms pre-delay, four all-pass diffusers, an 8-line feedback delay network
// (Householder mixing; four lines slowly moving +-0.3 ms: no metallic ring), about 2 s, the highs dying faster; the
// reverb's own lows (< 200 Hz) and highs (> 7 kHz) cut, so low notes don't turn to mud
class PlateReverb : public OneKnob
{
public:
    PlateReverb() : OneKnob ("Plate Reverb", { amountParam ("Amount", 50) }) {}
    double tailSeconds() const override { return 6.0; }
private:
    TapLine pre;
    std::array<TapLine, 4> diffuser;
    std::array<double, 4> diffuserFrames {};
    std::array<TapLine, 8> lines;
    std::array<double, 8> lineFrames {}, lineGain {};
    std::array<Smoother, 8> damping;
    std::array<std::array<Smoother, 2>, 2> lowCut;
    std::array<Smoother, 2> highCut;
    double phase = 0.0, preFrames = 0.0;
    void setUp() override
    {
        preFrames = 0.020 * rate;
        pre.size ((int) preFrames + 2);
        static constexpr double diffMs[4] { 3.2, 2.4, 8.6, 6.3 };
        for (int k = 0; k < 4; ++k)
        {
            diffuserFrames[(size_t) k] = diffMs[k] * 0.001 * rate;
            diffuser[(size_t) k].size ((int) diffuserFrames[(size_t) k] + 2);
        }
        static constexpr double lineMs[8] { 29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.1, 73.3 };
        for (int k = 0; k < 8; ++k)
        {
            lineFrames[(size_t) k] = lineMs[k] * 0.001 * rate;
            lines[(size_t) k].size ((int) (lineFrames[(size_t) k] + 0.002 * rate) + 2);
            lineGain[(size_t) k] = std::pow (10.0, -3.0 * lineMs[k] * 0.001 / 2.0);   // -60 dB in 2 s
            damping[(size_t) k].corner (5000.0, rate);
        }
        for (int c = 0; c < 2; ++c)
        {
            for (auto& h : lowCut[(size_t) c]) h.corner (200.0, rate);
            highCut[(size_t) c].corner (7000.0, rate);
        }
    }
    void forget() override
    {
        pre.clear();
        for (auto& d : diffuser) d.clear();
        for (auto& l : lines) l.clear();
        for (auto& d : damping) d.clear();
        for (auto& c : lowCut) for (auto& h : c) h.clear();
        for (auto& h : highCut) h.clear();
        phase = 0.0;
    }
    void frame (double& l, double& r, double a) override
    {
        double x = pre.tap (preFrames);
        pre.push ((float) (0.5 * (l + r)));
        for (int k = 0; k < 4; ++k)
        {
            auto& d = diffuser[(size_t) k];
            const double delayed = d.tap (diffuserFrames[(size_t) k]);
            const double v = x + 0.7 * delayed;
            d.push ((float) v);
            x = delayed - 0.7 * v;
        }
        phase += 2.0 * pi * 0.37 / rate;
        if (phase > 2.0 * pi) phase -= 2.0 * pi;
        std::array<double, 8> out {};
        double sum = 0.0;
        for (int k = 0; k < 8; ++k)
        {
            const double move = k < 4 ? 0.0003 * rate * std::sin (phase + k * 1.7) : 0.0;
            out[(size_t) k] = damping[(size_t) k].low (lines[(size_t) k].tap (lineFrames[(size_t) k] + move)) * lineGain[(size_t) k];
            sum += out[(size_t) k];
        }
        for (int k = 0; k < 8; ++k)
            lines[(size_t) k].push ((float) (out[(size_t) k] - 0.25 * sum + x));
        double wl = out[0] - out[1] + out[2] - out[3] + out[4] - out[5] + out[6] - out[7];
        double wr = out[0] + out[1] - out[2] - out[3] + out[4] + out[5] - out[6] - out[7];
        wl = highCut[0].low (lowCut[0][1].high (lowCut[0][0].high (wl)));
        wr = highCut[1].low (lowCut[1][1].high (lowCut[1][0].high (wr)));
        const double wet = 0.25 * a, dry = 1.0 - 0.15 * a;
        l = dry * l + wet * wl;
        r = dry * r + wet * wr;
    }
};

// Look-ahead Limiter (Chop's output limiter): each frame's gain that would bring its loudest channel to the ceiling;
// the audio delayed 1.5 ms so the gain sees a peak coming (the smallest over the window), recovering with the release,
// and the applied gain = that held gain averaged over the window: a smooth ramp, never over the ceiling. Under the
// ceiling it changes nothing; it delays the sound by 1.5 ms (offline renders make up for that).
class LookAheadLimiter : public Effect
{
public:
    LookAheadLimiter() : Effect ("Look-ahead Limiter", { dbParam ("Ceiling", -60, 0, -1), msParam ("Release", 10, 1000, 150, 150) }) {}
    void prepare (double r, int ch, int) override
    {
        rate = r;
        length = std::max (2, (int) std::lround (0.0015 * r));
        delays.assign ((size_t) std::max (1, ch), std::vector<float> ((size_t) length, 0.0f));
        ratios.assign ((size_t) length, 1.0f);
        held.assign ((size_t) length, 1.0f);
        reset();
    }
    void reset() override
    {
        for (auto& d : delays) std::fill (d.begin(), d.end(), 0.0f);
        std::fill (ratios.begin(), ratios.end(), 1.0f);
        std::fill (held.begin(), held.end(), 1.0f);
        at = 0;
        last = 1.0;
        deepest = 1.0f;
    }
    float takeLowestGain() override { return deepest.exchange (1.0f); }
    void process (Buffer& b) override
    {
        const float limit = dbToGain (get (0));
        const double recover = 1.0 - std::exp (-1.0 / (get (1) * 0.001 * rate));
        const int ch = std::min (b.numChannels(), (int) delays.size()), late = length - 1;
        float blockDeepest = 1.0f;
        for (int i = 0; i < b.numFrames(); ++i)
        {
            float peakNow = 0.0f;
            for (int c = 0; c < ch; ++c) peakNow = std::max (peakNow, std::abs (b.sampleAt (c, i)));
            ratios[(size_t) at] = peakNow > limit ? limit / peakNow : 1.0f;
            float lowest = 1.0f;
            for (float v : ratios) lowest = std::min (lowest, v);
            last = std::min ((double) lowest, last + (1.0 - last) * recover);
            held[(size_t) at] = (float) last;
            float sum = 0.0f;
            for (float v : held) sum += v;
            const float gain = std::min (1.0f, sum / (float) length);
            blockDeepest = std::min (blockDeepest, gain);
            const int out = (at - late + length) % length;
            for (int c = 0; c < ch; ++c)
            {
                auto& d = delays[(size_t) c];
                d[(size_t) at] = b.sampleAt (c, i);
                b.setSampleAt (c, i, d[(size_t) out] * gain);
            }
            at = (at + 1) % length;
        }
        for (float old = deepest.load(); blockDeepest < old && ! deepest.compare_exchange_weak (old, blockDeepest);) {}
    }
    bool renderWhole (const Buffer& in, double r, Buffer& out, bool) const override
    {
        // the stream is length - 1 frames late: feed that much silence after the end and drop it from the start
        LookAheadLimiter fresh;
        fresh.copyParamsFrom (*this);
        fresh.prepare (r, in.numChannels(), 4096);
        const int n = in.numFrames(), late = fresh.length - 1;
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
private:
    double rate = 48000.0, last = 1.0;
    int length = 72, at = 0;
    std::vector<std::vector<float>> delays;
    std::vector<float> ratios, held;
    std::atomic<float> deepest { 1.0f };   // the deepest gain since takeLowestGain (read by a window)
};

// ------------------------------------------------------------------------------------------------ Mug Synth
// Stereo Width: mid / side; Width scales the side (0 = mono, 100 % = as it is, 200 % = twice as wide)
class StereoWidth : public Effect
{
public:
    StereoWidth() : Effect ("Stereo Width", { { "Width", "%", 0, 200, 100, 0, {}, 0 } }) {}
    void prepare (double, int, int) override {}
    void reset() override {}
    void process (Buffer& b) override
    {
        if (b.numChannels() < 2) return;
        const float w = get (0) / 100.0f;
        float* l = b.writeChannel (0);
        float* r = b.writeChannel (1);
        for (int i = 0; i < b.numFrames(); ++i) stereo::widen (l[i], r[i], w);
    }
};

// Vintage Chorus (Mug Synth's, after the classic two-mode synth chorus): stereo::ChorusSweep - a short delay (4.5 ms)
// swept by a triangle LFO, the right side's sweep inverted; mode I slow (0.51 Hz, +-1.6 ms), mode II faster and deeper
// (0.83 Hz, +-2.4 ms); dry and wet together at 3/4 each. Low mono: below 250 Hz stays dry and centred.
class VintageChorus : public Effect
{
public:
    VintageChorus() : Effect ("Vintage Chorus", { pick ("Mode", { "I (slow)", "II (fast, deep)" }, 0),
                                                  pick ("Low mono", { "Off", "On (below 250 Hz dry)" }, 0) }) {}
    void prepare (double r, int, int) override { rate = r; sweep.prepare (r); reset(); }
    void reset() override { sweep.clear(); sweep.restartSweep(); }
    void process (Buffer& b) override
    {
        const bool split = (int) get (1) == 1;
        sweep.setMode ((int) get (0) == 1);
        const float g = filters::HighPass12::coefficient (250.0f, rate);
        stereoFrames (b, [&] (double& dl, double& dr)
        {
            float l = (float) dl, r = (float) dr;
            sweep.process (l, r, split, g);
            dl = l;
            dr = r;
        });
    }
    double tailSeconds() const override { return 0.05; }
private:
    double rate = 48000.0;
    stereo::ChorusSweep sweep;
};

// Ping-Pong Delay (Mug Synth's): stereo::PingPong - the input enters the left line only and each line feeds the
// other, so the repeats bounce L, R, L ...; a one-pole low-pass in the loop darkens each repeat; a change of Time glides
class PingPongDelay : public Effect
{
public:
    PingPongDelay() : Effect ("Ping-Pong Delay", { msParam ("Time", 20, 1000, 375, 300), { "Feedback", "%", 0, 90, 35, 0, {}, 0 },
                                                   amountParam ("Mix", 30) }) {}
    void prepare (double r, int, int) override { rate = r; echo.prepare (r); reset(); }
    void reset() override
    {
        echo.clear();
        echo.jumpTo ((float) (get (0) * 0.001 * rate));
    }
    void process (Buffer& b) override
    {
        const float target = get (0) * 0.001f * (float) rate, feedback = get (1) / 100.0f, mix = get (2) / 100.0f;
        stereoFrames (b, [&] (double& dl, double& dr)
        {
            float l = (float) dl, r = (float) dr;
            echo.process (l, r, target, feedback, mix);
            dl = l;
            dr = r;
        });
    }
    double tailSeconds() const override
    {
        const double fb = std::max (0.01, (double) get (1) / 100.0);
        return std::min (30.0, get (0) / 1000.0 * (1.0 + std::log (0.001) / std::log (fb)));
    }
private:
    double rate = 48000.0;
    stereo::PingPong echo;
};

// Hall Reverb (Mug Synth's): stereo::HallNetwork - an 8-line feedback delay network (prime lengths of 40-90 ms) mixed
// through a Hadamard matrix; each line's gain makes the tail fall 60 dB in Time; a low-pass in each loop (6 kHz) makes
// the highs die sooner; two lines wander slowly in length; the input (mono, 20 ms pre-delay, four diffusing all-passes)
// goes into every line, the left output reads the even lines, the right the odd ones. Width = the reverb's own mid /
// side. The mix eases in (from 0 after a reset), as in Mug Synth.
class HallReverb : public Effect
{
public:
    HallReverb() : Effect ("Hall Reverb", { { "Time", "s", 0.3f, 10.0f, 2.5f, 2.5f, {}, 1 }, amountParam ("Mix", 30),
                                            { "Width", "%", 0, 200, 100, 0, {}, 0 } }) {}
    void prepare (double r, int, int) override { hall.prepare (r); reset(); }
    void reset() override { hall.clear(); mixNow = 0.0f; }
    void process (Buffer& b) override
    {
        hall.setTime (get (0));
        const float mix = get (1) / 100.0f, width = get (2) / 100.0f;
        stereoFrames (b, [&] (double& dl, double& dr)
        {
            float wetL, wetR;
            hall.process ((float) dl, (float) dr, wetL, wetR);
            if (width != 1.0f) stereo::widen (wetL, wetR, width);
            mixNow += (mix - mixNow) * 0.002f;
            dl = (float) dl + wetL * mixNow;
            dr = (float) dr + wetR * mixNow;
        });
    }
    double tailSeconds() const override { return std::min (12.0, (double) get (0) * 1.2); }
private:
    stereo::HallNetwork hall;
    float mixNow = 0.0f;
};

// ------------------------------------------------------------------------------------------------ Jung
// Soft Drive (Jung's voices' drive): a blend from clean (0) to tanh saturation (100 %), unity for small signals at 0,
// peaks near full scale at 100 %
class SoftDrive : public Effect
{
public:
    SoftDrive() : Effect ("Soft Drive", { amountParam ("Drive", 50) }) {}
    void prepare (double, int, int) override {}
    void reset() override {}
    void process (Buffer& b) override
    {
        const float amount = get (0) / 100.0f;
        if (amount <= 0.0f) return;
        const float g = 1.0f + amount * 9.0f, norm = 1.0f / std::tanh (g);
        for (int c = 0; c < b.numChannels(); ++c)
        {
            float* p = b.writeChannel (c);
            for (int i = 0; i < b.numFrames(); ++i) p[i] = (1.0f - amount) * p[i] + amount * std::tanh (g * p[i]) * norm;
        }
    }
};

// State-Variable Filter (Jung's drum filter): zero-delay-feedback state-variable filter (Simper's form), low-, band- or
// high-pass; Resonance 0..100 % = damping 2 (no peak) .. 0.06 (a strong peak, still stable)
class StateVariableFilter : public Effect
{
public:
    StateVariableFilter() : Effect ("State-Variable Filter", { pick ("Type", { "Low-pass", "Band-pass", "High-pass" }, 0),
                                                               hzParam ("Cutoff", 20, 20000, 1000), amountParam ("Resonance", 20) }) {}
    void prepare (double r, int ch, int) override { rate = r; state.assign ((size_t) std::max (1, ch), {}); }
    void reset() override { for (auto& s : state) s = {}; }
    void process (Buffer& b) override
    {
        const float fc = std::clamp (get (1), 10.0f, 0.45f * (float) rate);
        const float g = std::tan (3.14159265358979f * fc / (float) rate), k = 2.0f - 1.94f * (get (2) / 100.0f);
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const int type = (int) get (0);
        for (int c = 0; c < b.numChannels() && c < (int) state.size(); ++c)
        {
            auto& s = state[(size_t) c];
            float* p = b.writeChannel (c);
            for (int i = 0; i < b.numFrames(); ++i)
            {
                const float v0 = p[i], v3 = v0 - s.ic2;
                const float v1 = a1 * s.ic1 + a2 * v3, v2 = s.ic2 + a2 * s.ic1 + a3 * v3;
                s.ic1 = 2.0f * v1 - s.ic1;
                s.ic2 = 2.0f * v2 - s.ic2;
                p[i] = type == 0 ? v2 : type == 1 ? v1 : v0 - k * v1 - v2;
            }
        }
    }
    double magnitudeAt (double freq, double r) const override
    {
        // the bilinear prototype: H(s) = 1 / (s^2 + k s + 1) (low), k s / ... (band, unity peak), s^2 / ... (high)
        const double fc = std::clamp ((double) get (1), 10.0, 0.45 * r), k = 2.0 - 1.94 * (get (2) / 100.0);
        const double warped = std::tan (pi * std::min (freq, 0.499 * r) / r) / std::tan (pi * fc / r);
        const std::complex<double> s (0.0, warped), den = s * s + k * s + 1.0;
        const int type = (int) get (0);
        return std::abs ((type == 0 ? std::complex<double> (1.0) : type == 1 ? s : s * s) / den);
    }
private:
    double rate = 48000.0;
    struct State { float ic1 = 0, ic2 = 0; };
    std::vector<State> state;
};

// Ladder Filter: a 4-pole (24 dB/oct) ladder low-pass, zero-delay feedback, saturation inside and part of the bass
// the resonance takes made up. Three styles from the owner's instruments: Smooth (Jung's bass: gentle saturation,
// resonance to just under self-oscillation), Saturated (Mug Synth's "24 dB": full tanh on the input, up to
// self-oscillation) and Vintage (Mug Synth's "24 dB Vintage": every stage saturating, 2x oversampled, each channel
// with its own small imperfections; 31 samples late, which offline renders make up for). Drive: gain into it.
class LadderFilter : public Effect
{
public:
    LadderFilter() : Effect ("Ladder Filter", { hzParam ("Cutoff", 20, 20000, 2000), amountParam ("Resonance", 30),
                                                pick ("Style", { "Smooth (Jung)", "Saturated (Mug Synth)", "Vintage (Mug Synth)" }, 0),
                                                dbParam ("Drive", 0, 24, 0) }) {}
    static constexpr int vintageLatency = filters::HalfBand::half * 2 - 1;   // 31
    void prepare (double r, int ch, int) override
    {
        rate = r;
        const int n = std::max (1, ch);
        smooth.assign ((size_t) n, {});
        saturated.assign ((size_t) n, {});
        vintage.clear();
        for (int c = 0; c < n; ++c) vintage.emplace_back (59u + (uint32_t) c * 389u + 23u);   // (Mug's seeds for a first voice)
    }
    void reset() override
    {
        for (auto& f : smooth) f = {};
        for (auto& f : saturated) f.reset();
        for (auto& f : vintage) f.reset();
    }
    void process (Buffer& b) override
    {
        const int style = (int) get (2);
        const float res = get (1) / 100.0f, drive = dbToGain (get (3));
        for (int c = 0; c < b.numChannels() && c < (int) smooth.size(); ++c)
        {
            float* p = b.writeChannel (c);
            if (style == 1)
            {
                for (int i = 0; i < b.numFrames(); ++i) p[i] = saturated[(size_t) c].process (p[i] * drive, get (0), 4.0f * res, rate);
                continue;
            }
            if (style == 2)
            {
                for (int i = 0; i < b.numFrames(); ++i) p[i] = vintage[(size_t) c].process (p[i] * drive, get (0), 4.0f * res, rate);
                continue;
            }
            // Smooth (Jung's): coefficients once per block
            const float fc = std::clamp (get (0), 20.0f, 0.45f * (float) rate);
            const float g = std::tan (3.14159265358979f * fc / (float) rate), G = g / (1.0f + g);
            const float k = 3.8f * res, makeup = 1.0f + 0.3f * k, G4 = G * G * G * G;
            auto& s = smooth[(size_t) c].s;
            for (int i = 0; i < b.numFrames(); ++i)
            {
                const float S = (G * G * G * s[0] + G * G * s[1] + G * s[2] + s[3]) * (1.0f - G);
                const float x = drive == 1.0f ? p[i] : p[i] * drive;   // (kept apart: the sum below stays Jung's exactly)
                float y = (x - k * S) / (1.0f + k * G4);
                y = std::tanh (y * 0.7f) / 0.7f;
                for (auto& st : s)
                {
                    const float v = (y - st) * G, lp = v + st;
                    st = lp + v;
                    y = lp;
                }
                p[i] = y * makeup;
            }
        }
    }
    bool renderWhole (const Buffer& in, double r, Buffer& out, bool) const override
    {
        if ((int) get (2) != 2) return false;   // only Vintage is late
        LadderFilter fresh;
        fresh.copyParamsFrom (*this);
        fresh.prepare (r, in.numChannels(), 4096);
        const int n = in.numFrames();
        Buffer work (in.numChannels(), n + vintageLatency);
        for (int c = 0; c < in.numChannels(); ++c) work.copyIn (c, 0, in, c, 0, n);
        for (int pos = 0; pos < work.numFrames(); pos += 4096)
        {
            Buffer view (work.channelPointers(), work.numChannels(), pos, std::min (4096, work.numFrames() - pos));
            fresh.process (view);
        }
        out.resize (in.numChannels(), n);
        for (int c = 0; c < in.numChannels(); ++c) out.copyIn (c, 0, work, c, vintageLatency, n);
        return true;
    }
    double magnitudeAt (double freq, double r) const override   // small signals (the saturation left out)
    {
        const int style = (int) get (2);
        const double fc = std::clamp ((double) get (0), style == 0 ? 20.0 : 10.0, 0.45 * r), res = get (1) / 100.0;
        const double g = std::tan (pi * fc / r), k = (style == 0 ? 3.8 : 4.0) * res;
        const std::complex<double> z = std::polar (1.0, -2.0 * pi * std::min (freq, 0.499 * r) / r), one (1.0, 0.0);
        const auto stage = g * (one + z) / ((1.0 + g) * one - (1.0 - g) * z);
        const auto s4 = stage * stage * stage * stage;
        return std::abs ((1.0 + (style == 0 ? 0.3 : 0.35) * k) * s4 / (one + k * s4));
    }
private:
    double rate = 48000.0;
    struct Smooth { std::array<float, 4> s {}; };
    std::vector<Smooth> smooth;
    std::vector<filters::Ladder24> saturated;
    std::vector<filters::VintageLadder24> vintage;
};

// Synth Low-pass (12 dB): Mug Synth's "12 dB" filter - a 2-pole state-variable low-pass with tanh on the input
// (brighter and thinner than the ladder, and it keeps its bass as the emphasis rises); Drive: gain into it
class SynthLowPass12 : public Effect
{
public:
    SynthLowPass12() : Effect ("Synth Low-pass (12 dB)", { hzParam ("Cutoff", 20, 20000, 2000), amountParam ("Emphasis", 30),
                                                         dbParam ("Drive", 0, 24, 0) }) {}
    void prepare (double r, int ch, int) override { rate = r; state.assign ((size_t) std::max (1, ch), {}); }
    void reset() override { for (auto& f : state) f.reset(); }
    void process (Buffer& b) override
    {
        const float emphasis = get (1) / 100.0f, drive = dbToGain (get (2));
        for (int c = 0; c < b.numChannels() && c < (int) state.size(); ++c)
        {
            float* p = b.writeChannel (c);
            for (int i = 0; i < b.numFrames(); ++i) p[i] = state[(size_t) c].process (p[i] * drive, get (0), emphasis, rate);
        }
    }
    double magnitudeAt (double freq, double r) const override   // small signals
    {
        const double fc = std::clamp ((double) get (0), 10.0, 0.45 * r), k = 2.0 - 1.85 * (get (1) / 100.0);
        const double warped = std::tan (pi * std::min (freq, 0.499 * r) / r) / std::tan (pi * fc / r);
        const std::complex<double> s (0.0, warped);
        return std::abs (1.0 / (s * s + k * s + 1.0));
    }
private:
    double rate = 48000.0;
    std::vector<filters::SynthLowPass12> state;
};

// Bass EQ (Jung's bass tone controls): Low = a low shelf (slope 1) or a bell (Q 1), 40-500 Hz; Low-mid and High-mid =
// bells (Q 0.9, about 1.5 octaves), 150 Hz - 3 kHz; all +-12 dB; coefficients in double, filtering in float; a band at
// exactly 0 dB is left out
class BassEq : public Effect
{
public:
    BassEq() : Effect ("Bass EQ", { dbParam ("Low", -12, 12, 0), hzParam ("Low freq", 40, 500, 120), pick ("Low shape", { "Shelf", "Bell" }, 0),
                                    dbParam ("Low-mid", -12, 12, 0), hzParam ("Low-mid freq", 150, 3000, 800),
                                    dbParam ("High-mid", -12, 12, 0), hzParam ("High-mid freq", 150, 3000, 1500) }) {}
    void prepare (double r, int ch, int) override
    {
        rate = r;
        state.assign ((size_t) std::max (1, ch), {});
        designed = {};
    }
    void reset() override { for (auto& s : state) for (auto& f : s) f.reset(); }
    void process (Buffer& b) override
    {
        design();
        const bool on[3] { get (0) != 0.0f, get (3) != 0.0f, get (5) != 0.0f };
        for (int c = 0; c < b.numChannels() && c < (int) state.size(); ++c)
            for (int band = 0; band < 3; ++band)
            {
                if (! on[band]) continue;
                auto& f = state[(size_t) c][(size_t) band];
                f.set (bands[(size_t) band]);
                float* p = b.writeChannel (c);
                for (int i = 0; i < b.numFrames(); ++i) p[i] = f.process (p[i]);
            }
    }
    double magnitudeAt (double freq, double r) const override
    {
        double m = 1.0;
        const auto all = coefficients (r);
        const bool on[3] { get (0) != 0.0f, get (3) != 0.0f, get (5) != 0.0f };
        for (int band = 0; band < 3; ++band) if (on[band]) m *= all[(size_t) band].magnitudeAt (freq, r);
        return m;
    }
private:
    double rate = 48000.0;
    std::vector<std::array<BiquadFilter, 3>> state;
    std::array<Biquad, 3> bands {};
    std::array<float, 7> designed {};

    std::array<Biquad, 3> coefficients (double r) const
    {
        auto clampHz = [r] (double hz) { return std::clamp (hz, 20.0, 0.45 * r); };
        auto gain = [] (float db) { return std::pow (10.0, db / 20.0); };
        const double lowHz = clampHz (get (1));
        Biquad low = (int) get (2) == 1 ? Biquad::peak (r, lowHz, 1.0, gain (get (0)))
                                        : Biquad::lowShelf (r, lowHz, 1.0 / std::sqrt (2.0), gain (get (0)));   // (slope 1)
        return { low, Biquad::peak (r, clampHz (get (4)), 0.9, gain (get (3))), Biquad::peak (r, clampHz (get (6)), 0.9, gain (get (5))) };
    }
    void design()
    {
        std::array<float, 7> now {};
        for (int i = 0; i < 7; ++i) now[(size_t) i] = get (i);
        if (now == designed && designed[1] != 0.0f) return;
        designed = now;
        bands = coefficients (rate);
    }
};

// Bass Compressor (Jung's bass dynamics): one knob, Threshold; inside, 4:1 with a 6 dB soft knee, a peak detector
// (2 ms attack, 100 ms release) and automatic make-up (the reduction a 0 dB signal would get), so full-level notes keep
// their level and quieter parts come up: denser, not quieter. 0 dB = off. Both channels share one detector.
class BassCompressor : public Effect
{
public:
    BassCompressor() : Effect ("Bass Compressor", { dbParam ("Threshold", -40, 0, -12) }) {}
    static constexpr float ratio = 4.0f, kneeDb = 6.0f;
    void prepare (double r, int, int) override
    {
        auto tau = [r] (float ms) { return std::exp (-1.0f / std::max (1.0f, ms * 0.001f * (float) r)); };
        attack = tau (2.0f);
        release = tau (100.0f);
        reset();
    }
    void reset() override { env = 0.0f; }
    void process (Buffer& b) override
    {
        const float threshold = get (0);
        if (threshold >= 0.0f) return;
        const float makeup = -threshold * (1.0f - 1.0f / ratio), slope = 1.0f / ratio - 1.0f;
        for (int i = 0; i < b.numFrames(); ++i)
        {
            float a = 0.0f;
            for (int c = 0; c < b.numChannels(); ++c) a = std::max (a, std::abs (b.sampleAt (c, i)));
            env = a + (env - a) * (a > env ? attack : release);
            const float over = 20.0f * std::log10 (std::max (env, 1.0e-6f)) - threshold;
            float reduction = 0.0f;
            if (over >= kneeDb * 0.5f) reduction = slope * over;
            else if (over > -kneeDb * 0.5f) reduction = slope * (over + kneeDb * 0.5f) * (over + kneeDb * 0.5f) / (2.0f * kneeDb);
            const float db = reduction + makeup, g = db <= -59.9f ? 0.0f : std::pow (10.0f, db * 0.05f);
            for (int c = 0; c < b.numChannels(); ++c) b.setSampleAt (c, i, b.sampleAt (c, i) * g);
        }
    }
private:
    float env = 0.0f, attack = 0.0f, release = 0.0f;
};
} // namespace

const std::vector<EffectInfo>& appEffects()
{
    static const std::vector<EffectInfo> list {
        { "Dynamics", "Look-ahead Limiter" }, { "Dynamics", "Bass Compressor" },
        { "EQ and Filters", "Bass EQ" }, { "EQ and Filters", "Ladder Filter" }, { "EQ and Filters", "Synth Low-pass (12 dB)" },
        { "EQ and Filters", "State-Variable Filter" },
        { "Time and Modulation", "Ping-Pong Delay" }, { "Time and Modulation", "Guitar Delay" },
        { "Time and Modulation", "Hall Reverb" }, { "Time and Modulation", "Plate Reverb" },
        { "Time and Modulation", "Vintage Chorus" }, { "Time and Modulation", "Guitar Chorus" },
        { "Time and Modulation", "Stereo Width" },
        { "Distortion", "Guitar Drive" }, { "Distortion", "Soft Drive" } };
    return list;
}

std::unique_ptr<Effect> createAppEffect (const std::string& n)
{
    if (n == "Guitar Drive") return std::make_unique<GuitarDrive>();
    if (n == "Guitar Chorus") return std::make_unique<GuitarChorus>();
    if (n == "Guitar Delay") return std::make_unique<GuitarDelay>();
    if (n == "Plate Reverb") return std::make_unique<PlateReverb>();
    if (n == "Look-ahead Limiter") return std::make_unique<LookAheadLimiter>();
    if (n == "Stereo Width") return std::make_unique<StereoWidth>();
    if (n == "Vintage Chorus") return std::make_unique<VintageChorus>();
    if (n == "Ping-Pong Delay") return std::make_unique<PingPongDelay>();
    if (n == "Hall Reverb") return std::make_unique<HallReverb>();
    if (n == "Soft Drive") return std::make_unique<SoftDrive>();
    if (n == "State-Variable Filter") return std::make_unique<StateVariableFilter>();
    if (n == "Ladder Filter") return std::make_unique<LadderFilter>();
    if (n == "Synth Low-pass (12 dB)") return std::make_unique<SynthLowPass12>();
    if (n == "Bass EQ") return std::make_unique<BassEq>();
    if (n == "Bass Compressor") return std::make_unique<BassCompressor>();
    return nullptr;
}
} // namespace fx
