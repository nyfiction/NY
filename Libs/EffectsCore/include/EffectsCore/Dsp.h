// The building blocks the effects are made of: decibels, biquad filters (Robert Bristow-Johnson's "Audio EQ
// Cookbook" designs; the pass / notch ones written in the bilinear transform's n = 1 / tan (pi f / rate) form), and a
// real FFT (radix 2; forward unscaled, inverse divided by N).
#pragma once

#include <cmath>
#include <algorithm>
#include <complex>
#include <cstdint>
#include <utility>
#include <vector>

namespace fx
{
constexpr double pi = 3.14159265358979323846;

inline float dbToGain (float db, float minusInfinityDb = -100.0f) { return db > minusInfinityDb ? std::pow (10.0f, db * 0.05f) : 0.0f; }
inline float gainToDb (float gain, float minusInfinityDb = -100.0f)
{
    return gain > 0.0f ? std::max (minusInfinityDb, 20.0f * std::log10 (gain)) : minusInfinityDb;
}

// A biquad's coefficients, normalised (a0 = 1)
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    static Biquad lowPass (double rate, double freq, double q = 1.0 / std::sqrt (2.0));
    static Biquad highPass (double rate, double freq, double q = 1.0 / std::sqrt (2.0));
    static Biquad bandPass (double rate, double freq, double q);
    static Biquad notch (double rate, double freq, double q);
    static Biquad peak (double rate, double freq, double q, double gain);        // gain: linear
    static Biquad lowShelf (double rate, double freq, double q, double gain);
    static Biquad highShelf (double rate, double freq, double q, double gain);

    double magnitudeAt (double freq, double rate) const;   // linear gain at freq
};

// One channel of a biquad (transposed direct form II). Changing the coefficients keeps its memory (no click).
class BiquadFilter
{
public:
    void set (const Biquad& c) noexcept
    {
        b0 = (float) c.b0; b1 = (float) c.b1; b2 = (float) c.b2; a1 = (float) c.a1; a2 = (float) c.a2;
    }
    void reset() noexcept { s1 = s2 = 0.0f; }
    float process (float x) noexcept
    {
        const float y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        return y;
    }
private:
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0;
};

// Real FFT of 2^order points. Both transforms work in place on 2 * size floats:
//   forward: size real samples in -> size / 2 + 1 complex bins out, interleaved (re, im), unscaled
//   inverse: those bins in -> size real samples out, divided by size
class RealFFT
{
public:
    explicit RealFFT (int order);
    int getSize() const noexcept { return size; }
    void forward (float* data) const;
    void inverse (float* data) const;
private:
    int size;
    std::vector<std::complex<double>> twiddles;
    std::vector<int> bitReverse;
    mutable std::vector<std::complex<double>> work;
    void transform (bool inverse) const;
};

// A queue of (position, value) pairs in a ring of fixed size, made in prepare(): the running maximum (or minimum) of
// a sliding window keeps its candidates here, each entering at the back and leaving once. It never allocates while
// the sound plays (1.7.0; std::deque did).
template <typename T>
class SlidingQueue
{
public:
    void reserve (int capacity) { ring.assign ((size_t) std::max (2, capacity + 1), {}); clear(); }
    void clear() { head = 0; count = 0; }
    bool empty() const { return count == 0; }
    const std::pair<std::int64_t, T>& front() const { return ring[(size_t) head]; }
    const std::pair<std::int64_t, T>& back() const { return ring[(size_t) at (count - 1)]; }
    void popFront() { head = at (1); --count; }
    void popBack() { --count; }
    void pushBack (std::int64_t position, T value)
    {
        if (count == (int) ring.size()) popFront();   // (never: the window is smaller than the ring)
        ring[(size_t) at (count)] = { position, value };
        ++count;
    }
private:
    std::vector<std::pair<std::int64_t, T>> ring;
    int head = 0, count = 0;
    int at (int k) const { const int i = head + k, n = (int) ring.size(); return i >= n ? i - n : i; }
};


// Square root of a periodic Hann window (before an FFT and again after the inverse: together a Hann window)
std::vector<float> sqrtHann (int n);
} // namespace fx
