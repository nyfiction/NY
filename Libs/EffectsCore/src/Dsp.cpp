#include "EffectsCore/Dsp.h"
#include <algorithm>

namespace fx
{
namespace
{
    // From the un-normalised coefficients
    Biquad normalised (double b0, double b1, double b2, double a0, double a1, double a2)
    {
        return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
    }
}

// Low, high, band-pass and notch (cookbook), written with n = 1 / tan (pi f / rate)
Biquad Biquad::lowPass (double rate, double freq, double q)
{
    const double n = 1.0 / std::tan (pi * freq / rate), n2 = n * n;
    return normalised (1.0, 2.0, 1.0, 1.0 + n / q + n2, 2.0 * (1.0 - n2), 1.0 - n / q + n2);
}

Biquad Biquad::highPass (double rate, double freq, double q)
{
    const double n = std::tan (pi * freq / rate), n2 = n * n;
    // (the same with n = tan: identical to n2 * lowpass's numerator over its denominator)
    return normalised (1.0, -2.0, 1.0, 1.0 + n / q + n2, 2.0 * (n2 - 1.0), 1.0 - n / q + n2);
}

Biquad Biquad::bandPass (double rate, double freq, double q)
{
    const double n = 1.0 / std::tan (pi * freq / rate), n2 = n * n;
    return normalised (n / q, 0.0, -n / q, 1.0 + n / q + n2, 2.0 * (1.0 - n2), 1.0 - n / q + n2);
}

Biquad Biquad::notch (double rate, double freq, double q)
{
    const double n = 1.0 / std::tan (pi * freq / rate), n2 = n * n;
    return normalised (1.0 + n2, 2.0 * (1.0 - n2), 1.0 + n2, 1.0 + n / q + n2, 2.0 * (1.0 - n2), 1.0 - n / q + n2);
}

Biquad Biquad::peak (double rate, double freq, double q, double gain)
{
    const double A = std::sqrt (std::max (0.0, gain)), w = 2.0 * pi * std::max (freq, 2.0) / rate;
    const double alpha = std::sin (w) / (2.0 * q), c2 = -2.0 * std::cos (w);
    return normalised (1.0 + alpha * A, c2, 1.0 - alpha * A, 1.0 + alpha / A, c2, 1.0 - alpha / A);
}

Biquad Biquad::lowShelf (double rate, double freq, double q, double gain)
{
    const double A = std::sqrt (std::max (0.0, gain)), am1 = A - 1.0, ap1 = A + 1.0;
    const double w = 2.0 * pi * std::max (freq, 2.0) / rate, cw = std::cos (w), beta = std::sin (w) * std::sqrt (A) / q;
    return normalised (A * (ap1 - am1 * cw + beta), 2.0 * A * (am1 - ap1 * cw), A * (ap1 - am1 * cw - beta),
                       ap1 + am1 * cw + beta, -2.0 * (am1 + ap1 * cw), ap1 + am1 * cw - beta);
}

Biquad Biquad::highShelf (double rate, double freq, double q, double gain)
{
    const double A = std::sqrt (std::max (0.0, gain)), am1 = A - 1.0, ap1 = A + 1.0;
    const double w = 2.0 * pi * std::max (freq, 2.0) / rate, cw = std::cos (w), beta = std::sin (w) * std::sqrt (A) / q;
    return normalised (A * (ap1 + am1 * cw + beta), -2.0 * A * (am1 + ap1 * cw), A * (ap1 + am1 * cw - beta),
                       ap1 - am1 * cw + beta, 2.0 * (am1 - ap1 * cw), ap1 - am1 * cw - beta);
}

double Biquad::magnitudeAt (double freq, double rate) const
{
    const std::complex<double> z1 = std::polar (1.0, -2.0 * pi * freq / rate), z2 = z1 * z1;
    return std::abs ((b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2));
}

// ------------------------------------------------------------------------------------------------ FFT
RealFFT::RealFFT (int order) : size (1 << order), twiddles ((size_t) (size / 2)), bitReverse ((size_t) size), work ((size_t) size)
{
    for (int k = 0; k < size / 2; ++k) twiddles[(size_t) k] = std::polar (1.0, -2.0 * pi * k / size);
    for (int i = 0; i < size; ++i)
    {
        int r = 0;
        for (int b = 0; b < order; ++b) if (i & (1 << b)) r |= 1 << (order - 1 - b);
        bitReverse[(size_t) i] = r;
    }
}

void RealFFT::transform (bool inv) const
{
    for (int i = 0; i < size; ++i)
        if (bitReverse[(size_t) i] > i) std::swap (work[(size_t) i], work[(size_t) bitReverse[(size_t) i]]);
    for (int len = 2; len <= size; len <<= 1)
    {
        const int half = len / 2, step = size / len;
        for (int start = 0; start < size; start += len)
            for (int k = 0; k < half; ++k)
            {
                auto t = twiddles[(size_t) (k * step)];
                if (inv) t = std::conj (t);
                const auto u = work[(size_t) (start + k)], v = work[(size_t) (start + k + half)] * t;
                work[(size_t) (start + k)] = u + v;
                work[(size_t) (start + k + half)] = u - v;
            }
    }
}

void RealFFT::forward (float* data) const
{
    for (int i = 0; i < size; ++i) work[(size_t) i] = { data[i], 0.0 };
    transform (false);
    for (int k = 0; k <= size / 2; ++k)
    {
        data[2 * k] = (float) work[(size_t) k].real();
        data[2 * k + 1] = (float) work[(size_t) k].imag();
    }
}

void RealFFT::inverse (float* data) const
{
    for (int k = 0; k <= size / 2; ++k) work[(size_t) k] = { data[2 * k], data[2 * k + 1] };
    for (int k = size / 2 + 1; k < size; ++k) work[(size_t) k] = std::conj (work[(size_t) (size - k)]);
    transform (true);
    for (int i = 0; i < size; ++i) data[i] = (float) (work[(size_t) i].real() / size);
}

std::vector<float> sqrtHann (int n)
{
    std::vector<float> w ((size_t) n);
    for (int i = 0; i < n; ++i)
        w[(size_t) i] = (float) std::sqrt (0.5 - 0.5 * std::cos (2.0 * pi * i / n));
    return w;
}
} // namespace fx
