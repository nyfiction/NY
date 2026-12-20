// Deep's sound, no framework: what each block of a track goes through.
//   Clean (Channel EQ: low cut, mud, highs) -> Bass (Deep Bass: Sub, Boom, Harmonics, Smooth, Octave) -> Tone (Channel
//   EQ: the mids against the bass, a shelf where Smooth splits them) -> Level (Channel Compressor, with its make-up) ->
//   Output (a gain) -> Limiter (Channel Limiter, Zero: no delay; only touches peaks over -1 dBFS)
// Every effect is EffectsCore's. No delay; nothing allocates in process().
#pragma once

#include <EffectsCore/EffectsCore.h>
#include <memory>
#include <string>
#include <vector>

namespace deep
{
// What the user sets (the plug-in's parameters), with Deep's starting point
struct Settings
{
    float sub = 67, boom = 75, harmonics = 40, smooth = 60, octave = 0, octaveFrom = 82.4f;
    float tone = 0;         // dB: the mids against the bass (+ = more mids, - = more bass)
    float lowCut = 35;      // Hz
    float mud = -2;         // dB at 420 Hz
    float highs = -6;       // dB over 2.2 kHz
    float even = 50;        // %: 0 = no compression
    float output = 0;       // dB, before the limiter
};

// Where Deep opens, and its Init preset (0.9.2, the owner: "the first presets and the default preset should be for bass,
// and useful"): measured on five bass guitars at -20 LUFS, weak low notes 21 -> 6 %, the notes' spread 17.9 -> 10.3 dB,
// the string's top end 1.5 dB down (Settings {}, the sung-bass start: 2.9). The parameters' defaults.
inline Settings bassStart()
{
    Settings s;
    s.sub = 67; s.boom = 65; s.harmonics = 20; s.smooth = 30; s.octave = 0; s.octaveFrom = 82.4f;
    s.tone = 0; s.lowCut = 30; s.mud = -1; s.highs = -2; s.even = 40; s.output = -0.2f;
    return s;
}

struct Stage { std::string name; std::unique_ptr<fx::Effect> effect; bool on = true; };

class Chain
{
public:
    Chain();
    void prepare (double rate, int channels, int maxBlock);
    void reset();
    void apply (const Settings&);            // any thread; glides
    void process (fx::Buffer& block);
    // "Stage/Setting" (e.g. "Bass/Sub"), or "Stage/On": DeepLab's way in; false: no such setting
    bool set (const std::string& path, float value);
    std::vector<Stage>& stages() { return list; }
    fx::DeepBassView& view() { return *bassView; }
    float takeLowestLevelGain() { return list[3].effect->takeLowestGain(); }
    float takeLowestLimiterGain() { return list[4].effect->takeLowestGain(); }
    static float makeupFor (float even) { return 4.7f * even / 50.0f; }   // dB: what Even takes from a part on average

private:
    std::vector<Stage> list;
    fx::DeepBassView* bassView = nullptr;
    std::atomic<float> outputDb { 0.0f };
    double gain = 1, glide = 0;
    void put (int stage, const char* setting, float value);
};
} // namespace deep
