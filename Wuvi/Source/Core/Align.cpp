#include "Align.h"
#include <algorithm>
#include <cmath>

namespace wuvi::align
{
namespace
{
// Low-pass (a box over `factor` samples) and keep every factor-th: a quick 4 kHz copy of a 48 kHz signal
std::vector<float> decimate (const std::vector<float>& x, int factor)
{
    std::vector<float> out (x.size() / (size_t) factor);
    for (size_t i = 0; i < out.size(); ++i)
    {
        double s = 0;
        for (int k = 0; k < factor; ++k) s += x[i * (size_t) factor + (size_t) k];
        out[i] = (float) (s / factor);
    }
    return out;
}

// The normalised correlation of a and b shifted by lag (b[i + lag] against a[i]), over their overlap
double correlation (const std::vector<float>& a, const std::vector<float>& b, int lag)
{
    const long n = (long) std::min (a.size(), b.size());
    const long start = std::max (0L, (long) -lag), end = std::min (n, n - lag);
    if (end - start < 16) return 0;
    double ab = 0, aa = 0, bb = 0;
    for (long i = start; i < end; ++i)
    {
        const double x = a[(size_t) i], y = b[(size_t) (i + lag)];
        ab += x * y;
        aa += x * x;
        bb += y * y;
    }
    return aa > 0 && bb > 0 ? ab / std::sqrt (aa * bb) : 0;
}
} // namespace

double rms (const std::vector<float>& x)
{
    if (x.empty()) return 0;
    double s = 0;
    for (float v : x) s += (double) v * v;
    return std::sqrt (s / (double) x.size());
}

std::vector<float> resample (const std::vector<float>& x, double from, double to)
{
    if (from <= 0 || to <= 0 || std::abs (from - to) < 0.5 || x.empty()) return x;
    const double step = from / to;
    std::vector<float> out ((size_t) ((double) x.size() / step));
    for (size_t i = 0; i < out.size(); ++i)
    {
        const double p = (double) i * step;
        const size_t k = (size_t) p;
        const double f = p - (double) k;
        const float a = x[std::min (k, x.size() - 1)], b = x[std::min (k + 1, x.size() - 1)];
        out[i] = (float) (a + (b - a) * f);
    }
    return out;
}

Result measure (const std::vector<float>& a, const std::vector<float>& b, int maxLag)
{
    Result r;
    if (a.size() < 4096 || b.size() < 4096) return r;
    if (rms (a) < 1e-4 || rms (b) < 1e-4) return r;   // (about -80 dBFS: nothing to hear)
    // remove any DC (some inputs have a little)
    auto centred = [] (const std::vector<float>& x)
    {
        double m = 0;
        for (float v : x) m += v;
        m /= (double) x.size();
        std::vector<float> y (x.size());
        for (size_t i = 0; i < x.size(); ++i) y[i] = (float) (x[i] - m);
        return y;
    };
    const auto ca = centred (a), cb = centred (b);
    // coarse: 1/12 of the rate
    const int factor = 12;
    const auto da = decimate (ca, factor), db = decimate (cb, factor);
    const int coarseMax = maxLag / factor + 1;
    double best = -2, second = -2;
    int bestLag = 0;
    std::vector<double> scores ((size_t) (2 * coarseMax + 1));
    for (int lag = -coarseMax; lag <= coarseMax; ++lag)
    {
        const double c = correlation (da, db, lag);
        scores[(size_t) (lag + coarseMax)] = c;
        if (c > best) { best = c; bestLag = lag; }
    }
    // the runner-up outside the peak's neighbourhood (a clear peak stands out)
    for (int lag = -coarseMax; lag <= coarseMax; ++lag)
        if (std::abs (lag - bestLag) > 3) second = std::max (second, scores[(size_t) (lag + coarseMax)]);
    // fine: every sample around the coarse peak, at the full rate
    const int centre = bestLag * factor;
    double fineBest = -2;
    int fineLag = centre;
    for (int lag = centre - factor * 2; lag <= centre + factor * 2; ++lag)
    {
        if (std::abs (lag) > maxLag) continue;
        const double c = correlation (ca, cb, lag);
        if (c > fineBest) { fineBest = c; fineLag = lag; }
    }
    r.lag = fineLag;
    r.confidence = std::max (0.0, fineBest);
    r.found = fineBest > 0.3 && best - second > 0.08;
    return r;
}

Result measureByLoudness (const std::vector<float>& a, const std::vector<float>& b, double rate, int maxLag)
{
    Result out;
    const int hop = std::max (1, (int) std::lround (rate / 1000.0));
    auto loudness = [hop] (const std::vector<float>& x)
    {
        std::vector<double> e (x.size() / (size_t) hop);
        for (size_t i = 0; i < e.size(); ++i)
        {
            double s = 0;
            for (int k = 0; k < hop; ++k) { const double v = x[i * (size_t) hop + (size_t) k]; s += v * v; }
            e[i] = std::log (std::sqrt (s / hop) + 1e-5);
        }
        return e;
    };
    const auto ea = loudness (a), eb = loudness (b);
    const long n = (long) std::min (ea.size(), eb.size());
    const long maxMs = std::max (1L, (long) maxLag / hop);
    if (n < 4 * maxMs / 3 + 200) return out;
    auto spread = [n] (const std::vector<double>& e)
    {
        double m = 0, v = 0;
        for (long i = 0; i < n; ++i) m += e[(size_t) i];
        m /= (double) n;
        for (long i = 0; i < n; ++i) v += (e[(size_t) i] - m) * (e[(size_t) i] - m);
        return std::sqrt (v / (double) n);
    };
    if (spread (ea) < 0.3 || spread (eb) < 0.3) return out;   // (no rise and fall: nothing to line up)
    // b shifted by `lag` ms against a, normalised over the overlap
    std::vector<double> r ((size_t) (2 * maxMs + 1), -1.0);
    for (long lag = -maxMs; lag <= maxMs; ++lag)
    {
        const long start = std::max (0L, -lag), end = std::min (n, n - lag);
        if (end - start < n / 2) continue;
        double ma = 0, mb = 0;
        for (long i = start; i < end; ++i) { ma += ea[(size_t) i]; mb += eb[(size_t) (i + lag)]; }
        ma /= (double) (end - start); mb /= (double) (end - start);
        double ab = 0, aa = 0, bb = 0;
        for (long i = start; i < end; ++i)
        {
            const double x = ea[(size_t) i] - ma, y = eb[(size_t) (i + lag)] - mb;
            ab += x * y; aa += x * x; bb += y * y;
        }
        r[(size_t) (lag + maxMs)] = aa > 0 && bb > 0 ? ab / std::sqrt (aa * bb) : 0.0;
    }
    long best = 0;
    for (long k = 0; k < (long) r.size(); ++k) if (r[(size_t) k] > r[(size_t) best]) best = k;
    const double peak = r[(size_t) best];
    double runner = -1;
    for (long k = 0; k < (long) r.size(); ++k) if (std::abs (k - best) > 40) runner = std::max (runner, r[(size_t) k]);
    // the middle of the top (loudness matches over a few ms around the true shift)
    long lo = best, hi = best;
    while (lo > 0 && r[(size_t) (lo - 1)] >= peak - 0.002) --lo;
    while (hi + 1 < (long) r.size() && r[(size_t) (hi + 1)] >= peak - 0.002) ++hi;
    out.lag = (int) std::lround (((lo + hi) / 2.0 - maxMs) * hop);
    out.confidence = peak;
    out.found = peak >= 0.5 && peak - runner >= 0.05;
    return out;
}

PictureDelay measurePictureDelay (const std::vector<double>& t, const std::vector<double>& m,
                                  const std::vector<float>& audio, double audioStart, double rate,
                                  double minDelay, double maxDelay)
{
    PictureDelay out;
    const size_t frames = t.size();
    if (frames < 8 || frames != m.size() || rate <= 0) return out;
    // the sound's level every millisecond (dB); claps: a jump of 15 dB within 30 ms to above -45 dB, 300 ms apart
    const int hop = std::max (1, (int) std::lround (rate / 1000.0));
    const size_t n = audio.size() / (size_t) hop;
    std::vector<double> level (n);
    for (size_t i = 0; i < n; ++i)
    {
        double e = 0;
        for (int k = 0; k < hop; ++k) { const double x = audio[i * (size_t) hop + (size_t) k]; e += x * x; }
        level[i] = 10.0 * std::log10 (e / hop + 1e-12);
    }
    std::vector<double> claps;
    long last = -100000;
    for (size_t i = 30; i < n; ++i)
    {
        double low = 1e9;
        for (size_t k = i - 30; k < i; ++k) low = std::min (low, level[k]);
        if (level[i] - low > 15 && level[i] > -45 && (long) i - last > 300) { claps.push_back (audioStart + i / 1000.0); last = (long) i; }
    }
    out.onsets = (int) claps.size();
    // the picture: motion[k] is the change over (t[k-1], t[k]]: it belongs to that interval's middle
    std::vector<double> mid (frames);
    mid[0] = t[0];
    for (size_t k = 1; k < frames; ++k) mid[k] = (t[k - 1] + t[k]) / 2;
    std::vector<double> sorted (m.begin(), m.end());
    std::nth_element (sorted.begin(), sorted.begin() + (long) sorted.size() / 2, sorted.end());
    const double still = sorted[sorted.size() / 2];
    std::vector<double> delays;
    for (const double a : claps)
    {
        // the strongest stop near the sound: the most motion just before frame j, the least just after. A stop only
        // counts if the picture then STAYS still for 40 ms (at least the next 2 frames): a moving picture sampled
        // often changes by uneven steps, and a dip between two steps is no stop (the test camera, 4 ms apart: half
        // its claps were measured 40 ms early).
        double bestS = 0, peak = 0, after = 0;
        size_t bestJ = 0;
        for (size_t j = 3; j + 2 < frames; ++j)
        {
            if (t[j] < a + minDelay || t[j] > a + maxDelay) continue;
            const double p = std::max ({ m[j - 2], m[j - 1], m[j] });
            const double f = (m[j + 1] + m[j + 2]) / 2;
            if (p - f <= bestS) continue;
            const double low = still + 0.25 * (p - still);
            bool stays = true;
            for (size_t q = j + 1; q < frames && (q <= j + 2 || t[q] - t[j] <= 0.04); ++q)
                if (m[q] > low) { stays = false; break; }
            if (stays) { bestS = p - f; bestJ = j; peak = p; after = f; }
        }
        if (bestJ == 0 || peak < 2 * still + 1) continue;   // (no real movement: a clap out of view)
        // where the motion falls through half its height, between intervals' middles
        const double half = (peak + after) / 2;
        size_t k = bestJ - 2;
        for (size_t q = bestJ - 2; q <= bestJ; ++q) if (m[q] > m[k]) k = q;
        while (k + 1 < frames && m[k + 1] > half) ++k;
        if (k + 1 >= frames) continue;
        const double fr = m[k] != m[k + 1] ? (m[k] - half) / (m[k] - m[k + 1]) : 0.5;
        delays.push_back (mid[k] + fr * (mid[k + 1] - mid[k]) - a);
    }
    out.used = (int) delays.size();
    if (delays.empty()) return out;
    auto median = [] (std::vector<double> v)
    {
        std::sort (v.begin(), v.end());
        const size_t h = v.size() / 2;
        return v.size() % 2 ? v[h] : (v[h - 1] + v[h]) / 2;
    };
    out.seconds = median (delays);
    std::vector<double> dev;
    for (double d : delays) dev.push_back (std::abs (d - out.seconds));
    out.spread = median (dev);
    out.score = std::clamp (1.0 - out.spread / 0.1, 0.0, 1.0);
    out.found = out.used >= 3 && out.spread <= 0.06;
    return out;
}
} // namespace wuvi::align
