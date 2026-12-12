// Band-limited reading (1.21.0; Chop's owner: "when Chop plays a note too high above its original pitch, there's a lot
// of aliasing ... I want the live filter. I also want Jung to use that filter").
//
// Playing a recording faster moves its whole spectrum up: what lands above the output's Nyquist folds back as
// inharmonic tones. 4-point Hermite (every instrument's reading before 1.21.0) has no filter in front of it, so a take
// an octave up kept everything from 12 to 24 kHz folded down into the band (measured on bright takes: the error -29 dB
// under the note an octave up, -16 dB nearly two octaves up).
//
// Here a sample is read through a Kaiser-windowed sinc whose cutoff follows the reading speed `step` (source frames per
// output frame): at the full band while step <= 1 (the take's own pitch or lower: it only interpolates, and at a whole
// frame it returns that frame exactly), lowered to the output's Nyquist (1 / step of the source's) above it, so what
// would fold is removed before it can. The kernel spans `zeros` zero crossings each side of its cutoff, so an upward
// shift reads more frames (24 at the full band, 48 an octave up; capped at `maxStep`: three octaves). 12 zero crossings
// and Kaiser beta 8: flat to ~19 kHz of the output; whatever would fold back under ~19 kHz is ~80 dB down or more.
//
// Frames outside [lo, hi) read as silence (a zone never borrows its neighbour's sound).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace sampleplay::sinc
{
inline constexpr int zeros = 12;          // zero crossings each side of the kernel, at its cutoff
inline constexpr int perZero = 256;       // table steps per zero crossing (read with linear interpolation)
inline constexpr double maxStep = 8.0;    // faster than this is filtered as this (the kernel's length is bounded)
inline constexpr double beta = 8.0;       // the Kaiser window's shape

struct Table
{
    std::array<float, zeros * perZero + 2> h {};
    Table()
    {
        auto bessel0 = [] (double v)
        {
            double s = 1.0, t = 1.0;
            for (int k = 1; k < 40; ++k)
            {
                t *= (v / (2.0 * k)) * (v / (2.0 * k));
                s += t;
            }
            return s;
        };
        const double norm = bessel0 (beta);
        for (int i = 0; i < (int) h.size(); ++i)
        {
            const double x = (double) i / perZero, u = x / zeros;
            const double si = x == 0.0 ? 1.0 : std::sin (3.14159265358979323846 * x) / (3.14159265358979323846 * x);
            h[(size_t) i] = u >= 1.0 ? 0.0f : (float) (si * bessel0 (beta * std::sqrt (1.0 - u * u)) / norm);
        }
    }
};

inline const Table& table()   // (made once, thread-safe; the instruments ask for it in prepare, off the audio thread)
{
    static const Table t;
    return t;
}

inline float cutoffFor (double step) { return step <= 1.0 ? 1.0f : (float) (1.0 / std::min (step, maxStep)); }

// The sample at position p (frames), reading `step` frames per output frame; at (k) gives frame k, for k in [lo, hi)
template <typename At>
inline float read (const At& at, int lo, int hi, double p, double step)
{
    const float fc = cutoffFor (step);
    const int k0 = (int) std::floor (p);
    const double frac = p - k0;
    if (fc >= 1.0f && frac == 0.0)
        return k0 >= lo && k0 < hi ? at (k0) : 0.0f;   // a whole frame at the full band: itself
    const int half = (int) std::ceil (zeros / fc);
    const auto& h = table().h;
    const float scale = fc * (float) perZero;
    const int a = std::max (lo, k0 - half + 1), b = std::min (hi - 1, k0 + half);
    float sum = 0.0f;
    for (int k = a; k <= b; ++k)
    {
        const float u = (float) std::abs (p - k) * scale;
        const int i = (int) u;
        if (i >= zeros * perZero)
            continue;
        const float f = u - (float) i;
        sum += at (k) * (h[(size_t) i] + f * (h[(size_t) i + 1] - h[(size_t) i]));
    }
    return sum * fc;
}
} // namespace sampleplay::sinc
