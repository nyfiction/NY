// The "matched" second-order design (EffectsCore 1.11.0: moved here from ChannelStrip.cpp unchanged, so Channel EQ and
// Resonance EQ share it; the tests' fingerprints of the channel strip, recorded with 1.10.0, prove it sounds the same).
// Internal to the library (src/), not an API.
//
// The poles are the analog prototype's poles mapped exactly (z = e^(sT)); the zeros are chosen so the response equals
// the analog one at 0 Hz and at half the sample rate and follows it (least squares) around the band's frequency (the
// magnitude-matching idea described by Martin Vicanek, "Matched Second Order Digital Filters", 2016). Bells and shelves
// keep their analog shape up to the top of the range instead of being squeezed towards half the sample rate.
#pragma once

#include "EffectsCore/Dsp.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace fx::detail
{
// A second-order analog prototype, s normalised to the band's frequency: H(s) = (n2 s^2 + n1 s + n0) / (d2 s^2 + d1 s + d0)
// (d2 = 0: first order)
struct Analog
{
    double n2, n1, n0, d2, d1, d0;
    double power (double w) const   // |H(jw)|^2
    {
        const double nr = n0 - n2 * w * w, ni = n1 * w, dr = d0 - d2 * w * w, di = d1 * w;
        return (nr * nr + ni * ni) / std::max (1.0e-300, dr * dr + di * di);
    }
    std::complex<double> at (double w) const
    {
        const std::complex<double> s (0.0, w);
        return (n2 * s * s + n1 * s + n0) / (d2 * s * s + d1 * s + d0);
    }
};

inline Analog analogBell (double gain, double q) { const double A = std::sqrt (gain); return { 1, A / q, 1, 1, 1 / (A * q), 1 }; }
inline Analog analogLowShelf (double gain, double q)
{
    const double A = std::sqrt (gain), r = std::sqrt (A) / q;
    return { A, A * r, A * A, A, r, 1 };
}
inline Analog analogHighShelf (double gain, double q)
{
    const double A = std::sqrt (gain), r = std::sqrt (A) / q;
    return { A * A, A * r, A, 1, r, A };
}
inline Analog analogLowPass (double q) { return { 0, 0, 1, 1, 1 / q, 1 }; }
inline Analog analogHighPass (double q) { return { 1, 0, 0, 1, 1 / q, 1 }; }
inline Analog analogLowPass1() { return { 0, 0, 1, 0, 1, 1 }; }
inline Analog analogHighPass1() { return { 0, 1, 0, 0, 1, 1 }; }

// The digital section whose poles are the prototype's, mapped exactly, and whose response meets the prototype's at
// 0 Hz and at half the sample rate, and follows it as closely as it can around f
inline Biquad matched (const Analog& h, double f, double rate)
{
    f = std::clamp (f, 1.0, rate * 0.47);
    const double w0 = 2.0 * pi * f / rate;
    const double atNyquist = pi / w0;   // half the sample rate, in units of f
    Biquad c;
    if (h.d2 == 0.0)   // first order
    {
        const double z = std::exp (-h.d0 / h.d1 * w0);
        c.a1 = -z; c.a2 = 0;
        const double B0 = (1 - z) * (1 - z) * h.power (0), B1 = (1 + z) * (1 + z) * h.power (atNyquist);
        const double s0 = std::sqrt (B0), s1 = std::sqrt (B1);
        c.b0 = 0.5 * (s0 + s1); c.b1 = 0.5 * (s0 - s1); c.b2 = 0;
        return c;
    }
    // poles: the roots of d2 s^2 + d1 s + d0, each mapped to e^(s w0)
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
    // |H|^2 of a biquad = (B0 phi0 + B1 phi1 + B2 phi2) / (A0 phi0 + A1 phi1 + A2 phi2), phi1 = sin^2 (w / 2),
    // phi0 = 1 - phi1, phi2 = 4 phi0 phi1; the B's from the three matched points, then factored back into b's
    // B0 and B1 come from 0 Hz and half the sample rate; B2, the one left, is fitted (least squares on the ratio of
    // the two responses) over 24 points from two octaves under f to two over it, where the band does its work
    const double A0 = (1 + c.a1 + c.a2) * (1 + c.a1 + c.a2), A1 = (1 - c.a1 + c.a2) * (1 - c.a1 + c.a2), A2 = -4 * c.a2;
    const double B0 = A0 * h.power (0), B1 = A1 * h.power (atNyquist);
    double num = 0.0, den = 0.0;
    const double lo = w0 / 4.0, hi = std::min (pi * 0.98, w0 * 4.0);
    for (int i = 0; i < 24; ++i)
    {
        const double w = lo * std::pow (hi / lo, i / 23.0), phi1 = std::sin (w / 2) * std::sin (w / 2), phi0 = 1 - phi1, phi2 = 4 * phi0 * phi1;
        const double scale = (A0 * phi0 + A1 * phi1 + A2 * phi2) * h.power (w / w0);
        if (scale <= 1.0e-300) continue;
        const double fixed = (B0 * phi0 + B1 * phi1) / scale - 1.0, slope = phi2 / scale;
        num += fixed * slope;
        den += slope * slope;
    }
    const double B2 = den > 0.0 ? -num / den : 0.0;
    const double s0 = std::sqrt (B0), s1 = std::sqrt (B1), W = 0.5 * (s0 + s1);
    c.b0 = 0.5 * (W + std::sqrt (std::max (0.0, W * W + B2)));
    c.b1 = 0.5 * (s0 - s1);
    c.b2 = W - c.b0;
    return c;
}

// A cut is the exact inverse of the boost by as much (for bells and shelves alike), and the matched design follows the
// analog curve best for the one whose poles are lower: that one is designed, the other is it turned over (its zeros
// are inside the unit circle, so the inverse is stable)
inline Biquad inverted (const Biquad& c)
{
    return { 1.0 / c.b0, c.a1 / c.b0, c.a2 / c.b0, c.b1 / c.b0, c.b2 / c.b0 };
}

// The Q of each second-order stage of a Butterworth filter of `order`, and whether it has a first-order stage
inline int butterworth (int order, double* qs, bool& firstOrder)
{
    firstOrder = (order % 2) == 1;
    const int pairs = order / 2;
    for (int k = 1; k <= pairs; ++k) qs[k - 1] = 1.0 / (2.0 * std::sin (pi * (2 * k - 1) / (2.0 * order)));
    return pairs;
}

// A biquad in double precision (transposed direct form II): low bands at high sample rates stay exact
struct Section
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0;
    void set (const Biquad& c) { b0 = c.b0; b1 = c.b1; b2 = c.b2; a1 = c.a1; a2 = c.a2; }
    void clear() { s1 = s2 = 0; }
    double run (double x)
    {
        const double y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        return y;
    }
};
} // namespace fx::detail
