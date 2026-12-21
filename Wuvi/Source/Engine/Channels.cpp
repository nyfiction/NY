#include "Channels.h"
#include <EffectsCore/Buffer.h>
#include <EffectsCore/ChannelStrip.h>
#include <algorithm>
#include <cmath>

namespace wuvi
{
namespace
{
void setParam (fx::Effect& e, const char* name, double v)
{
    const int i = e.paramIndex (name);
    if (i >= 0) e.set (i, (float) v);
}

// The EQ's two halves from a strip (see Channels.h)
void setEq (fx::Effect& a, fx::Effect& b, const ChannelStrip& c)
{
    setParam (a, "HPF", c.hpfOn ? 1 : 0);
    setParam (a, "HPF frequency", c.hpfHz);
    setParam (a, "HPF type", 1);   // 12 dB an octave
    setParam (a, "LPF", c.lpfOn ? 1 : 0);
    setParam (a, "LPF frequency", c.lpfHz);
    setParam (a, "LPF type", 1);
    setParam (a, "Low", c.low.db);
    setParam (a, "Low frequency", c.low.hz);
    setParam (a, "Low shape", 0);   // shelf
    setParam (a, "Low Q", c.low.q);
    setParam (a, "Low-mid", c.bands[0].db);
    setParam (a, "Low-mid frequency", c.bands[0].hz);
    setParam (a, "Low-mid Q", c.bands[0].q);
    setParam (a, "High-mid", c.bands[2].db);
    setParam (a, "High-mid frequency", c.bands[2].hz);
    setParam (a, "High-mid Q", c.bands[2].q);
    setParam (a, "High", c.high.db);
    setParam (a, "High frequency", c.high.hz);
    setParam (a, "High shape", 0);
    setParam (a, "High Q", c.high.q);
    setParam (a, "Q style", 1);      // constant: the Q is what the big mixer says
    setParam (b, "HPF", 0);
    setParam (b, "LPF", 0);
    setParam (b, "Low", 0);
    setParam (b, "High", 0);
    setParam (b, "High-mid", 0);
    setParam (b, "Low-mid", c.bands[1].db);
    setParam (b, "Low-mid frequency", c.bands[1].hz);
    setParam (b, "Low-mid Q", c.bands[1].q);
    setParam (b, "Q style", 1);
}
} // namespace

ChannelChain::ChannelChain()
    : eqA (fx::createChannelStripEffect ("Channel EQ")), eqB (fx::createChannelStripEffect ("Channel EQ")),
      comp (fx::createChannelStripEffect ("Channel Compressor")), limit (fx::createChannelStripEffect ("Channel Limiter"))
{
    set (ChannelStrip());
}

ChannelChain::~ChannelChain() = default;

void ChannelChain::prepare (double r, int channels, int block)
{
    std::lock_guard l (lock);
    rate = r;
    chans = std::clamp (channels, 1, 2);
    maxBlock = std::max (16, block);
    for (auto* e : { eqA.get(), eqB.get(), comp.get(), limit.get() }) e->prepare (rate, chans, maxBlock);
    for (auto& p : plugins) p->prepare (rate, chans, maxBlock);
    updateLatency();
}

void ChannelChain::set (const ChannelStrip& c)
{
    setEq (*eqA, *eqB, c);
    setParam (*comp, "Threshold", c.threshold);
    setParam (*comp, "Ratio", c.ratio);
    setParam (*comp, "Attack", c.attackMs);
    setParam (*comp, "Release", c.releaseMs);
    setParam (*comp, "Makeup", c.makeupDb);
    setParam (*limit, "Ceiling", c.ceilingDb);
    setParam (*limit, "Mode", 0);    // no delay
    setParam (*limit, "Gain", 0);
    eqOn = c.eqOn;
    compOn = c.compOn;
    limitOn = c.limitOn;
    updateLatency();
}

void ChannelChain::setPlugins (std::vector<std::shared_ptr<fx::Effect>> list, std::vector<bool> on)
{
    for (auto& p : list)
        if (std::find (plugins.begin(), plugins.end(), p) == plugins.end()) p->prepare (rate, chans, maxBlock);   // (outside the lock: a plug-in may take its time)
    std::lock_guard l (lock);
    plugins = std::move (list);
    pluginOn = std::move (on);
    pluginOn.resize (plugins.size(), true);
    updateLatency();
}

void ChannelChain::updateLatency()
{
    int l = 0;
    for (size_t i = 0; i < plugins.size(); ++i) if (pluginOn[i]) l += std::max (0, plugins[i]->latencySamples());
    if (eqOn) l += eqA->latencySamples() + eqB->latencySamples();
    if (compOn) l += comp->latencySamples();
    if (limitOn) l += limit->latencySamples();
    latencyNow = l;
}

void ChannelChain::process (float* const* channels, int numChannels, int n)
{
    numChannels = std::min (numChannels, chans);
    float* ptrs[2] = { nullptr, nullptr };
    for (int pos = 0; pos < n; pos += maxBlock)
    {
        const int len = std::min (maxBlock, n - pos);
        for (int c = 0; c < numChannels; ++c) ptrs[c] = channels[c] + pos;
        fx::Buffer view (ptrs, numChannels, len);
        for (size_t i = 0; i < plugins.size(); ++i)
            if (pluginOn[i]) plugins[i]->process (view);
        if (eqOn.load()) { eqA->process (view); eqB->process (view); }
        float lowest = 1.0f;
        if (compOn.load()) { comp->process (view); lowest = std::min (lowest, comp->takeLowestGain()); }
        if (limitOn.load()) { limit->process (view); lowest = std::min (lowest, limit->takeLowestGain()); }
        if (lowest < reduction.load (std::memory_order_relaxed)) reduction.store (lowest, std::memory_order_relaxed);
    }
}

float ChannelChain::takeReductionDb()
{
    const float g = reduction.exchange (1.0f);
    return g >= 1.0f ? 0.0f : 20.0f * std::log10 (std::max (1.0e-6f, g));
}

float ChannelChain::compressorInputDb() const
{
    if (! compOn.load()) return -120.0f;
    auto* view = dynamic_cast<const fx::DynamicsView*> (comp.get());
    return view != nullptr ? view->detectorDb() : -120.0f;
}

double eqResponseDb (const ChannelStrip& c, double hz)
{
    static auto a = fx::createChannelStripEffect ("Channel EQ");
    static auto b = fx::createChannelStripEffect ("Channel EQ");
    if (! c.eqOn) return 0.0;
    setEq (*a, *b, c);
    const double m = a->magnitudeAt (hz, 48000.0) * b->magnitudeAt (hz, 48000.0);
    return 20.0 * std::log10 (std::max (1.0e-9, m));
}

void ChannelStage::OneSide::listen (const float* l, const float* r, int n, double rate)
{
    const float* side[2] = { l, r };
    float peak[2] = { 0, 0 };
    for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) peak[c] = std::max (peak[c], std::abs (side[c][i]));
    const double t = n / rate;
    for (int c = 0; c < 2; ++c)
    {
        quiet[c] = peak[c] < 0.001f ? quiet[c] + t : 0;     // (-60 dBFS)
        heard[c] = peak[c] >= 0.01f ? 0 : heard[c] + t;     // (-40 dBFS)
    }
    if (lone >= 0 && peak[1 - lone] >= 0.00316f) lone = -1;   // (the other side passed -50 dBFS: stereo again)
    if (lone < 0)
        for (int c = 0; c < 2; ++c)
            if (quiet[1 - c] >= 1.5 && heard[c] <= 1.5) lone = c;
}

void ChannelStage::run()
{
    if (in == nullptr || out == nullptr) return;
    const auto end = in->written();
    if (pos < 0 || pos > end || pos < in->oldest())
    {
        pos = end;   // (the first time, or fallen far behind: from now)
        out->moveTo (pos);
    }
    if ((int) work.size() != channels) work.assign ((size_t) channels, std::vector<float> ((size_t) block, 0.0f));
    std::vector<float> other;
    float* ptrs[2] = { work[0].data(), channels > 1 ? work[1].data() : nullptr };
    std::lock_guard l (chain.lock);
    while (pos < end)
    {
        const int n = (int) std::min<std::int64_t> (block, end - pos);
        if (count >= 2)
        {
            // a pair: its two sides, then one alone filling both if the other is empty (see OneSide)
            if (other.size() < (size_t) block) other.resize ((size_t) block);
            float* side[2] = { work[0].data(), channels > 1 ? work[1].data() : other.data() };
            in->read (first, pos, n, side[0]);
            in->read (first + 1, pos, n, side[1]);
            oneSide.listen (side[0], side[1], n, in->rate());
            const float step = (float) (1.0 / (0.02 * in->rate()));   // (20 ms)
            for (int i = 0; i < n; ++i)
            {
                oneSide.amount = std::clamp (oneSide.amount + (oneSide.lone >= 0 ? step : -step), 0.f, 1.f);
                const float a = oneSide.amount;
                float& l = side[0][(size_t) i];
                float& r = side[1][(size_t) i];
                if (a > 0)
                {
                    // the lone side's sound in place of the empty one's (`keep` is the side with the sound)
                    const int keep = oneSide.lone >= 0 ? oneSide.lone : lastLone;
                    if (keep == 0) r = r * (1 - a) + l * a;
                    else l = l * (1 - a) + r * a;
                }
                // mono from the pair: both sides together (each now full where one was empty)
                if (channels == 1) l = 0.5f * (l + r);
            }
            if (oneSide.lone >= 0) lastLone = oneSide.lone;
        }
        else
            for (int c = 0; c < channels; ++c) in->read (first + std::min (c, count - 1), pos, n, work[(size_t) c].data());
        chain.process (ptrs, channels, n);
        out->push (ptrs, channels, n);
        pos += n;
    }
}
} // namespace wuvi
