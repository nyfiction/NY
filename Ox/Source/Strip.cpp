#include "Strip.h"
#include <algorithm>
#include <cmath>

namespace ox
{
const std::array<SectionInfo, sectionCount>& sections()
{
    static const std::array<SectionInfo, sectionCount> list {
        SectionInfo { "Filters", "Channel EQ",
                      { "HPF", "HPF frequency", "HPF type", "HPF resonance", "LPF", "LPF frequency", "LPF type", "LPF resonance" }, true },
        SectionInfo { "Gate", "Channel Gate", {}, false },
        SectionInfo { "EQ", "Channel EQ",
                      { "Low", "Low frequency", "Low shape", "Low Q", "Low-mid", "Low-mid frequency", "Low-mid Q",
                        "High-mid", "High-mid frequency", "High-mid Q", "High", "High frequency", "High shape", "High Q", "Q style", "Output" }, true },
        SectionInfo { "Compressor", "Channel Compressor", {}, false },
        SectionInfo { "Drive", "Console Drive", {}, true },
        SectionInfo { "Limiter", "Channel Limiter", {}, false },
        // 0.14.0 (the owner): DEPTH on the panel; Release for presets (EffectsCore's Attack, Hold, Trigger as they are)
        SectionInfo { "Duck", "Channel Ducker", { "Depth", "Release" }, false } };
    return list;
}

namespace
{
float gainOf (float db) { return std::pow (10.0f, db / 20.0f); }
void raise (std::atomic<float>& meter, float v)
{
    for (float old = meter.load(); v > old && ! meter.compare_exchange_weak (old, v);) {}
}
// one block's highest |sample| per channel, into the meters' (a mono strip: the same in both)
void raisePeaks (std::array<std::atomic<float>, 2>& meters, const fx::Buffer& b, int frames)
{
    for (int c = 0; c < 2; ++c) raise (meters[(size_t) c], b.peak (std::min (c, b.numChannels() - 1), 0, frames));
}
// a gain moving towards its target, one step per sample (a one-pole glide), snapping once within a millionth
inline float glide (float now, float target, float k)
{
    now += (target - now) * k;
    return std::abs (target - now) < 1.0e-6f ? target : now;
}
} // namespace

Strip::Strip()
{
    for (int s = 0; s < sectionCount; ++s)
    {
        effects[(size_t) s] = fx::createEffect (sections()[(size_t) s].effect);
        settings.on[(size_t) s] = sections()[(size_t) s].onByDefault;
    }
}

void Strip::prepare (double r, int ch, int maxBlock)
{
    rate = r;
    channels = std::max (1, ch);
    maxFrames = std::max (1, maxBlock);
    for (auto& e : effects) e->prepare (rate, channels, maxFrames);
    dry.resize (channels, maxFrames);
    beforeEq.prepare (16384);
    afterEq.prepare (16384);
    for (auto& d : delays) d.line.assign ((size_t) channels, std::vector<float> ((size_t) (maxLatencySamples() + 1), 0.0f));
    loudness.prepare (rate, channels);
    inputLoudness.prepare (rate, channels);
    correlation.prepare (rate);
    smooth = 1.0f - (float) std::exp (-1.0 / (0.01 * rate));   // gains glide over ~10 ms
    fadeStep = (float) (1.0 / (0.01 * rate));                   // sections cross-fade in 10 ms
    reset();
}

void Strip::reset()
{
    for (auto& e : effects) e->reset();
    for (int s = 0; s < sectionCount; ++s) state[(size_t) s].mix = settings.on[(size_t) s] ? 1.0f : 0.0f;
    for (auto& d : delays) { for (auto& line : d.line) std::fill (line.begin(), line.end(), 0.0f); d.at = 0; }
    loudness.reset();
    inputLoudness.reset();
    correlation.reset();
    inGain = { inTargetOf (0, channels), inTargetOf (1, channels) };
    outGain = gainOf (settings.outputDb);
    width = settings.widthPercent / 100.0f;
}

int Strip::latencySamples() const
{
    const int filtering = settings.on[filters] ? effects[filters]->latencySamples() : 0;
    return filtering + effects[compressor]->latencySamples() + effects[limiter]->latencySamples();
}

int Strip::maxLatencySamples() const
{
    // a Vintage filter (31) and the Brickwall at its longest look-ahead (10 ms) plus its interpolation (32)
    // ... and the compressor's Tube (0.16.6: 1.5 ms)
    return 31 + 2 * (int) std::lround (0.01 * rate / 2.0) - 1 + 32 + 8 + (int) std::lround (0.0015 * rate) + 1;
}

float Strip::inTargetOf (int channel, int channelCount) const noexcept
{
    const bool flips = settings.invert && (channelCount < 2 || settings.invertSide == 0 || settings.invertSide == channel + 1);
    return gainOf (settings.trimDb) * (flips ? -1.0f : 1.0f);
}

void Strip::process (fx::Buffer& audio, const fx::Buffer* key)
{
    const int frames = std::min (audio.numFrames(), maxFrames), ch = std::min (audio.numChannels(), channels);
    if (frames <= 0 || ch <= 0) return;
    fx::Buffer view (audio.channelPointers(), ch, 0, frames);

    inputLoudness.process (view);
    // input: trim and polarity (the gain glides through 0 when the polarity flips: no click); on a stereo track the
    // inversion may flip one side only (0.15.0: auto polarity's fix for an overhead pair at odds with itself)
    for (int c = 0; c < ch; ++c)
    {
        const float target = inTargetOf (c, ch);
        float& g = inGain[(size_t) std::min (c, 1)];
        if (g == target && g == 1.0f) continue;
        for (int i = 0; i < frames; ++i)
        {
            g = glide (g, target, smooth);
            view.setSampleAt (c, i, view.sampleAt (c, i) * g);
        }
    }
    raisePeaks (inputPeak, view, frames);
    auto tap = [&] (fx::SampleTap& t) { t.push (view.readChannel (0), ch > 1 ? view.readChannel (1) : nullptr, frames); };
    tap (beforeEq);

    run (filters, view, key, frames);
    run (gate, view, key, frames);
    if (settings.order == 0) { run (eq, view, key, frames); tap (afterEq); run (compressor, view, key, frames); }
    else { run (compressor, view, key, frames); run (eq, view, key, frames); tap (afterEq); }
    run (drive, view, key, frames);
    run (duck, view, key, frames);
    run (limiter, view, key, frames);

    // output: width (the side scaled; stereo only), then the level
    const float widthTarget = settings.widthPercent / 100.0f, outTarget = gainOf (settings.outputDb);
    if (ch == 2 && (width != widthTarget || width != 1.0f))
        for (int i = 0; i < frames; ++i)
        {
            width = glide (width, widthTarget, smooth);
            const float l = view.sampleAt (0, i), r = view.sampleAt (1, i), mid = 0.5f * (l + r), side = 0.5f * (l - r) * width;
            view.setSampleAt (0, i, mid + side);
            view.setSampleAt (1, i, mid - side);
        }
    if (outGain != outTarget || outGain != 1.0f)
        for (int i = 0; i < frames; ++i)
        {
            outGain = glide (outGain, outTarget, smooth);
            for (int c = 0; c < ch; ++c) view.setSampleAt (c, i, view.sampleAt (c, i) * outGain);
        }
    raisePeaks (outputPeak, view, frames);
    loudness.process (view);
    correlation.process (view);
}

// Feeds the limiter's delay line with this block; the delayed block goes into `dry`, or (replace) into the audio
void Strip::delayFor (Delay& d, fx::Buffer& audio, int frames, int latency, bool replace)
{
    auto& delayLine = d.line;
    int& delayAt = d.at;
    const int len = (int) delayLine[0].size();
    latency = std::min (latency, len - 1);
    for (int c = 0; c < audio.numChannels(); ++c)
    {
        auto& line = delayLine[(size_t) c];
        int at = delayAt;
        for (int i = 0; i < frames; ++i)
        {
            line[(size_t) at] = audio.sampleAt (c, i);
            int from = at - latency;
            if (from < 0) from += len;
            const float delayed = line[(size_t) from];
            if (replace) audio.setSampleAt (c, i, delayed);
            else dry.setSampleAt (c, i, delayed);
            if (++at == len) at = 0;
        }
    }
    delayAt = (delayAt + frames) % len;
}

void Strip::run (Section s, fx::Buffer& audio, const fx::Buffer* key, int frames)
{
    auto& st = state[(size_t) s];
    auto& effect = *effects[(size_t) s];
    const bool wanted = settings.on[(size_t) s];
    const int latency = s == limiter || s == compressor ? effect.latencySamples() : 0;
    Delay& delay = delays[s == limiter ? 0 : 1];
    if (! wanted && st.mix <= 0.0f)   // off: untouched (the limiter's delay kept)
    {
        if (latency > 0) delayFor (delay, audio, frames, latency, true);
        return;
    }
    if (wanted && st.mix <= 0.0f) effect.reset();   // switched on: from silence, not from where it was left
    const bool fading = wanted ? st.mix < 1.0f : true;
    if (latency > 0) delayFor (delay, audio, frames, latency, false);
    else if (fading)
        for (int c = 0; c < audio.numChannels(); ++c) dry.copyIn (c, 0, audio, c, 0, frames);

    if (s == eq && settings.eqChannels != 0 && audio.numChannels() == 2)
    {
        // the EQ on the mid or the side only
        for (int i = 0; i < frames; ++i)
        {
            const float l = audio.sampleAt (0, i), r = audio.sampleAt (1, i);
            audio.setSampleAt (0, i, 0.5f * (l + r));
            audio.setSampleAt (1, i, 0.5f * (l - r));
        }
        float* one[1] { audio.writeChannel (settings.eqChannels == 1 ? 0 : 1) };
        fx::Buffer part (one, 1, 0, frames);
        effect.process (part);
        for (int i = 0; i < frames; ++i)
        {
            const float m = audio.sampleAt (0, i), d = audio.sampleAt (1, i);
            audio.setSampleAt (0, i, m + d);
            audio.setSampleAt (1, i, m - d);
        }
    }
    else
    {
        if (auto* sc = dynamic_cast<fx::SidechainInput*> (&effect)) sc->setSidechain (key);
        effect.process (audio);
    }

    if (! fading) return;
    for (int i = 0; i < frames; ++i)
    {
        st.mix = std::clamp (st.mix + (wanted ? fadeStep : -fadeStep), 0.0f, 1.0f);
        for (int c = 0; c < audio.numChannels(); ++c)
        {
            const float d = dry.sampleAt (c, i);
            audio.setSampleAt (c, i, d + (audio.sampleAt (c, i) - d) * st.mix);
        }
    }
}
} // namespace ox
