#include "Generate.h"
#include "Text.h"

namespace wuv
{
std::vector<std::string> waveformNames()
{
    return { "Sine tone", "Square tone", "Sawtooth tone", "Triangle tone", "White noise", "Pink noise", "Brown noise", "Sweep (low to high)" };
}

Buffer generate (const GenerateOptions& o, double rate, int channels)
{
    const std::int64_t n = std::max<std::int64_t> (1, (std::int64_t) std::llround (o.seconds * rate));
    Buffer out (std::max (1, channels), (int) n);
    const float level = std::pow (10.0f, o.levelDb / 20.0f);
    const double twoPi = (2.0 * wuv::pi);
    Random random ((std::uint64_t) o.seed);
    std::vector<float> mono ((size_t) n);
    if (o.type == Waveform::whiteNoise || o.type == Waveform::pinkNoise || o.type == Waveform::brownNoise)
    {
        // pink: Paul Kellet's filter; brown: integrated white, kept from wandering off
        double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, brown = 0;
        for (std::int64_t i = 0; i < n; ++i)
        {
            const double w = random.nextDouble() * 2.0 - 1.0;
            double v = w;
            if (o.type == Waveform::pinkNoise)
            {
                b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.96900 * b2 + w * 0.1538520;
                b3 = 0.86650 * b3 + w * 0.3104856; b4 = 0.55000 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.0168980;
                v = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
                b6 = w * 0.115926;
            }
            else if (o.type == Waveform::brownNoise)
            {
                brown = (brown + 0.02 * w) * 0.998;
                v = brown;
            }
            mono[(size_t) i] = (float) v;
        }
        // noise: the level is its RMS
        double sum = 0.0;
        for (float v : mono) sum += (double) v * v;
        const float rms = (float) std::sqrt (sum / (double) n);
        if (rms > 0.0f) for (auto& v : mono) v *= level / rms;
    }
    else
    {
        double phase = 0.0;
        for (std::int64_t i = 0; i < n; ++i)
        {
            double f = o.frequency;
            if (o.type == Waveform::sweep)   // exponential: the same time per octave
                f = o.frequency * std::pow (std::max (o.toFrequency, 1.0) / std::max (o.frequency, 1.0), (double) i / (double) n);
            const double t = phase / twoPi;   // 0..1
            double v = 0.0;
            switch (o.type)
            {
                case Waveform::square:   v = t < 0.5 ? 1.0 : -1.0; break;
                case Waveform::sawtooth: v = 2.0 * t - 1.0; break;
                case Waveform::triangle: v = t < 0.5 ? 4.0 * t - 1.0 : 3.0 - 4.0 * t; break;
                default:                 v = std::sin (phase); break;
            }
            mono[(size_t) i] = (float) (v * level);
            phase += twoPi * std::min (f, rate * 0.49) / rate;
            if (phase >= twoPi) phase -= twoPi;
        }
    }
    // 5 ms fades at both ends
    const std::int64_t fade = std::min<std::int64_t> (n / 2, (std::int64_t) (0.005 * rate));
    for (std::int64_t i = 0; i < fade; ++i)
    {
        const float g = (float) i / (float) fade;
        mono[(size_t) i] *= g;
        mono[(size_t) (n - 1 - i)] *= g;
    }
    for (int c = 0; c < out.numChannels(); ++c) out.copyIn (c, 0, mono.data(), (int) n);
    return out;
}

void mixInto (Buffer& dest, std::int64_t at, const Buffer& clip, float clipGainDb, float destGainDb)
{
    const float cg = std::pow (10.0f, clipGainDb / 20.0f), dg = std::pow (10.0f, destGainDb / 20.0f);
    const std::int64_t end = at + clip.numFrames();
    if (end > dest.numFrames())
    {
        const std::int64_t old = dest.numFrames();
        dest.resize (dest.numChannels(), (int) end, true);
        dest.clear ((int) old, (int) (end - old));
    }
    for (int c = 0; c < dest.numChannels(); ++c)
    {
        if (std::abs (dg - 1.0f) > 1e-6f) dest.multiply (c, (int) at, clip.numFrames(), dg);
        dest.addIn (c, (int) at, clip, std::min (c, clip.numChannels() - 1), 0, clip.numFrames(), cg);
    }
}
} // namespace wuv
