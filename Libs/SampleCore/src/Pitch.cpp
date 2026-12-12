#include <SampleCore/Pitch.h>
#include <algorithm>
#include <cmath>
#include <complex>

namespace samplecore::pitch
{
namespace
{
    // In-place iterative radix-2 FFT (size a power of 2). inverse = true also divides by n.
    void fft (std::vector<std::complex<double>>& a, bool inverse)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)   // bit-reversal permutation
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j)
                std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = 2.0 * M_PI / (double) len * (inverse ? 1.0 : -1.0);
            const std::complex<double> wl (std::cos (ang), std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<double> w (1.0, 0.0);
                for (size_t k = 0; k < len / 2; ++k)
                {
                    const auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v;
                    a[i + k + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
        if (inverse)
            for (auto& x : a)
                x /= (double) n;
    }
}

std::vector<double> powerSpectrum (const float* x, int length, int fftSize)
{
    std::vector<std::complex<double>> a ((size_t) fftSize);
    const int n = std::min (length, fftSize);
    for (int i = 0; i < n; ++i)
        a[(size_t) i] = x[i] * (0.5 - 0.5 * std::cos (2.0 * M_PI * i / std::max (1, n - 1)));
    fft (a, false);
    std::vector<double> p ((size_t) fftSize / 2 + 1);
    for (size_t k = 0; k < p.size(); ++k)
        p[k] = std::norm (a[k]);
    return p;
}

double hzToMidi (double hz) { return 69.0 + 12.0 * std::log2 (hz / 440.0); }
double midiToHz (double note) { return 440.0 * std::exp2 ((note - 69.0) / 12.0); }

double median (std::vector<double> v)
{
    if (v.empty())
        return 0.0;
    std::sort (v.begin(), v.end());
    const size_t n = v.size();
    return n % 2 == 1 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

Estimate yin (const float* x, int length, double rate, double minHz, double maxHz, bool subOctaveCheck)
{
    Estimate e;
    const int maxLag = (int) std::ceil (rate / minHz);
    const int minLag = std::max (2, (int) std::floor (rate / maxHz));
    const int w = length - maxLag - 2;   // integration window
    if (w < maxLag || minLag >= maxLag)
        return e;
    const int used = w + maxLag + 2;

    // d(tau) = sum_j (x_j - x_{j+tau})^2 = E(0..w) + E(tau..tau+w) - 2 r(tau), r = the correlation of x[0, w) with x.
    size_t n = 1;
    while (n < (size_t) used + 1)
        n <<= 1;
    std::vector<std::complex<double>> a (n), b (n);
    for (int j = 0; j < w; ++j)
        a[(size_t) j] = x[j];
    for (int j = 0; j < used; ++j)
        b[(size_t) j] = x[j];
    fft (a, false);
    fft (b, false);
    for (size_t k = 0; k < n; ++k)
        b[k] = std::conj (a[k]) * b[k];
    fft (b, true);
    std::vector<double> energy ((size_t) used + 1, 0.0);   // prefix sums of x^2
    for (int j = 0; j < used; ++j)
        energy[(size_t) j + 1] = energy[(size_t) j] + (double) x[j] * x[j];

    std::vector<double> d ((size_t) maxLag + 2, 0.0);
    for (int tau = 1; tau <= maxLag + 1; ++tau)
        d[(size_t) tau] = std::max (0.0, energy[(size_t) w] + energy[(size_t) (tau + w)] - energy[(size_t) tau]
                                             - 2.0 * b[(size_t) tau].real());
    // Cumulative mean normalised difference.
    std::vector<double> cmnd (d.size(), 1.0);
    double running = 0.0;
    for (size_t tau = 1; tau < d.size(); ++tau)
    {
        running += d[tau];
        cmnd[tau] = running > 0.0 ? d[tau] * (double) tau / running : 1.0;
    }
    // The first dip under the threshold (else the global minimum), then its local minimum.
    int best = -1;
    for (int tau = minLag; tau <= maxLag; ++tau)
        if (cmnd[(size_t) tau] < 0.15)
        {
            while (tau + 1 <= maxLag && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau])
                ++tau;
            best = tau;
            break;
        }
    if (best < 0)
    {
        best = minLag;
        for (int tau = minLag; tau <= maxLag; ++tau)
            if (cmnd[(size_t) tau] < cmnd[(size_t) best])
                best = tau;
    }
    if (subOctaveCheck && cmnd[(size_t) best] > 0.05 && 2 * best + 3 <= maxLag)
    {
        int sub = 2 * best - 3;
        for (int tau = 2 * best - 3; tau <= 2 * best + 3; ++tau)
            if (cmnd[(size_t) tau] < cmnd[(size_t) sub])
                sub = tau;
        if (cmnd[(size_t) sub] < 0.6 * cmnd[(size_t) best])
            best = sub;
    }
    // Parabolic interpolation around the dip.
    double lag = best;
    if (best > 1 && best < maxLag)
    {
        const double p = cmnd[(size_t) best - 1], q = cmnd[(size_t) best], r = cmnd[(size_t) best + 1];
        const double den = p - 2.0 * q + r;
        if (std::abs (den) > 1.0e-12)
            lag = best + 0.5 * (p - r) / den;
    }
    e.hz = rate / lag;
    e.clarity = 1.0 - cmnd[(size_t) best];
    return e;
}

namespace
{
    // The readings' middle one; of an even number, the UPPER of the two middle ones (Jung's notes[n / 2]), never their
    // mean: the result is always a pitch some window read. (1.0.0-1.1.0 averaged the two, which tuned takes 1-15 c
    // away from Jung's direct YIN, and the mean of two readings an octave or a semitone apart is no note at all.)
    double middleReading (std::vector<double> v)
    {
        if (v.size() < 3)
            return 0.0;
        std::sort (v.begin(), v.end());
        return v[v.size() / 2];
    }
}

double medianNote (const float* x, int from, int to, double rate, double minHz, double maxHz)
{
    const int win = (int) (0.1 * rate), hop = (int) (0.05 * rate);
    std::vector<double> notes;
    for (int s = from; s + win <= to; s += hop)
    {
        const auto e = yin (x + s, win, rate, minHz, maxHz);
        if (e.hz > 0.0 && e.clarity > 0.85)
            notes.push_back (hzToMidi (e.hz));
    }
    return middleReading (std::move (notes));
}

double medianNoteOrShort (const float* x, int from, int to, double rate, double minHz, double maxHz)
{
    if (const double n = medianNote (x, from + (int) (0.08 * rate), to, rate, minHz, maxHz); n > 0.0)
        return n;
    std::vector<double> notes;
    const int win = (int) (0.06 * rate), hop = (int) (0.02 * rate), end = std::min (to, from + (int) (0.6 * rate));
    for (int s = from + (int) (0.03 * rate); s + win <= end; s += hop)
    {
        const auto e = yin (x + s, win, rate, std::max (minHz, 35.0), maxHz);
        if (e.hz > 0.0 && e.clarity > 0.8)
            notes.push_back (hzToMidi (e.hz));
    }
    return middleReading (std::move (notes));
}
} // namespace samplecore::pitch
