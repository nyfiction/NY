#include "Process.h"
#include <algorithm>
#include <vector>
#include "Loudness.h"
#include <cmath>

namespace wuv
{
namespace
{
bool inMask (int mask, int c) { return mask == -1 || ((mask >> c) & 1); }
}

std::string fadeCurveName (FadeCurve c)
{
    switch (c)
    {
        case FadeCurve::linear: return "Linear";
        case FadeCurve::fast:   return "Fast (logarithmic)";
        case FadeCurve::slow:   return "Slow (exponential)";
        case FadeCurve::sCurve: return "S-curve";
    }
    return {};
}

void applyGain (Buffer& b, int mask, float gainDb)
{
    const float g = fromDb (gainDb);
    for (int c = 0; c < b.numChannels(); ++c)
        if (inMask (mask, c))
            b.multiply (c, 0, b.numFrames(), g);
}

float fadeGain (FadeCurve curve, float x)
{
    x = std::clamp (x, 0.0f, 1.0f);
    switch (curve)
    {
        case FadeCurve::linear: return x;
        case FadeCurve::fast:   return std::sin (x * wuv::halfPiF);   // equal-power-like
        case FadeCurve::slow:   return x * x * x;
        case FadeCurve::sCurve: return 0.5f - 0.5f * std::cos (x * wuv::piF);
    }
    return x;
}

void applyFade (Buffer& b, int mask, bool fadeIn, FadeCurve curve)
{
    const int n = b.numFrames();
    if (n == 0) return;
    for (int c = 0; c < b.numChannels(); ++c)
    {
        if (! inMask (mask, c)) continue;
        float* p = b.writeChannel (c);
        for (int i = 0; i < n; ++i)
        {
            const float x = n == 1 ? (fadeIn ? 1.0f : 0.0f) : (float) i / (float) (n - 1);
            p[i] *= fadeGain (curve, fadeIn ? x : 1.0f - x);
        }
    }
}

void reverse (Buffer& b, int mask)
{
    for (int c = 0; c < b.numChannels(); ++c)
        if (inMask (mask, c))
            b.reverse (c, 0, b.numFrames());
}

void invert (Buffer& b, int mask)
{
    for (int c = 0; c < b.numChannels(); ++c)
        if (inMask (mask, c))
            b.multiply (c, 0, b.numFrames(), -1.0f);
}

void removeDcOffset (Buffer& b, int mask)
{
    const int n = b.numFrames();
    if (n == 0) return;
    for (int c = 0; c < b.numChannels(); ++c)
    {
        if (! inMask (mask, c)) continue;
        float* p = b.writeChannel (c);
        double sum = 0.0;
        for (int i = 0; i < n; ++i) sum += p[i];
        const float mean = (float) (sum / n);
        for (int i = 0; i < n; ++i) p[i] -= mean;
    }
}

float peakNormalizeGainDb (const Buffer& b, int mask, float targetDb)
{
    const auto l = measure (b, 0, b.numFrames(), mask);
    return l.peak > 0.0f ? targetDb - toDb (l.peak) : 0.0f;
}

float loudnessNormalizeGainDb (const Buffer& b, double sr, int mask, float targetLufs)
{
    const double lufs = integratedLufs (b, sr, 0, b.numFrames(), mask);
    return std::isfinite (lufs) ? (float) (targetLufs - lufs) : 0.0f;
}

float rmsNormalizeGainDb (const Buffer& b, int mask, float targetDb)
{
    const auto l = measure (b, 0, b.numFrames(), mask);
    return l.rms > 0.0f ? targetDb - toDb (l.rms) : 0.0f;
}

Buffer convertChannels (const Buffer& b, ChannelConversion conv)
{
    const int n = b.numFrames();
    switch (conv)
    {
        case ChannelConversion::toMono:   return conformChannels (b, 1);
        case ChannelConversion::toStereo: return conformChannels (b, 2);
        case ChannelConversion::swap:
        {
            Buffer out (b);
            if (b.numChannels() >= 2)
            {
                out.copyIn (0, 0, b, 1, 0, n);
                out.copyIn (1, 0, b, 0, 0, n);
            }
            return out;
        }
        case ChannelConversion::leftOnly:
        case ChannelConversion::rightOnly:
        {
            Buffer out (1, n);
            out.copyIn (0, 0, b, conv == ChannelConversion::leftOnly ? 0 : std::min (1, b.numChannels() - 1), 0, n);
            return out;
        }
    }
    return b;
}

void ditherInPlace (Buffer& b, int bits, Random& rng)
{
    if (bits >= 32) return;
    const float lsb = 1.0f / (float) (1 << (bits - 1));
    const float maxV = 1.0f - lsb;
    // (1.2.0) a channel the same as an earlier one (mono in a stereo file) stays the same: it takes that one's result
    std::vector<int> sameAs ((size_t) b.numChannels(), -1);
    for (int c = 1; c < b.numChannels(); ++c)
        for (int e = 0; e < c && sameAs[(size_t) c] < 0; ++e)
            if (sameAs[(size_t) e] < 0 && std::equal (b.readChannel (c), b.readChannel (c) + b.numFrames(), b.readChannel (e)))
                sameAs[(size_t) c] = e;
    for (int c = 0; c < b.numChannels(); ++c)
    {
        float* p = b.writeChannel (c);
        if (sameAs[(size_t) c] >= 0) { std::copy (b.readChannel (sameAs[(size_t) c]), b.readChannel (sameAs[(size_t) c]) + b.numFrames(), p); continue; }
        for (int i = 0; i < b.numFrames(); ++i)
        {
            const float d = (rng.nextFloat() - rng.nextFloat()) * lsb;   // TPDF, +-1 LSB
            const float q = std::round ((p[i] + d) / lsb) * lsb;
            p[i] = std::clamp (q, -1.0f, maxV);
        }
    }
}
} // namespace wuv
