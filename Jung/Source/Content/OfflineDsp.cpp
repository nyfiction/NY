#include "OfflineDsp.h"
#if defined (__APPLE__)
 #include <Accelerate/Accelerate.h>   // (the Mac: as the factory files were made)
#endif
#include <algorithm>
#include <cmath>
#include <limits>

namespace jung::offline
{
float gainFromDb (float db)
{
    return db > -100.0f ? std::pow (10.0f, db * 0.05f) : 0.0f;
}

//==============================================================================
// Sound

void Sound::reset (int channels, int frames)
{
    data.assign ((size_t) std::max (0, channels), std::vector<float> ((size_t) std::max (0, frames), 0.0f));
    length = std::max (0, frames);
}

void Sound::resize (int frames)
{
    for (auto& ch : data)
        ch.resize ((size_t) std::max (0, frames), 0.0f);
    length = std::max (0, frames);
}

void Sound::silence()
{
    for (auto& ch : data)
        std::fill (ch.begin(), ch.end(), 0.0f);
}

void Sound::silence (int ch, int start, int count)
{
    std::fill (write (ch) + start, write (ch) + start + count, 0.0f);
}

void Sound::gain (float g)
{
    if (g == 1.0f)
        return;
    for (auto& ch : data)
        if (! ch.empty())
        {
#if defined (__APPLE__)
            vDSP_vsmul (ch.data(), 1, &g, ch.data(), 1, (vDSP_Length) ch.size());
#else
            for (auto& v : ch) v *= g;
#endif
        }
}

void Sound::fade (int ch, int start, int count, float g0, float g1)
{
    const float step = (g1 - g0) / (float) count;
    float* d = write (ch) + start;
    while (--count >= 0)
    {
        *d++ *= g0;
        g0 += step;
    }
}

void Sound::mix (int ch, int at, const Sound& src, int srcCh, int srcStart, int count, float g)
{
    if (g == 0.0f || count <= 0)
        return;
    float* d = write (ch) + at;
    const float* s = src.read (srcCh) + srcStart;
#if defined (__APPLE__)
    if (g == 1.0f)
        vDSP_vadd (s, 1, d, 1, d, 1, (vDSP_Length) count);
    else
        vDSP_vsma (s, 1, &g, d, 1, d, 1, (vDSP_Length) count);
#else
    if (g == 1.0f)
        for (int i = 0; i < count; ++i) d[i] = s[i] + d[i];
    else
        for (int i = 0; i < count; ++i) d[i] = std::fma (s[i], g, d[i]);
#endif
}

void Sound::copy (int ch, int at, const Sound& src, int srcCh, int srcStart, int count)
{
    if (count > 0)
        std::copy (src.read (srcCh) + srcStart, src.read (srcCh) + srcStart + count, write (ch) + at);
}

float Sound::peak (int ch, int start, int count) const
{
    if (count <= 0)
        return 0.0f;
    const float* s = read (ch) + start;
    float lo = s[0], hi = s[0];
    for (int i = 1; i < count; ++i)
    {
        lo = std::min (lo, s[i]);
        hi = std::max (hi, s[i]);
    }
    return std::max (-lo, hi);
}

float Sound::rms (int ch, int start, int count) const
{
    if (count <= 0)
        return 0.0f;
    const float* s = read (ch) + start;
    double sum = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const float x = s[i];
        sum += x * x;
    }
    return (float) std::sqrt (sum / count);
}

//==============================================================================
// Biquad

namespace
{
    constexpr double piD = 3.141592653589793238462643383279502884;

    BiquadShape normalised (double b0, double b1, double b2, double a0, double a1, double a2)
    {
        const double inv = 1.0 / a0;
        return { (float) (b0 * inv), (float) (b1 * inv), (float) (b2 * inv), (float) (a1 * inv), (float) (a2 * inv) };
    }

    // The gain a shelf or peak is built from: never below -300 dB.
    float atLeastMinus300Db (float gain)
    {
        return std::max (gain, std::pow (10.0f, -300.0f * 0.05f));
    }
}

BiquadShape BiquadShape::lowPass (double rate, double hz, double q)
{
    const double n = 1.0 / std::tan (piD * hz / rate);
    const double n2 = n * n;
    const double c = 1.0 / (1.0 + 1.0 / q * n + n2);
    return normalised (c, c * 2.0, c, 1.0, c * 2.0 * (1.0 - n2), c * (1.0 - 1.0 / q * n + n2));
}

BiquadShape BiquadShape::highPass (double rate, double hz, double q)
{
    const double n = std::tan (piD * hz / rate);
    const double n2 = n * n;
    const double c = 1.0 / (1.0 + 1.0 / q * n + n2);
    return normalised (c, c * -2.0, c, 1.0, c * 2.0 * (n2 - 1.0), c * (1.0 - 1.0 / q * n + n2));
}

BiquadShape BiquadShape::peak (double rate, double hz, double q, float gain)
{
    const float a = std::sqrt (atLeastMinus300Db (gain));
    const double w = (2.0 * piD * std::max (hz, 2.0)) / rate;
    const double alpha = 0.5 * std::sin (w) / q;
    const double c2 = -2.0 * std::cos (w);
    const double alphaA = alpha * a, alphaOverA = alpha / a;
    return normalised (1.0 + alphaA, c2, 1.0 - alphaA, 1.0 + alphaOverA, c2, 1.0 - alphaOverA);
}

BiquadShape BiquadShape::highShelf (double rate, double hz, double q, float gain)
{
    const float a = std::sqrt (atLeastMinus300Db (gain));
    const double am1 = a - 1.0, ap1 = a + 1.0;
    const double w = (2.0 * piD * std::max (hz, 2.0)) / rate;
    const double cw = std::cos (w);
    const double beta = std::sin (w) * std::sqrt (a) / q;
    const double am1cw = am1 * cw;
    return normalised (a * (ap1 + am1cw + beta), a * -2.0 * (am1 + ap1 * cw), a * (ap1 + am1cw - beta),
                       ap1 - am1cw + beta, 2.0 * (am1 - ap1 * cw), ap1 - am1cw - beta);
}

void Biquad::process (float* samples, int count)
{
    const float b0 = shape.b0, b1 = shape.b1, b2 = shape.b2, a1 = shape.a1, a2 = shape.a2;
    float s1 = z1, s2 = z2;
    for (int i = 0; i < count; ++i)
    {
        const float in = samples[i];
        const float out = b0 * in + s1;
        samples[i] = out;
        s1 = b1 * in - a1 * out + s2;
        s2 = b2 * in - a2 * out;
    }
    // tiny leftovers are dropped between calls
    z1 = (s1 < -1.0e-8f || s1 > 1.0e-8f) ? s1 : 0.0f;
    z2 = (s2 < -1.0e-8f || s2 > 1.0e-8f) ? s2 : 0.0f;
}

//==============================================================================
// RoomReverb (Freeverb)

RoomReverb::RoomReverb (const Settings& s, double rate)
{
    static constexpr short combLengths[8] { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };   // at 44.1 kHz
    static constexpr short allpassLengths[4] { 556, 441, 341, 225 };
    constexpr int spread = 23;
    const int r = (int) rate;
    for (int i = 0; i < 8; ++i)
        for (int side = 0; side < 2; ++side)
            combs[side][i].buffer.assign ((size_t) ((r * (combLengths[i] + side * spread)) / 44100), 0.0f);
    for (int i = 0; i < 4; ++i)
        for (int side = 0; side < 2; ++side)
            allpasses[side][i].buffer.assign ((size_t) ((r * (allpassLengths[i] + side * spread)) / 44100), 0.0f);
    damp = s.damping * 0.4f;
    feedback = s.roomSize * 0.28f + 0.7f;
    dryGain = s.dry * 2.0f;
    const float wet = s.wet * 3.0f;
    wet1 = 0.5f * wet * (1.0f + s.width);
    wet2 = 0.5f * wet * (1.0f - s.width);
}

float RoomReverb::comb (Line& l, float input)
{
    const float output = l.buffer[(size_t) l.index];
    l.last = (output * (1.0f - damp)) + (l.last * damp);
    const float stored = input + (l.last * feedback);
    l.buffer[(size_t) l.index] = stored;
    l.index = (l.index + 1) % (int) l.buffer.size();
    return output;
}

float RoomReverb::allpass (Line& l, float input)
{
    const float buffered = l.buffer[(size_t) l.index];
    const float stored = input + (buffered * 0.5f);
    l.buffer[(size_t) l.index] = stored;
    l.index = (l.index + 1) % (int) l.buffer.size();
    return buffered - input;
}

void RoomReverb::process (float* left, float* right, int count)
{
    for (int i = 0; i < count; ++i)
    {
        const float input = (left[i] + right[i]) * inputGain;
        float outL = 0, outR = 0;
        for (int j = 0; j < 8; ++j)
        {
            outL += comb (combs[0][j], input);
            outR += comb (combs[1][j], input);
        }
        for (int j = 0; j < 4; ++j)
        {
            outL = allpass (allpasses[0][j], outL);
            outR = allpass (allpasses[1][j], outR);
        }
        left[i]  = outL * wet1 + outR * wet2 + left[i]  * dryGain;
        right[i] = outR * wet1 + outL * wet2 + right[i] * dryGain;
    }
}

//==============================================================================
// Lcg, textHash

int Lcg::next()
{
    state = (int64_t) ((((uint64_t) state) * 0x5deece66dULL + 11) & 0xffffffffffffULL);
    return (int) (state >> 16);
}

double Lcg::nextUnit()
{
    return (uint32_t) next() / (std::numeric_limits<uint32_t>::max() + 1.0);
}

float Lcg::nextUnitFloat()
{
    const float x = (float) (uint32_t) next() / ((float) std::numeric_limits<uint32_t>::max() + 1.0f);
    return std::min (x, 1.0f - std::numeric_limits<float>::epsilon());
}

int textHash (std::string_view s)
{
    uint32_t h = 0;
    for (size_t i = 0; i < s.size();)
    {
        const auto b = (unsigned char) s[i++];
        uint32_t c = b;
        const int extra = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : b >= 0xc0 ? 1 : 0;
        if (extra > 0)
        {
            c = b & (0x3fu >> extra);
            for (int k = 0; k < extra && i < s.size(); ++k)
                c = (c << 6) | ((unsigned char) s[i++] & 0x3f);
        }
        h = 31u * h + c;
    }
    return (int) h;
}
} // namespace jung::offline
