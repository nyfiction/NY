#include "Chain.h"
#include <cmath>

namespace deep
{
Chain::Chain()
{
    list.push_back ({ "Clean", fx::createEffect ("Channel EQ") });
    list.push_back ({ "Bass", fx::createEffect ("Deep Bass") });
    list.push_back ({ "Tone", fx::createEffect ("Channel EQ") });
    list.push_back ({ "Level", fx::createEffect ("Channel Compressor") });
    list.push_back ({ "Limiter", fx::createEffect ("Channel Limiter") });
    bassView = dynamic_cast<fx::DeepBassView*> (list[1].effect.get());

    // what never changes
    set ("Clean/HPF", 1);
    set ("Clean/Low-mid frequency", 420);
    set ("Clean/Low-mid Q", 0.8f);
    set ("Clean/High frequency", 2200);
    set ("Tone/Low frequency", 330);   // (Deep Bass's split between bass and mids)
    set ("Level/Threshold", -24);
    set ("Level/Knee", 10);
    set ("Level/Attack", 20);
    set ("Level/Release", 180);
    set ("Level/Detector", 1);
    apply ({});
}

void Chain::put (int stage, const char* setting, float value)
{
    auto& e = *list[(size_t) stage].effect;
    for (int i = 0; i < (int) e.params().size(); ++i)   // (no std::string made here: the audio thread calls apply())
        if (e.params()[(size_t) i].name == setting) { e.set (i, value); return; }
}

void Chain::apply (const Settings& s)
{
    put (0, "HPF frequency", s.lowCut);
    put (0, "Low-mid", s.mud);
    put (0, "High", s.highs);
    auto& b = *list[1].effect;
    b.set (fx::deep::sub, s.sub);
    b.set (fx::deep::boom, s.boom);
    b.set (fx::deep::harmonics, s.harmonics);
    b.set (fx::deep::smooth, s.smooth);
    b.set (fx::deep::octave, s.octave);
    b.set (fx::deep::octaveFrom, s.octaveFrom);
    put (2, "Low", -s.tone);               // the bass down by all of it, then everything up by half:
    put (2, "Output", 0.5f * s.tone);      //   turning Tone leaves the loudness about where it was
    put (3, "Ratio", 1.0f + 3.0f * s.even / 100.0f);
    put (3, "Makeup", makeupFor (s.even));
    outputDb.store (s.output, std::memory_order_relaxed);
}

void Chain::prepare (double rate, int channels, int maxBlock)
{
    for (auto& s : list) s.effect->prepare (rate, channels, maxBlock);
    glide = std::exp (-1.0 / (0.015 * rate));
    reset();
}

void Chain::reset()
{
    for (auto& s : list) s.effect->reset();
    gain = fx::dbToGain (outputDb.load());
}

void Chain::process (fx::Buffer& block)
{
    for (size_t i = 0; i < list.size(); ++i)
    {
        if (i == 4)
        {
            const double to = fx::dbToGain (outputDb.load (std::memory_order_relaxed));
            if (to != 1.0 || gain != 1.0)
                for (int f = 0; f < block.numFrames(); ++f)
                {
                    gain = to + glide * (gain - to);
                    if (std::abs (gain - to) < 1e-6) gain = to;
                    for (int c = 0; c < block.numChannels(); ++c) block.setSampleAt (c, f, (float) (block.sampleAt (c, f) * gain));
                }
        }
        if (list[i].on) list[i].effect->process (block);
    }
}

bool Chain::set (const std::string& path, float value)
{
    const auto slash = path.find ('/');
    if (slash == std::string::npos) return false;
    for (auto& s : list)
        if (s.name == path.substr (0, slash))
        {
            const auto setting = path.substr (slash + 1);
            if (setting == "On") { s.on = value >= 0.5f; return true; }
            const int i = s.effect->paramIndex (setting);
            if (i >= 0) s.effect->set (i, value);
            return i >= 0;
        }
    return false;
}
} // namespace deep
