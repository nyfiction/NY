// Are two strings sounding, and which notes? For the panel's note display only: it looks at 0.16-0.32 s of sound at once, far too
// slow for the synth (which plays one note, the NoteFollower's), and runs on the panel's thread.
//
// The sound's spectral peaks under 900 Hz are read off; then the one note, or the two, whose harmonics account for most of
// them. Two only when one leaves a good part unexplained, and when each has peaks of its own and its fundamental is there (so a
// fifth is not taken for one note an octave under). An octave cannot be told from one note: all of the upper one's harmonics
// are the lower one's too.
#pragma once

#include <EffectsCore/EffectsCore.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace fuz
{
class TwoNotes
{
public:
    struct Found { float low = 0, high = 0; };       // Hz; 0: none (two notes: both set)

    static constexpr double longest = 0.32, shortest = 0.16;     // seconds it looks at

    // x: the newest sound: since the last pluck if that is long enough ago, else the newest `longest` seconds (two strings beat
    // against each other, and a beat can pass for a pluck)
    Found find (const std::vector<float>& x, double rate)
    {
        if ((double) x.size() < shortest * rate) return {};
        // down to ~6 kHz
        const int every = std::max (1, (int) std::lround (rate / 6000));
        const double low = rate / every;
        fx::BiquadFilter f[2];
        f[0].set (fx::Biquad::lowPass (rate, 1300, 0.54));
        f[1].set (fx::Biquad::lowPass (rate, 1300, 1.31));
        y.clear();
        for (size_t i = 0; i < x.size(); ++i)
        {
            const float v = f[1].process (f[0].process (x[i]));
            if (i % (size_t) every == 0) y.push_back (v);
        }
        const int n = std::min ((int) y.size(), size / 2);
        d.assign ((size_t) (2 * size), 0.0f);
        for (int i = 0; i < n; ++i) d[(size_t) i] = y[y.size() - (size_t) n + (size_t) i] * (float) (0.5 - 0.5 * std::cos (6.283185307 * (i + 0.5) / n));
        fft.forward (d.data());
        const double bin = low / size, width = 1.6 * low / n;      // width: what a single tone may be off by, Hz
        power.resize ((size_t) (900 / bin) + 2);
        for (size_t k = 0; k < power.size(); ++k) power[k] = d[2 * k] * d[2 * k] + d[2 * k + 1] * d[2 * k + 1];
        peaks.clear();
        float top = 0;
        for (size_t k = (size_t) (28 / bin); k + 1 < power.size(); ++k) top = std::max (top, power[k]);
        if (top <= 0) return {};
        for (size_t k = std::max<size_t> (2, (size_t) (28 / bin)); k + 1 < power.size(); ++k)
            if (power[k] > power[k - 1] && power[k] >= power[k + 1] && power[k] > 0.0012f * top)      // (29 dB under the strongest)
            {
                const double a = std::log (power[k - 1] + 1e-20), b = std::log (power[k] + 1e-20), c = std::log (power[k + 1] + 1e-20), bend = a - 2 * b + c;
                // (amplitude, not power, weighs a peak: else one strong harmonic is the whole sound)
                peaks.push_back ({ (k + (bend < -1e-9 ? std::clamp (0.5 * (a - c) / bend, -0.5, 0.5) : 0.0)) * bin, std::sqrt (power[k] / top) });
            }
        std::sort (peaks.begin(), peaks.end(), [] (const Peak& a, const Peak& b) { return a.size > b.size; });
        if (peaks.size() > 16) peaks.resize (16);
        // the notes it could be: those whose fundamental is one of the peaks
        double all = 0, best1 = 0, best2 = 0;
        Found one, two;
        for (auto& p : peaks) all += p.size;
        for (auto& p : peaks)
        {
            if (p.hz < 29 || p.hz > 400 || p.size < 0.06) continue;
            const double s = explained (p.hz, 0, width);
            if (s > best1 + 1e-9) { best1 = s; one = { (float) p.hz, 0 }; }
        }
        for (auto& p : peaks)
            for (auto& q : peaks)
            {
                if (p.hz < 29 || q.hz > 400 || q.hz < p.hz * 1.05 || p.size < 0.10 || q.size < 0.16) continue;
                const double ratio = q.hz / p.hz;
                if (std::abs (q.hz - std::round (ratio) * p.hz) < std::max (width, 0.02 * q.hz)) continue;     // (an octave, a twelfth: may be one note)
                const double s = explained (p.hz, q.hz, width);
                if (s > best2 + 1e-9 && alone (p.hz, q.hz, width) > 0.10 * all && alone (q.hz, p.hz, width) > 0.10 * all) { best2 = s; two = { (float) p.hz, (float) q.hz }; }
            }
        if (best2 > 0.82 * all && best2 > best1 + 0.14 * all && throughout (two.low, n, low) && throughout (two.high, n, low)) return two;
        return one;
    }

private:
    struct Peak { double hz, size; };
    static constexpr int size = 8192;
    fx::RealFFT fft { 13 };
    std::vector<float> y, d, power;
    std::vector<Peak> peaks;
    static bool belongs (double hz, double note, double width)
    {
        if (note <= 0) return false;
        const double k = std::round (hz / note);
        return k >= 1 && k <= 14 && std::abs (hz - k * note) < std::max (0.45 * width, 0.012 * hz);
    }
    // does this tone ring in both halves of what was heard? (one note after another is not two at once)
    bool throughout (double hz, int n, double rate) const
    {
        const int half = n / 2;
        const float* from = y.data() + (y.size() - (size_t) n);
        double part[2] {};
        for (int h = 0; h < 2; ++h)
        {
            const double c = 2 * std::cos (6.283185307179586 * hz / rate);
            double a = 0, b = 0;
            for (int i = 0; i < half; ++i) { const double v = from[h * half + i] * (0.5 - 0.5 * std::cos (6.283185307179586 * (i + 0.5) / half)) + c * a - b; b = a; a = v; }
            part[h] = a * a + b * b - c * a * b + 1e-12;
        }
        return part[0] < 8 * part[1] && part[1] < 8 * part[0];      // (within 9 dB)
    }
    double explained (double a, double b, double width) const { double s = 0; for (auto& p : peaks) if (belongs (p.hz, a, width) || belongs (p.hz, b, width)) s += p.size; return s; }
    double alone (double a, double b, double width) const { double s = 0; for (auto& p : peaks) if (belongs (p.hz, a, width) && ! belongs (p.hz, b, width)) s += p.size; return s; }
};
} // namespace fuz
