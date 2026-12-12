#include "EffectsCore/Effect.h"
#include <cmath>
#include <cstdio>
#include <mutex>

namespace fx
{
namespace
{
    std::string number (double v, int decimals)
    {
        char buf[48];
        std::snprintf (buf, sizeof (buf), "%.*f", std::max (0, decimals), v);
        return buf;
    }

    std::mutex& resolverLock() { static std::mutex m; return m; }
    std::vector<EffectResolver>& resolvers() { static std::vector<EffectResolver> list; return list; }
}

int Effect::paramIndex (const std::string& paramName) const
{
    for (size_t i = 0; i < specs.size(); ++i)
        if (specs[i].name == paramName) return (int) i;
    return -1;
}

std::string Effect::valueText (int i) const
{
    const auto& p = specs[(size_t) i];
    const float v = get (i);
    if (! p.choices.empty())
    {
        const int k = std::clamp ((int) std::lround (v), 0, (int) p.choices.size() - 1);
        return p.choices[(size_t) k];
    }
    const auto text = number (v, p.decimals);
    if (p.unit == ":1") return text + ":1";
    if (p.unit == "%") return text + "%";
    return p.unit.empty() ? text : text + " " + p.unit;
}

std::string Effect::summary() const
{
    std::string out;
    int parts = 0;
    for (int i = 0; i < (int) specs.size() && parts < 3; ++i)
    {
        if (specs[(size_t) i].name == "Listen to" || specs[(size_t) i].name == "Output") continue;
        out += (parts++ > 0 ? ", " : "") + specs[(size_t) i].name + " " + valueText (i);
    }
    return out;
}

void addEffectResolver (EffectResolver r)
{
    const std::lock_guard<std::mutex> lock (resolverLock());
    resolvers().push_back (std::move (r));
}

std::unique_ptr<Effect> createEffect (const std::string& name)
{
    if (auto e = createBuiltIn (name)) return e;
    std::vector<EffectResolver> list;
    {
        const std::lock_guard<std::mutex> lock (resolverLock());
        list = resolvers();
    }
    for (const auto& r : list)
        if (auto e = r (name)) return e;
    return nullptr;
}

std::unique_ptr<Effect> cloneEffect (const Effect& e)
{
    auto c = createEffect (e.name());
    if (c != nullptr) { c->copyParamsFrom (e); c->copyStateFrom (e); }
    return c;
}

int renderEffect (const Effect& source, const Buffer& input, double rate, bool withTail, const OutputProvider& output)
{
    const int channels = input.numChannels();
    const int n = input.numFrames();
    auto fx = cloneEffect (source);
    if (fx == nullptr)   // unknown: the input as it is
    {
        auto out = output (channels, n);
        for (int c = 0; c < channels; ++c) out.copyIn (c, 0, input, c, 0, n);
        return n;
    }
    if (Buffer whole; fx->renderWhole (input, rate, whole, withTail))
    {
        auto out = output (whole.numChannels(), whole.numFrames());
        for (int c = 0; c < whole.numChannels(); ++c) out.copyIn (c, 0, whole, c, 0, whole.numFrames());
        return whole.numFrames();
    }
    const int block = 4096;
    fx->prepare (rate, channels, block);
    fx->reset();
    const int maxTail = withTail ? (int) std::llround (fx->tailSeconds() * rate) : 0;
    auto out = output (channels, n + maxTail);
    for (int c = 0; c < channels; ++c) out.copyIn (c, 0, input, c, 0, n);
    for (int c = 0; c < channels; ++c) if (maxTail > 0) out.clear (c, n, maxTail);
    int end = n;
    for (int pos = 0; pos < n + maxTail; pos += block)
    {
        const int len = std::min (block, n + maxTail - pos);
        Buffer view (out.channelPointers(), channels, pos, len);
        fx->process (view);
        end = pos + len;
        if (pos >= n && pos > n + (int) (0.2 * rate))   // in the tail: stop once it has died away
        {
            float peak = 0.0f;
            for (int c = 0; c < channels; ++c) peak = std::max (peak, view.peak (c, 0, len));
            if (peak < 1.0e-4f) break;
        }
    }
    return end;
}

Buffer renderEffect (const Effect& source, const Buffer& input, double rate, bool withTail)
{
    Buffer result;
    const int used = renderEffect (source, input, rate, withTail, [&result] (int channels, int samples)
    {
        result.resize (channels, samples);
        return Buffer (result.channelPointers(), channels, samples);
    });
    if (used < result.numFrames()) result.resize (result.numChannels(), used, true);
    return result;
}
} // namespace fx
