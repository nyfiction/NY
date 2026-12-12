#include "Analysis.h"
#include "Text.h"
#include <EffectsCore/Dsp.h>

namespace wuv
{
namespace
{
double lufsOf (double meanSquare) { return meanSquare > 0.0 ? -0.691 + 10.0 * std::log10 (meanSquare) : -INFINITY; }

// 4x oversampling by windowed sinc (Hann, 12 taps each side): the value at n + phase/4
float interpolateAt (const float* p, std::int64_t n, std::int64_t length, int phase)
{
    constexpr int half = 12;
    const double frac = phase / 4.0;
    double sum = 0.0;
    for (int k = -half + 1; k <= half; ++k)
    {
        const std::int64_t i = n + k;
        if (i < 0 || i >= length) continue;
        const double t = (double) k - frac;
        const double sinc = std::abs (t) < 1e-9 ? 1.0 : std::sin (wuv::pi * t) / (wuv::pi * t);
        const double w = 0.5 + 0.5 * std::cos (wuv::pi * t / (half + 1));
        sum += p[i] * sinc * w;
    }
    return (float) sum;
}
} // namespace

float truePeakDb (const Buffer& b, std::int64_t start, std::int64_t length, int mask)
{
    start = std::clamp<std::int64_t> (start, 0, b.numFrames());
    length = std::clamp<std::int64_t> (length, 0, b.numFrames() - start);
    float peak = 0.0f;
    for (int c = 0; c < b.numChannels(); ++c)
        if (mask == -1 || ((mask >> c) & 1)) peak = std::max (peak, b.peak (c, (int) start, (int) length));
    if (peak <= 0.0f) return -INFINITY;
    // between-sample peaks are at most a few dB over the samples: only look near samples within 6 dB of the peak
    const float near = peak * 0.5f;
    float tp = peak;
    for (int c = 0; c < b.numChannels(); ++c)
    {
        if (mask != -1 && ! ((mask >> c) & 1)) continue;
        const float* p = b.readChannel (c, (int) start);
        for (std::int64_t n = 0; n < length; ++n)
        {
            if (std::abs (p[n]) < near && (n + 1 >= length || std::abs (p[n + 1]) < near)) continue;
            for (int phase = 1; phase < 4; ++phase) tp = std::max (tp, std::abs (interpolateAt (p, n, length, phase)));
        }
    }
    return toDb (tp);
}

LoudnessReport loudnessReport (const Buffer& b, double rate, std::int64_t start, std::int64_t length, int mask)
{
    LoudnessReport r;
    start = std::clamp<std::int64_t> (start, 0, b.numFrames());
    length = std::clamp<std::int64_t> (length, 0, b.numFrames() - start);
    r.seconds = (double) length / rate;
    const auto lv = measure (b, start, length, mask);
    r.samplePeakDb = toDb (lv.peak);
    r.rmsDb = toDb (lv.rms);
    r.truePeakDb = truePeakDb (b, start, length, mask);
    r.integrated = integratedLufs (b, rate, start, length, mask);
    for (int c = 0; c < b.numChannels(); ++c)
    {
        if (mask != -1 && ! ((mask >> c) & 1)) continue;
        const float* p = b.readChannel (c, (int) start);
        for (std::int64_t i = 0; i < length; ++i) if (std::abs (p[i]) >= 0.9999f) ++r.clippedSamples;
    }
    // K-weighted energy per 100 ms, summed over the channels
    const int hop = (int) std::llround (0.1 * rate);
    const std::int64_t hops = hop > 0 ? length / hop : 0;
    if (hops < 4) return r;
    std::vector<double> e ((size_t) hops, 0.0);
    for (int c = 0; c < b.numChannels(); ++c)
    {
        if (mask != -1 && ! ((mask >> c) & 1)) continue;
        KWeighting k;
        k.prepare (rate);
        const float* p = b.readChannel (c, (int) start);
        for (std::int64_t h = 0; h < hops; ++h)
        {
            double s = 0.0;
            for (int i = 0; i < hop; ++i) { const double v = k.process (p[h * hop + i]); s += v * v; }
            e[(size_t) h] += s / hop;
        }
    }
    auto windowMean = [&] (std::int64_t end, int n) { double s = 0.0; for (int i = 0; i < n; ++i) s += e[(size_t) (end - i)]; return s / n; };
    for (std::int64_t h = 3; h < hops; ++h) r.momentaryMax = std::max (r.momentaryMax, lufsOf (windowMean (h, 4)));
    std::vector<double> shortTerm;   // every 100 ms once 3 s are in
    for (std::int64_t h = 29; h < hops; ++h) shortTerm.push_back (windowMean (h, 30));
    for (double v : shortTerm) r.shortTermMax = std::max (r.shortTermMax, lufsOf (v));
    // the curve: short-term loudness every 0.5 s (shorter files: what there is)
    for (std::int64_t h = 0; h < hops; h += 5)
    {
        const int n = (int) std::min<std::int64_t> (30, h + 1);
        r.shortTermCurve.push_back ((float) lufsOf (windowMean (h, n)));
    }
    // loudness range (EBU Tech 3342): short-term values gated at -70 LUFS, then 20 LU under their mean; the spread
    // between the 10th and 95th percentile
    std::vector<double> gated;
    for (double v : shortTerm) if (lufsOf (v) > -70.0) gated.push_back (v);
    if (gated.size() >= 2)
    {
        double mean = 0.0;
        for (double v : gated) mean += v;
        const double relGate = lufsOf (mean / (double) gated.size()) - 20.0;
        std::vector<double> l;
        for (double v : gated) if (lufsOf (v) > relGate) l.push_back (lufsOf (v));
        if (l.size() >= 2)
        {
            std::sort (l.begin(), l.end());
            auto pct = [&] (double q) { return l[(size_t) std::llround (q * (double) (l.size() - 1))]; };
            r.range = pct (0.95) - pct (0.10);
        }
    }
    return r;
}

const std::vector<LoudnessTarget>& loudnessTargets()
{
    static const std::vector<LoudnessTarget> t {
        { "Spotify, YouTube, Tidal", -14.0, 1.0, -1.0f },
        { "Apple Music", -16.0, 1.0, -1.0f },
        { "Podcast (stereo)", -16.0, 1.0, -1.0f },
        { "Podcast (mono)", -19.0, 1.0, -1.0f },
        { "Broadcast (EBU R128)", -23.0, 0.5, -1.0f },
        { "Audiobook (ACX): RMS", -20.5, 2.5, -3.0f, true } };
    return t;
}

std::vector<float> averageSpectrum (const Buffer& b, double, std::int64_t start, std::int64_t length, int mask, int fftOrder, int maxFrames)
{
    const int n = 1 << fftOrder, bins = n / 2 + 1;
    std::vector<double> power ((size_t) bins, 0.0);
    start = std::clamp<std::int64_t> (start, 0, b.numFrames());
    length = std::clamp<std::int64_t> (length, 0, b.numFrames() - start);
    std::vector<float> out ((size_t) bins, -200.0f);
    if (length <= 0) return out;
    fx::RealFFT fft (fftOrder);
    std::vector<float> window ((size_t) n), data ((size_t) n * 2);
    double windowSum = 0.0;
    for (int i = 0; i < n; ++i) { window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * wuv::piF * (float) i / (float) n); windowSum += window[(size_t) i]; }
    const std::int64_t frames = std::max<std::int64_t> (1, (length - n) / (n / 2) + 1);
    const std::int64_t step = std::max<std::int64_t> (1, frames / maxFrames);
    int used = 0;
    for (std::int64_t f = 0; f < frames; f += step)
        for (int c = 0; c < b.numChannels(); ++c)
        {
            if (mask != -1 && ! ((mask >> c) & 1)) continue;
            const std::int64_t at = start + f * (n / 2);
            std::fill (data.begin(), data.end(), 0.0f);
            const float* p = b.readChannel (c);
            for (int i = 0; i < n; ++i)
            {
                const std::int64_t s = at + i;
                data[(size_t) i] = s < start + length ? p[s] * window[(size_t) i] : 0.0f;
            }
            fft.forward (data.data());
            for (int k = 0; k < bins; ++k)
            {
                const double re = data[(size_t) (2 * k)], im = data[(size_t) (2 * k + 1)];
                power[(size_t) k] += re * re + im * im;
            }
            ++used;
        }
    if (used == 0) return out;
    const double norm = 2.0 / windowSum;   // a full-scale sine's bin reads 1.0 (0 dB)
    for (int k = 0; k < bins; ++k)
    {
        const double mag = std::sqrt (power[(size_t) k] / used) * norm;
        out[(size_t) k] = mag > 1e-10 ? (float) (20.0 * std::log10 (mag)) : -200.0f;
    }
    return out;
}

std::string noteName (double hz)
{
    if (hz <= 0.0) return {};
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
    const int nearest = (int) std::lround (midi);
    const int cents = (int) std::lround ((midi - nearest) * 100.0);
    const int octave = nearest / 12 - 1;
    return std::string (names[((nearest % 12) + 12) % 12]) + std::to_string (octave)
           + (cents == 0 ? std::string() : (cents > 0 ? " +" : " ") + std::to_string (cents) + " cents");
}
} // namespace wuv
