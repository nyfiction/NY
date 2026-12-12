#include "EffectsCore/Analysis.h"
#include <algorithm>
#include <cmath>

namespace fx
{
// ------------------------------------------------------------------------------------------------ SampleTap
void SampleTap::prepare (int capacity)
{
    int n = 1;
    while (n < std::max (2, capacity)) n <<= 1;
    ring.assign ((size_t) n, 0.0f);
    mask = n - 1;
    writeCount.store (0, std::memory_order_release);
}

void SampleTap::clear() noexcept
{
    std::fill (ring.begin(), ring.end(), 0.0f);
    writeCount.store (0, std::memory_order_release);
}

void SampleTap::push (const float* left, const float* right, int frames) noexcept
{
    if (ring.empty() || frames <= 0) return;
    std::uint64_t at = writeCount.load (std::memory_order_relaxed);
    for (int i = 0; i < frames; ++i, ++at)
        ring[(size_t) (at & (std::uint64_t) mask)] = right != nullptr ? 0.5f * (left[i] + right[i]) : left[i];
    writeCount.store (at, std::memory_order_release);
}

int SampleTap::readLatest (float* out, int count) const noexcept
{
    if (ring.empty()) return 0;
    const std::uint64_t end = writeCount.load (std::memory_order_acquire);
    const int n = (int) std::min<std::uint64_t> ({ (std::uint64_t) count, end, (std::uint64_t) ring.size() });
    for (int i = 0; i < n; ++i)
        out[i] = ring[(size_t) ((end - (std::uint64_t) n + (std::uint64_t) i) & (std::uint64_t) mask)];
    return n;
}

// ------------------------------------------------------------------------------------------------ SpectrumAnalyzer
SpectrumAnalyzer::SpectrumAnalyzer (int fftOrder, int points, double lowHz, double highHz)
    : size (1 << fftOrder), fft (fftOrder)
{
    window.resize ((size_t) size);
    for (int i = 0; i < size; ++i) window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / size));
    data.resize ((size_t) (2 * size));
    binsDb.resize ((size_t) (size / 2 + 1));
    scratch.resize ((size_t) size);
    freqs.resize ((size_t) std::max (2, points));
    for (int k = 0; k < (int) freqs.size(); ++k)
        freqs[(size_t) k] = (float) (lowHz * std::pow (highHz / lowHz, (double) k / (double) (freqs.size() - 1)));
    shown.assign (freqs.size(), floorDb);
}

void SpectrumAnalyzer::reset()
{
    std::fill (shown.begin(), shown.end(), floorDb);
    lastWritten = 0;
}

bool SpectrumAnalyzer::update (const SampleTap& tap, double sampleRate, float seconds)
{
    const std::uint64_t now = tap.written();
    if (now == lastWritten)   // nothing new: the levels fall
    {
        for (auto& v : shown) v = std::max (floorDb, v - fall * seconds);
        return false;
    }
    lastWritten = now;
    std::fill (scratch.begin(), scratch.end(), 0.0f);
    const int got = tap.readLatest (scratch.data(), size);
    if (got < size)   // the start: what there is, at the end of the window
        std::rotate (scratch.begin(), scratch.begin() + got, scratch.end());
    analyse (scratch.data(), sampleRate, seconds);
    return true;
}

void SpectrumAnalyzer::analyse (const float* samples, double sampleRate, float seconds)
{
    for (int i = 0; i < size; ++i) data[(size_t) i] = samples[i] * window[(size_t) i];
    std::fill (data.begin() + size, data.end(), 0.0f);
    fft.forward (data.data());
    // a full-scale sine: |X| = N / 2, times the Hann window's average (0.5) -> N / 4
    const float scale = 4.0f / (float) size;
    for (int k = 0; k <= size / 2; ++k)
    {
        const float re = data[(size_t) (2 * k)], im = data[(size_t) (2 * k + 1)];
        const float mag = std::sqrt (re * re + im * im) * scale;
        binsDb[(size_t) k] = mag > 1.0e-6f ? 20.0f * std::log10 (mag) : floorDb;
    }
    const float binHz = (float) (sampleRate / size);
    const int points = (int) freqs.size();
    for (int p = 0; p < points; ++p)
    {
        // the band this point stands for: halfway (in log) to its neighbours
        const float f = freqs[(size_t) p];
        const float lo = p > 0 ? std::sqrt (f * freqs[(size_t) p - 1]) : f, hi = p + 1 < points ? std::sqrt (f * freqs[(size_t) p + 1]) : f;
        const int b0 = (int) std::ceil (lo / binHz), b1 = (int) std::floor (hi / binHz);
        float level;
        if (b1 >= b0 && b0 >= 0 && b1 <= size / 2)   // bins inside: the loudest
        {
            level = floorDb;
            for (int b = b0; b <= b1; ++b) level = std::max (level, binsDb[(size_t) b]);
        }
        else   // between two bins (low frequencies): interpolated
        {
            const float pos = std::clamp (f / binHz, 0.0f, (float) (size / 2) - 1.001f);
            const int b = (int) pos;
            const float t = pos - (float) b;
            level = binsDb[(size_t) b] + (binsDb[(size_t) b + 1] - binsDb[(size_t) b]) * t;
        }
        if (f > (float) (sampleRate * 0.5)) level = floorDb;
        level += tilt * std::log2 (f / 1000.0f);
        auto& v = shown[(size_t) p];
        v = level >= v ? level : std::max (level, v - fall * seconds);
        v = std::max (floorDb, v);
    }
}

// ------------------------------------------------------------------------------------------------ PeakMeter
void PeakMeter::update (float peak, float seconds)
{
    const float db = peak > 1.0e-6f ? 20.0f * std::log10 (peak) : -120.0f;
    level = db >= level ? db : std::max (db, level - fall * seconds);
    if (db >= held) { held = db; holdLeft = hold; }
    else if ((holdLeft -= seconds) <= 0.0f) held = std::max (level, held - fall * seconds);
    if (peak > 1.0f) clipHeld = 2.0f;
    else clipHeld = std::max (0.0f, clipHeld - seconds);
}
// ------------------------------------------------------------------------------------------------ LoudnessMeter
// K-weighting (ITU-R BS.1770): a high shelf (+4 dB above ~1.7 kHz, the head's effect) and a high-pass (~38 Hz, the RLB
// curve), designed for any rate from their analog parameters; 400 ms and 3 s windows made of 100 ms blocks; LUFS =
// -0.691 + 10 log10 (the channels' summed mean square). True peak: each sample and 3 points between it and the next,
// by a 16-tap windowed-sinc interpolation (4x).
double LoudnessMeter::Biquad2::run (double x)
{
    const double y = b0 * x + s1;
    s1 = b1 * x - a1 * y + s2;
    s2 = b2 * x - a2 * y;
    return y;
}

namespace
{
std::array<std::array<float, 16>, 3> truePeakKernels()
{
    std::array<std::array<float, 16>, 3> k {};
    for (int f = 1; f < 4; ++f)
        for (int t = 0; t < 16; ++t)
        {
            const double d = (double) (t - 7) - f / 4.0;   // from the point to tap t (taps n-7 .. n+8)
            const double w = 0.42 + 0.5 * std::cos (pi * d / 8.0) + 0.08 * std::cos (2.0 * pi * d / 8.0);
            k[(size_t) f - 1][(size_t) t] = (float) (std::sin (pi * d) / (pi * d) * w);
        }
    return k;
}
}

void LoudnessMeter::prepare (double rate, int channels)
{
    chans.assign ((size_t) std::max (1, channels), {});
    const double kShelf = std::tan (pi * 1681.974450955533 / rate), qShelf = 0.7071752369554196;
    const double vh = std::pow (10.0, 3.999843853973347 / 20.0), vb = std::pow (vh, 0.4996667741545416);
    const double aS = 1.0 + kShelf / qShelf + kShelf * kShelf;
    const double kHp = std::tan (pi * 38.13547087602444 / rate), qHp = 0.5003270373238773;
    const double aH = 1.0 + kHp / qHp + kHp * kHp;
    for (auto& c : chans)
    {
        c.shelf = { (vh + vb * kShelf / qShelf + kShelf * kShelf) / aS, 2.0 * (kShelf * kShelf - vh) / aS,
                    (vh - vb * kShelf / qShelf + kShelf * kShelf) / aS, 2.0 * (kShelf * kShelf - 1.0) / aS,
                    (1.0 - kShelf / qShelf + kShelf * kShelf) / aS };
        c.highPass = { 1.0, -2.0, 1.0, 2.0 * (kHp * kHp - 1.0) / aH, (1.0 - kHp / qHp + kHp * kHp) / aH };
    }
    blockLength = std::max (1, (int) std::lround (rate * 0.1));
    blocks.assign (30, 0.0);
    reset();
}

void LoudnessMeter::reset() noexcept
{
    for (auto& c : chans) { c.shelf.s1 = c.shelf.s2 = c.highPass.s1 = c.highPass.s2 = 0; c.history.fill (0.0f); }
    std::fill (blocks.begin(), blocks.end(), 0.0);
    inBlock = newest = filled = at = 0;
    blockSum = 0.0;
    momentary = silent;
    shortTerm = silent;
    truePeak = 0.0f;
}

void LoudnessMeter::process (const Buffer& b) noexcept
{
    static const auto kernels = truePeakKernels();
    const int ch = std::min (b.numChannels(), (int) chans.size());
    float peak = 0.0f;
    for (int i = 0; i < b.numFrames(); ++i)
    {
        double power = 0.0;
        for (int c = 0; c < ch; ++c)
        {
            auto& st = chans[(size_t) c];
            const float x = b.sampleAt (c, i);
            const double k = st.highPass.run (st.shelf.run (x));
            power += k * k;
            // true peak: the sample 8 back, and the points between it and the next
            st.history[(size_t) (at & 15)] = x;
            auto tap = [&] (int t) { return st.history[(size_t) ((at - 15 + t) & 15)]; };
            float p = std::abs (tap (7));
            for (const auto& kern : kernels)
            {
                float v = 0.0f;
                for (int t = 0; t < 16; ++t) v += kern[(size_t) t] * tap (t);
                p = std::max (p, std::abs (v));
            }
            peak = std::max (peak, p);
        }
        ++at;
        blockSum += power;
        if (++inBlock == blockLength)
        {
            newest = (newest + 1) % 30;
            blocks[(size_t) newest] = blockSum / blockLength;
            filled = std::min (30, filled + 1);
            blockSum = 0.0;
            inBlock = 0;
            auto lufs = [this] (int count)
            {
                double sum = 0.0;
                for (int k = 0; k < count; ++k) sum += blocks[(size_t) ((newest - k + 30) % 30)];
                const double mean = sum / count;
                return mean > 1.0e-12 ? (float) (-0.691 + 10.0 * std::log10 (mean)) : silent;
            };
            momentary.store (lufs (std::min (4, filled)), std::memory_order_relaxed);
            shortTerm.store (lufs (filled), std::memory_order_relaxed);
        }
    }
    for (float old = truePeak.load(); peak > old && ! truePeak.compare_exchange_weak (old, peak);) {}
}

// ------------------------------------------------------------------------------------------------ CorrelationMeter
// The smoothed (300 ms) products of left and right: correlation = <LR> / sqrt (<LL> <RR>)
void CorrelationMeter::prepare (double rate)
{
    pole = std::exp (-1.0 / (0.3 * rate));
    reset();
}

void CorrelationMeter::reset() noexcept
{
    lr = ll = rr = 0.0;
    value = 1.0f;
}

void CorrelationMeter::process (const Buffer& b) noexcept
{
    stereo.store (b.numChannels() >= 2, std::memory_order_relaxed);
    if (b.numChannels() < 2) { value = 1.0f; return; }
    const double k = 1.0 - pole;
    for (int i = 0; i < b.numFrames(); ++i)
    {
        const double l = b.sampleAt (0, i), r = b.sampleAt (1, i);
        lr += (l * r - lr) * k;
        ll += (l * l - ll) * k;
        rr += (r * r - rr) * k;
    }
    const double d = std::sqrt (ll * rr);
    value.store (d > 1.0e-12 ? (float) std::clamp (lr / d, -1.0, 1.0) : 1.0f, std::memory_order_relaxed);
}

// ------------------------------------------------------------------------------------------------ harmonicsOf
// 64 samples of one cycle through the curve, then the 1st, 2nd and 3rd bins of their DFT
void harmonicsOf (const std::function<float (float)>& curve, float amplitude, float& secondDb, float& thirdDb)
{
    constexpr int n = 64;
    double re[4] {}, im[4] {};
    double mean = 0.0;
    std::array<double, n> y {};
    for (int i = 0; i < n; ++i) { y[(size_t) i] = curve (amplitude * (float) std::sin (2.0 * pi * i / n)); mean += y[(size_t) i]; }
    mean /= n;
    for (int h = 1; h <= 3; ++h)
        for (int i = 0; i < n; ++i)
        {
            re[h] += (y[(size_t) i] - mean) * std::cos (2.0 * pi * h * i / n);
            im[h] += (y[(size_t) i] - mean) * std::sin (2.0 * pi * h * i / n);
        }
    auto mag = [&] (int h) { return std::sqrt (re[h] * re[h] + im[h] * im[h]); };
    const double f = mag (1);
    auto rel = [&] (double m) { return f > 1.0e-12 && m > f * 1.0e-6 ? (float) (20.0 * std::log10 (m / f)) : -120.0f; };
    secondDb = rel (mag (2));
    thirdDb = rel (mag (3));
}
} // namespace fx
