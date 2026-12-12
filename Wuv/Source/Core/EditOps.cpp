#include "EditOps.h"
#include <cassert>
#include <cmath>

namespace wuv
{
Buffer copyRange (const Buffer& src, std::int64_t start, std::int64_t length)
{
    start = std::clamp<std::int64_t> (start, 0, src.numFrames());
    length = std::clamp<std::int64_t> (length, 0, src.numFrames() - start);
    Buffer out (src.numChannels(), (int) length);
    for (int c = 0; c < src.numChannels(); ++c)
        out.copyIn (c, 0, src, c, (int) start, (int) length);
    return out;
}

void splice (Buffer& buf, std::int64_t start, std::int64_t removeLength, const Buffer& insert)
{
    assert (insert.numChannels() == buf.numChannels() || insert.numFrames() == 0);
    const std::int64_t n = buf.numFrames();
    start = std::clamp<std::int64_t> (start, 0, n);
    removeLength = std::clamp<std::int64_t> (removeLength, 0, n - start);
    const std::int64_t ins = insert.numFrames();
    const int channels = buf.numChannels();
    if (ins == removeLength)   // same size: in place
    {
        for (int c = 0; c < channels; ++c)
            buf.copyIn (c, (int) start, insert, c, 0, (int) ins);
        return;
    }
    const std::int64_t newLength = n - removeLength + ins;
    Buffer out (channels, (int) newLength);
    for (int c = 0; c < channels; ++c)
    {
        if (start > 0)
            out.copyIn (c, 0, buf, c, 0, (int) start);
        if (ins > 0)
            out.copyIn (c, (int) start, insert, c, 0, (int) ins);
        const std::int64_t tail = n - start - removeLength;
        if (tail > 0)
            out.copyIn (c, (int) (start + ins), buf, c, (int) (start + removeLength), (int) tail);
    }
    buf = std::move (out);
}

Buffer conformChannels (const Buffer& src, int targetChannels)
{
    const int have = src.numChannels();
    if (have == targetChannels || src.numFrames() == 0)
    {
        Buffer out (targetChannels, src.numFrames());
        for (int c = 0; c < targetChannels && have > 0; ++c)
            out.copyIn (c, 0, src, std::min (c, have - 1), 0, src.numFrames());
        if (have == 0) out.clear();
        return out;
    }
    Buffer out (targetChannels, src.numFrames());
    if (have == 1)
    {
        for (int c = 0; c < targetChannels; ++c)
            out.copyIn (c, 0, src, 0, 0, src.numFrames());
    }
    else if (targetChannels == 1)
    {
        out.clear();
        for (int c = 0; c < have; ++c)
            out.addIn (0, 0, src, c, 0, src.numFrames(), 1.0f / (float) have);
    }
    else if (targetChannels < have)
    {
        for (int c = 0; c < targetChannels; ++c)
            out.copyIn (c, 0, src, c, 0, src.numFrames());
    }
    else   // more channels than we have (e.g. 2 -> 4): copy, the extra ones silent
    {
        out.clear();
        for (int c = 0; c < have; ++c)
            out.copyIn (c, 0, src, c, 0, src.numFrames());
    }
    return out;
}

Buffer silence (int channels, std::int64_t length)
{
    Buffer out (channels, (int) std::max<std::int64_t> (0, length));
    out.clear();
    return out;
}

std::int64_t nearestZeroCrossing (const Buffer& buf, std::int64_t pos, int channelMask, std::int64_t maxDistance)
{
    const std::int64_t n = buf.numFrames();
    if (n < 2)
        return std::clamp<std::int64_t> (pos, 0, n);
    auto level = [&] (std::int64_t i)
    {
        float s = 0.0f;
        for (int c = 0; c < buf.numChannels(); ++c)
            if ((channelMask >> c) & 1)
                s += buf.sampleAt (c, (int) i);
        return s;
    };
    auto crossesAt = [&] (std::int64_t i)   // between i-1 and i: the sample nearer zero is the cut point
    {
        if (i <= 0 || i >= n) return false;
        const float a = level (i - 1), b = level (i);
        return a == 0.0f || b == 0.0f || (a < 0.0f) != (b < 0.0f);
    };
    if (pos <= 0 || pos >= n)
        return std::clamp<std::int64_t> (pos, 0, n);
    for (std::int64_t d = 0; d <= maxDistance; ++d)
    {
        for (std::int64_t i : { pos - d, pos + d })
            if (crossesAt (i))
                return std::abs (level (i - 1)) < std::abs (level (i)) ? i - 1 : i;
    }
    return pos;
}

namespace
{
// A windowed-sinc table: taps per side, phases per sample; read with linear interpolation between phases
struct SincTable
{
    static constexpr int halfTaps = 32;
    static constexpr int phases = 512;
    std::vector<float> table;   // (phases + 1) x (2 * halfTaps)
    double cutoff;

    explicit SincTable (double cutoffIn) : cutoff (cutoffIn)
    {
        table.resize ((size_t) (phases + 1) * 2 * halfTaps);
        const double beta = 8.6;
        const double i0b = bessel0 (beta);
        for (int p = 0; p <= phases; ++p)
        {
            const double frac = (double) p / phases;
            for (int k = 0; k < 2 * halfTaps; ++k)
            {
                // tap k sits at offset (k - halfTaps + 1) - frac from the output point
                const double x = (double) (k - halfTaps + 1) - frac;
                const double sincArg = wuv::pi * x * cutoff;
                const double sinc = std::abs (x) < 1e-12 ? 1.0 : std::sin (sincArg) / sincArg;
                const double r = x / (double) halfTaps;
                const double w = std::abs (r) >= 1.0 ? 0.0 : bessel0 (beta * std::sqrt (1.0 - r * r)) / i0b;
                table[(size_t) p * 2 * halfTaps + (size_t) k] = (float) (cutoff * sinc * w);
            }
        }
    }
    static double bessel0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < 1e-12 * sum) break;
        }
        return sum;
    }
};
} // namespace

Buffer resample (const Buffer& src, double fromRate, double toRate)
{
    const std::int64_t n = src.numFrames();
    if (fromRate <= 0.0 || toRate <= 0.0 || std::abs (fromRate - toRate) < 1e-9 || n == 0)
        return copyRange (src, 0, n);
    const double step = fromRate / toRate;   // input samples per output sample
    const std::int64_t outLength = (std::int64_t) std::llround ((double) n * toRate / fromRate);
    const SincTable sinc (std::min (1.0, toRate / fromRate) * 0.97);
    constexpr int H = SincTable::halfTaps;
    Buffer out (src.numChannels(), (int) outLength);
    for (int c = 0; c < src.numChannels(); ++c)
    {
        const float* in = src.readChannel (c);
        float* o = out.writeChannel (c);
        for (std::int64_t i = 0; i < outLength; ++i)
        {
            const double t = (double) i * step;
            const std::int64_t base = (std::int64_t) std::floor (t);
            const double frac = t - (double) base;
            const double phasePos = frac * SincTable::phases;
            const int p0 = std::min ((int) phasePos, SincTable::phases - 1);
            const float pf = (float) (phasePos - p0);
            const float* row0 = sinc.table.data() + (size_t) p0 * 2 * H;
            const float* row1 = row0 + 2 * H;
            float acc = 0.0f;
            for (int k = 0; k < 2 * H; ++k)
            {
                const std::int64_t idx = base + (k - H + 1);
                if (idx < 0 || idx >= n) continue;
                const float w = row0[k] + pf * (row1[k] - row0[k]);
                acc += in[idx] * w;
            }
            o[i] = acc;
        }
    }
    return out;
}
} // namespace wuv
