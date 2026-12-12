#include "Loudness.h"
#include <cmath>

namespace wuv
{
void KWeighting::prepare (double sr)
{
    // Coefficients for any rate, as libebur128 derives them (they equal BS.1770's table at 48 kHz)
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (wuv::pi * f0 / sr);
        const double Vh = std::pow (10.0, G / 20.0);
        const double Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        b0 = (Vh + Vb * K / Q + K * K) / a0;
        b1 = 2.0 * (K * K - Vh) / a0;
        b2 = (Vh - Vb * K / Q + K * K) / a0;
        a1 = 2.0 * (K * K - 1.0) / a0;
        a2 = (1.0 - K / Q + K * K) / a0;
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (wuv::pi * f0 / sr);
        c0 = 1.0; c1 = -2.0; c2 = 1.0;
        d1 = 2.0 * (K * K - 1.0) / (1.0 + K / Q + K * K);
        d2 = (1.0 - K / Q + K * K) / (1.0 + K / Q + K * K);
    }
    reset();
}

float KWeighting::process (float xIn)
{
    // transposed direct form II, twice
    const double x = xIn;
    const double y = b0 * x + z1a;
    z1a = b1 * x - a1 * y + z2a;
    z2a = b2 * x - a2 * y;
    const double w = c0 * y + z1b;
    z1b = c1 * y - d1 * w + z2b;
    z2b = c2 * y - d2 * w;
    return (float) w;
}

double integratedLufs (const Buffer& buf, double sr, std::int64_t start, std::int64_t length, int mask)
{
    start = std::clamp<std::int64_t> (start, 0, buf.numFrames());
    length = std::clamp<std::int64_t> (length, 0, buf.numFrames() - start);
    const int block = (int) std::llround (0.4 * sr), hop = (int) std::llround (0.1 * sr);
    if (length < block || hop <= 0)
    {
        // shorter than one 400 ms block: the mean square of the whole, ungated
        double sum = 0.0;
        for (int c = 0; c < buf.numChannels(); ++c)
        {
            if (mask != -1 && ! ((mask >> c) & 1)) continue;
            KWeighting k; k.prepare (sr);
            const float* p = buf.readChannel (c, (int) start);
            double s = 0.0;
            for (std::int64_t i = 0; i < length; ++i) { const double v = k.process (p[i]); s += v * v; }
            sum += length > 0 ? s / (double) length : 0.0;
        }
        return sum > 0.0 ? -0.691 + 10.0 * std::log10 (sum) : -std::numeric_limits<double>::infinity();
    }
    // per-100 ms sums of K-weighted squares, summed over channels
    const std::int64_t hops = length / hop;
    std::vector<double> hopEnergy ((size_t) hops, 0.0);
    for (int c = 0; c < buf.numChannels(); ++c)
    {
        if (mask != -1 && ! ((mask >> c) & 1)) continue;
        KWeighting k; k.prepare (sr);
        const float* p = buf.readChannel (c, (int) start);
        for (std::int64_t h = 0; h < hops; ++h)
        {
            double s = 0.0;
            for (int i = 0; i < hop; ++i) { const double v = k.process (p[h * hop + i]); s += v * v; }
            hopEnergy[(size_t) h] += s;
        }
    }
    // 400 ms blocks (4 hops), 75 % overlap
    std::vector<double> blocks;
    for (std::int64_t h = 0; h + 4 <= hops; ++h)
        blocks.push_back ((hopEnergy[(size_t) h] + hopEnergy[(size_t) h + 1] + hopEnergy[(size_t) h + 2] + hopEnergy[(size_t) h + 3]) / (4.0 * hop));
    auto lufsOf = [] (double ms) { return -0.691 + 10.0 * std::log10 (ms); };
    double sum = 0.0; int count = 0;
    for (double b : blocks) if (b > 0.0 && lufsOf (b) > -70.0) { sum += b; ++count; }
    if (count == 0) return -std::numeric_limits<double>::infinity();
    const double relGate = lufsOf (sum / count) - 10.0;
    sum = 0.0; count = 0;
    for (double b : blocks) if (b > 0.0 && lufsOf (b) > -70.0 && lufsOf (b) > relGate) { sum += b; ++count; }
    return count > 0 ? lufsOf (sum / count) : -std::numeric_limits<double>::infinity();
}

Levels measure (const Buffer& buf, std::int64_t start, std::int64_t length, int mask)
{
    start = std::clamp<std::int64_t> (start, 0, buf.numFrames());
    length = std::clamp<std::int64_t> (length, 0, buf.numFrames() - start);
    Levels l;
    double sum = 0.0; std::int64_t count = 0;
    for (int c = 0; c < buf.numChannels(); ++c)
    {
        if (mask != -1 && ! ((mask >> c) & 1)) continue;
        const float* p = buf.readChannel (c, (int) start);
        for (std::int64_t i = 0; i < length; ++i)
        {
            l.peak = std::max (l.peak, std::abs (p[i]));
            sum += (double) p[i] * p[i];
        }
        count += length;
    }
    l.rms = count > 0 ? (float) std::sqrt (sum / (double) count) : 0.0f;
    return l;
}

AcxReport acxCheck (const Buffer& b, double rate)
{
    AcxReport r;
    const auto n = (std::int64_t) b.numFrames();
    if (n == 0) return r;
    const auto whole = measure (b, 0, n, -1);
    r.rmsDb = toDb (whole.rms);
    r.peakDb = toDb (whole.peak);
    // the quietest half second (in quarter-second steps)
    const auto w = (std::int64_t) (0.5 * rate), step = std::max<std::int64_t> (1, w / 2);
    float quietest = whole.rms;
    for (std::int64_t s = 0; s + w <= n; s += step) quietest = std::min (quietest, measure (b, s, w, -1).rms);
    r.noiseFloorDb = quietest > 0.0f ? toDb (quietest) : -200.0f;
    r.digitalSilence = r.noiseFloorDb < -90.0f;
    r.rmsOk = r.rmsDb >= -23.0f && r.rmsDb <= -18.0f;
    r.peakOk = r.peakDb <= -3.0f;
    r.noiseOk = r.noiseFloorDb <= -60.0f;
    return r;
}
} // namespace wuv
