#include "EchoScan/EchoScan.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>

#include <signalsmith-linear/fft.h>

namespace ny::echoscan
{
namespace
{
using cpx = std::complex<double>;

size_t nextPow2 (size_t v) { size_t p = 1; while (p < v) p <<= 1; return p; }

std::vector<double> hann (size_t n)
{
    std::vector<double> w (n);
    for (size_t i = 0; i < n; ++i) w[i] = 0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * (double) i / (double) n);
    return w;
}

// Moving average over +- half (edges: what is there).
std::vector<double> smooth (const std::vector<double>& v, size_t half)
{
    std::vector<double> c (v.size() + 1, 0.0), o (v.size());
    for (size_t i = 0; i < v.size(); ++i) c[i + 1] = c[i] + v[i];
    for (size_t i = 0; i < v.size(); ++i)
    {
        const size_t a = i > half ? i - half : 0, b = std::min (v.size(), i + half + 1);
        o[i] = (c[b] - c[a]) / (double) (b - a);
    }
    return o;
}

struct Needles   // per side: the sharp part of the whitened correlation with the mid, by lag in samples
{
    std::vector<double> sharp[2];
    double noise[2] {};
    int minLag = 0, maxLag = 0;
    double at (int side, int lag, double* exact = nullptr) const   // the needle's height near lag (+-2 samples)
    {
        const auto& s = sharp[side];
        int best = lag;
        for (int k = lag - 2; k <= lag + 2; ++k)
            if (k > 0 && k < maxLag - 1 && s[(size_t) k] > s[(size_t) best]) best = k;
        if (best <= 0 || best >= maxLag - 1) return 0.0;
        if (exact != nullptr)
        {
            const double y0 = s[(size_t) best - 1], y1 = s[(size_t) best], y2 = s[(size_t) best + 1], d = y0 - 2.0 * y1 + y2;
            *exact = best + (d != 0.0 ? 0.5 * (y0 - y2) / d : 0.0);
        }
        return s[(size_t) best] / std::max (noise[side], 1e-30);
    }
};

Needles findNeedles (const float* const ch[2], const std::vector<float>& mid, size_t a, size_t b, double rate, const Settings& set)
{
    Needles nd;
    nd.maxLag = (int) std::round (set.maxLagMs * 0.001 * rate) + 8;
    nd.minLag = (int) std::round (set.minLagMs * 0.001 * rate);
    const size_t maxLag = (size_t) nd.maxLag;
    const size_t N = nextPow2 ((size_t) (0.6 * rate));   // frame of the wet side (~0.74 s at 44.1 kHz)
    const size_t NF = nextPow2 (2 * N + maxLag);
    signalsmith::linear::Pow2FFT<double> fft (NF);
    const auto win = hann (N);
    const double binHz = rate / (double) NF;
    const size_t k0 = std::max<size_t> (1, (size_t) (set.lowHz / binHz)), k1 = std::min (NF / 2, (size_t) (set.highHz / binHz));
    std::vector<cpx> in (NF), X[2] { std::vector<cpx> (NF), std::vector<cpx> (NF) }, Y (NF), acc[2] { std::vector<cpx> (NF), std::vector<cpx> (NF) };
    std::vector<double> mag (NF / 2 + 1);
    const size_t first = std::max (a, maxLag);
    for (size_t s = first; s + N <= b; s += N / 2)
    {
        for (int c = 0; c < 2; ++c)
        {
            std::fill (in.begin(), in.end(), cpx {});
            for (size_t i = 0; i < N; ++i) in[i] = { ch[c][s + i] * win[i], 0.0 };
            fft.fft (in.data(), X[c].data());
        }
        std::fill (in.begin(), in.end(), cpx {});
        for (size_t j = 0; j < N + maxLag; ++j) in[j] = { (double) mid[s - maxLag + j], 0.0 };
        fft.fft (in.data(), Y.data());
        // one whitening for both sides (so their needles compare): the wet frames' own smoothed spectrum
        for (size_t k = 0; k <= NF / 2; ++k) mag[k] = std::abs (X[0][k]) + std::abs (X[1][k]);
        const auto W = smooth (mag, 32);
        double floor = 0.0;
        for (size_t k = k0; k <= k1; ++k) floor = std::max (floor, W[k]);
        floor *= 1e-4;
        for (int c = 0; c < 2; ++c)
            for (size_t k = k0; k <= k1; ++k)
            {
                const double w = W[k] + floor, y = std::abs (Y[k]) + 1e-30;
                acc[c][k] += X[c][k] * std::conj (Y[k]) / (w * y);
            }
    }
    const size_t smoothHalf = (size_t) (0.002 * rate);
    for (int c = 0; c < 2; ++c)
    {
        // real-signal cross-spectrum: fill the mirror half, back to lags
        for (size_t k = 1; k < NF / 2; ++k) acc[c][NF - k] = std::conj (acc[c][k]);
        std::vector<cpx> r (NF);
        fft.ifft (acc[c].data(), r.data());
        std::vector<double> v (maxLag);
        for (size_t lag = 0; lag < maxLag; ++lag) v[lag] = r[(lag + NF - maxLag) % NF].real();   // index lag - maxLag
        const auto hump = smooth (v, smoothHalf);
        nd.sharp[c].resize (maxLag);
        for (size_t lag = 0; lag < maxLag; ++lag) nd.sharp[c][lag] = v[lag] - hump[lag];
        // noise floor: the median spread of the sharp part, beyond the shortest lag looked for
        std::vector<double> m;
        for (size_t lag = (size_t) std::max (nd.minLag, 1); lag < maxLag; ++lag) m.push_back (std::abs (nd.sharp[c][lag]));
        if (m.empty()) continue;
        std::nth_element (m.begin(), m.begin() + (ptrdiff_t) (m.size() / 2), m.end());
        nd.noise[c] = 1.4826 * m[m.size() / 2];
    }
    return nd;
}

struct Peak { int lag; double z; };

std::vector<Peak> peaks (const Needles& nd, int side, double rate, double minZ)
{
    std::vector<Peak> p;
    const auto& s = nd.sharp[side];
    const int guard = std::max (1, (int) (0.005 * rate));
    for (int k = std::max (nd.minLag, 1); k < nd.maxLag - 8; ++k)
    {
        const double z = s[(size_t) k] / std::max (nd.noise[side], 1e-30);
        if (z < minZ) continue;
        bool top = true;
        for (int j = std::max (1, k - guard); j <= std::min (nd.maxLag - 1, k + guard) && top; ++j)
            if (s[(size_t) j] > s[(size_t) k]) top = false;
        if (top) p.push_back ({ k, z });
    }
    std::sort (p.begin(), p.end(), [] (const Peak& x, const Peak& y) { return x.z > y.z; });
    return p;
}

// Echo levels from short-time spectra, all repeats fitted together (a held, harmonic sound is still there when its
// first echo arrives, so repeat 1 and 2 must not be measured apart): for each echo frame E(t), regressors M(t - k d),
// k = 1..repeats; the cells used are those where one regressor is strong (top tenth of the mid) and mono-like (the
// same on both sides), so the dry sound clearly leads; least squares over them.
struct Levels { std::vector<double> db[2]; };

Levels measureLevels (const float* const ch[2], const std::vector<float>& mid, size_t n, size_t a, size_t b, double rate,
                      const Settings& set, const double delaySamples[2], int repeats)
{
    const size_t N = 2048, hop = 512;
    signalsmith::linear::Pow2FFT<double> fft (N);
    const auto win = hann (N);
    const double binHz = rate / (double) N;
    const size_t k0 = std::max<size_t> (1, (size_t) (set.lowHz / binHz)), k1 = std::min (N / 2 - 1, (size_t) (set.highHz / binHz));
    const size_t nb = k1 - k0 + 1;
    std::vector<cpx> in (N), out (N);
    auto spectrum = [&] (const float* x, size_t at, cpx* dst) {
        for (size_t i = 0; i < N; ++i) in[i] = { x[at + i] * win[i], 0.0 };
        fft.fft (in.data(), out.data());
        std::copy (out.begin() + (ptrdiff_t) k0, out.begin() + (ptrdiff_t) k1 + 1, dst);
    };
    // the strong-cell threshold: top tenth of the mid's mono-like cells in [a, b)
    std::vector<cpx> M (nb), Ls (nb), Rs (nb);
    std::vector<double> powers;
    for (size_t p = a; p + N <= b; p += hop)
    {
        spectrum (mid.data(), p, M.data()); spectrum (ch[0], p, Ls.data()); spectrum (ch[1], p, Rs.data());
        for (size_t k = 0; k < nb; ++k)
            if ((Ls[k] * std::conj (Rs[k])).real() > 0.9 * std::abs (Ls[k]) * std::abs (Rs[k])) powers.push_back (std::norm (M[k]));
    }
    Levels lv;
    if (powers.empty()) return lv;
    std::nth_element (powers.begin(), powers.begin() + (ptrdiff_t) (powers.size() * 9 / 10), powers.end());
    const double threshold = powers[powers.size() * 9 / 10];
    const size_t K = (size_t) repeats;
    std::vector<std::vector<cpx>> X (K, std::vector<cpx> (nb));
    std::vector<std::vector<char>> strong (K, std::vector<char> (nb));
    std::vector<cpx> E (nb);
    for (int c = 0; c < 2; ++c)
    {
        const size_t d = (size_t) std::llround (delaySamples[c]);
        std::vector<double> A (K * K, 0.0), y (K, 0.0);
        // echo frames t: their first regressor (the dry sound one delay back) inside [a, b)
        for (size_t t = a + d; t + N <= std::min (n, b + d); t += hop)
        {
            if (t < K * d) continue;
            bool any = false;
            for (size_t k = 0; k < K; ++k)
            {
                const size_t q = t - (k + 1) * d;
                spectrum (mid.data(), q, X[k].data()); spectrum (ch[0], q, Ls.data()); spectrum (ch[1], q, Rs.data());
                for (size_t i = 0; i < nb; ++i)
                {
                    strong[k][i] = std::norm (X[k][i]) >= threshold
                                && (Ls[i] * std::conj (Rs[i])).real() > 0.9 * std::abs (Ls[i]) * std::abs (Rs[i]);
                    any |= strong[k][i] != 0;
                }
            }
            if (! any) continue;
            spectrum (ch[c], t, E.data());
            for (size_t i = 0; i < nb; ++i)
            {
                bool use = false;
                for (size_t k = 0; k < K; ++k) use |= strong[k][i] != 0;
                if (! use) continue;
                for (size_t j = 0; j < K; ++j)
                {
                    y[j] += (E[i] * std::conj (X[j][i])).real();
                    for (size_t k = 0; k < K; ++k) A[j * K + k] += (X[j][i] * std::conj (X[k][i])).real();
                }
            }
        }
        // solve A g = y (Gaussian elimination, K is small)
        std::vector<double> g (K, 0.0);
        bool ok = A[0] > 0.0;
        for (size_t col = 0; col < K && ok; ++col)
        {
            size_t piv = col;
            for (size_t r = col + 1; r < K; ++r) if (std::abs (A[r * K + col]) > std::abs (A[piv * K + col])) piv = r;
            if (std::abs (A[piv * K + col]) < 1e-30) { ok = false; break; }
            for (size_t k = 0; k < K; ++k) std::swap (A[col * K + k], A[piv * K + k]);
            std::swap (y[col], y[piv]);
            for (size_t r = 0; r < K; ++r)
                if (r != col)
                {
                    const double f = A[r * K + col] / A[col * K + col];
                    for (size_t k = 0; k < K; ++k) A[r * K + k] -= f * A[col * K + k];
                    y[r] -= f * y[col];
                }
        }
        for (size_t k = 0; k < K; ++k)
        {
            if (ok) g[k] = y[k] / A[k * K + k];
            lv.db[c].push_back (g[k] > 0.0 ? 20.0 * std::log10 (g[k]) : -99.0);
        }
    }
    return lv;
}
}

std::string noteName (double ms, double bpm, double* errorMs)
{
    if (bpm <= 0.0 || ms <= 0.0) return {};
    const double beat = 60000.0 / bpm;   // a quarter note
    struct Value { const char* name; double quarters; };
    static const Value values[] = {
        { "1/1", 4.0 }, { "1/2", 2.0 }, { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/32", 0.125 },
        { "1/2 dotted", 3.0 }, { "1/4 dotted", 1.5 }, { "1/8 dotted", 0.75 }, { "1/16 dotted", 0.375 },
        { "1/2 triplet", 4.0 / 3.0 }, { "1/4 triplet", 2.0 / 3.0 }, { "1/8 triplet", 1.0 / 3.0 }, { "1/16 triplet", 1.0 / 6.0 },
        { "5/8 (1/2 + 1/8)", 2.5 }, { "5/16 (1/4 + 1/16)", 1.25 }, { "7/16 (1/4 dotted + 1/16)", 1.75 },
    };
    const Value* best = &values[0];
    for (const auto& v : values)
        if (std::abs (std::log (ms / (v.quarters * beat))) < std::abs (std::log (ms / (best->quarters * beat)))) best = &v;
    const double err = ms - best->quarters * beat;
    if (errorMs != nullptr) *errorMs = err;
    return best->name;
}

Result scan (const float* left, const float* right, size_t n, double rate, const Settings& set)
{
    Result res;
    std::vector<float> mid (n);
    for (size_t i = 0; i < n; ++i) mid[i] = 0.5f * (left[i] + right[i]);
    const float* ch[2] { left, right };
    const size_t a = (size_t) std::clamp (set.from * rate, 0.0, (double) n);
    const size_t b = set.to < 0.0 ? n : (size_t) std::clamp (set.to * rate, (double) a, (double) n);
    res.seconds = (double) (b - a) / rate;
    const auto nd = findNeedles (ch, mid, a, b, rate, set);

    double delay[2] {};
    Line* line[2] { &res.left, &res.right };
    for (int c = 0; c < 2; ++c)
    {
        line[c]->side = c;
        const auto p = peaks (nd, c, rate, set.minZ);
        if (p.empty()) continue;
        double exact = p[0].lag;
        line[c]->z = nd.at (c, p[0].lag, &exact);
        delay[c] = exact;
        line[c]->ms = exact / rate * 1000.0;
    }
    // a side without its own needle: often a mono delay (both sides the same time) is still caught on the other side
    res.found = delay[0] > 0.0 || delay[1] > 0.0;
    if (! res.found) return res;
    for (int c = 0; c < 2; ++c)
        if (delay[c] == 0.0) { delay[c] = delay[1 - c]; line[c]->ms = line[1 - c]->ms; line[c]->z = nd.at (c, (int) std::lround (delay[c])); }

    const int repeats = 3;
    auto lv = measureLevels (ch, mid, n, a, b, rate, set, delay, repeats);
    // The mid holds the echoes too, so a repeat partly stands in for the next one and the later repeats read low.
    // Twice: take the echoes measured so far out of the mid (inverting the delay: dry = mid - half of both sides'
    // echoes of the dry), and measure again against that.
    for (int pass = 0; pass < 2; ++pass)
    {
        std::vector<float> dry (n);
        struct Tap { size_t d; double g; };
        std::vector<Tap> taps;
        for (int c = 0; c < 2; ++c)
            for (int r = 1; r <= repeats && (size_t) (r - 1) < lv.db[c].size(); ++r)
                if (lv.db[c][(size_t) r - 1] > -60.0)
                    taps.push_back ({ (size_t) std::llround (delay[c] * r), 0.5 * std::pow (10.0, lv.db[c][(size_t) r - 1] / 20.0) });
        for (size_t i = 0; i < n; ++i)
        {
            double v = mid[i];
            for (const auto& t : taps) if (i >= t.d) v -= t.g * dry[i - t.d];
            dry[i] = (float) v;
        }
        lv = measureLevels (ch, dry, n, a, b, rate, set, delay, repeats);
    }
    for (int c = 0; c < 2; ++c)
    {
        for (int r = 1; r <= repeats; ++r)
        {
            Repeat rp;
            double exact = delay[c] * r;
            rp.z = nd.at (c, (int) std::lround (delay[c] * r), &exact);
            rp.ms = (r == 1 ? delay[c] : exact) / rate * 1000.0;
            rp.levelDb = (size_t) (r - 1) < lv.db[c].size() ? lv.db[c][(size_t) r - 1] : -99.0;
            line[c]->repeats.push_back (rp);
        }
        line[c]->feedbackDb = line[c]->repeats[1].levelDb - line[c]->repeats[0].levelDb;
        line[c]->note = noteName (line[c]->ms, set.bpm, &line[c]->noteErrorMs);
    }
    // ping-pong: a needle at the sum of the two times (and not merely a repeat)
    const int sum = (int) std::lround (delay[0] + delay[1]);
    if (std::abs (delay[0] - delay[1]) > 0.002 * rate)
        res.pingPong = (sum < nd.maxLag - 8) && std::max (nd.at (0, sum), nd.at (1, sum)) >= set.minZ;

    // needles nothing above explains
    for (int c = 0; c < 2; ++c)
        for (const auto& p : peaks (nd, c, rate, set.minZ))
        {
            auto near = [&] (double lag) { return std::abs (p.lag - lag) <= 0.002 * rate; };
            bool known = false;
            for (int r = 1; r <= repeats + 1; ++r) known |= near (delay[c] * r) || near (delay[1 - c] * r);
            known |= near (std::abs (delay[0] - delay[1])) || near (delay[0] + delay[1]);
            if (! known) res.others.push_back ({ c, p.lag / rate * 1000.0, p.z });
        }
    std::sort (res.others.begin(), res.others.end(), [] (const auto& x, const auto& y) { return x.z > y.z; });
    if (res.others.size() > 6) res.others.resize (6);
    return res;
}

std::string report (const Result& r, const Settings& set)
{
    std::string s;
    char buf[256];
    std::snprintf (buf, sizeof buf, "EchoScan: %.1f s analysed, %.0f-%.0f Hz\n", r.seconds, set.lowHz, set.highHz);
    s += buf;
    if (! r.found) return s + "  no echo stands out\n";
    for (const Line* l : { &r.left, &r.right })
    {
        std::snprintf (buf, sizeof buf, "  %-5s %8.2f ms", l->side == 0 ? "Left" : "Right", l->ms);
        s += buf;
        if (! l->note.empty())
        {
            const double pct = 100.0 * l->noteErrorMs / (l->ms - l->noteErrorMs);
            std::snprintf (buf, sizeof buf, "  %s %s %+.1f ms (%+.1f%%)%s", std::abs (pct) <= 0.5 ? "=" : "~", l->note.c_str(),
                           l->noteErrorMs, pct, std::abs (pct) > 0.5 ? ": off the tempo grid, set in ms" : "");
            s += buf;
        }
        s += "\n";
        for (size_t i = 0; i < l->repeats.size(); ++i)
        {
            const auto& rp = l->repeats[i];
            std::snprintf (buf, sizeof buf, "        repeat %zu at %8.2f ms: %6.1f dB against the dry sound  (needle %4.1f%s)\n",
                           i + 1, rp.ms, rp.levelDb, rp.z, rp.z < set.minZ ? ", weak" : "");
            s += buf;
        }
        std::snprintf (buf, sizeof buf, "        feedback (repeat 2 against 1): %.1f dB\n", l->feedbackDb);
        s += buf;
    }
    s += r.pingPong ? "  ping-pong: yes (each side's repeat feeds the other)\n" : "  ping-pong: no (each side repeats itself)\n";
    for (const auto& o : r.others)
    {
        std::snprintf (buf, sizeof buf, "  other echo: %s %.1f ms (needle %.1f)\n", o.side == 0 ? "left" : "right", o.ms, o.z);
        s += buf;
    }
    return s;
}
}
