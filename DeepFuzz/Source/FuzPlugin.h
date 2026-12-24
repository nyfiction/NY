// DeepFuzz as a plug-in (makeasound; Audio Unit on macOS, VST3 on Windows): a bass guitar into a tight, synth-like fuzz bass,
// played live. The sound is FuzEngine.h's. Identity: "NY: DeepFuzz", aufx Fuz1 NYsy. No latency. The bass is one sound: a
// stereo track is summed, and both sides get the result.
//
// Every setting of the engine is a parameter, and every one has a control on the panel (FuzEditor.h; since 0.10.0, the owner: "all parameters
// used by presets"). Mute and Solo (0.10.0) are the song's, not the presets': they choose the layers heard.
// Until the first release parameters may still be renamed or dropped; from then on their ids ("Fuzz/Swell") are what songs keep.
#pragma once

#include "FuzEngine.h"
#include "Presets.h"
#include <HeardTime/HeardTime.h>
#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <string>

namespace fuz
{
using namespace MakeASound;

inline const Settings& startingSound() { return factoryPresets()[0].settings; }

// A float parameter tied to one of the engine's settings; reads as it is spoken of ("67%", "-2.0 dB", "82 Hz", "off")
class SettingParam : public FloatParam
{
public:
    // centre: the value at the middle of the travel (0 = even steps)
    SettingParam (std::string_view name, float Settings::* field, float min, float max, float centre, std::string unit, int decimals = 0);
    std::string valueToText (float plain) const override;
    float textToValue (std::string_view text) const override;   // (Wave: its names too)
    float Settings::* const field;
private:
    std::string unit;
    int decimals;
};

struct CleanGroup : ParameterGroup
{
    CleanGroup() : ParameterGroup ("Clean") { add (level, lowCut, top, even, warmth, punch, mute, solo); }
    SettingParam level { "Level", &Settings::cleanLevel, -60, 6, -12, "dB", 1 };
    SettingParam lowCut { "Low cut", &Settings::cleanLow, 25, 150, 60, "Hz" };
    SettingParam top { "Top", &Settings::cleanTop, 70, 3000, 300, "Hz" };   // (70 - 800, centre 220, until 0.11.0: up to 3 kHz for the envelope filter on ALL)
    SettingParam even { "Even", &Settings::cleanEven, 0, 100, 0, "%" };
    SettingParam warmth { "Warmth", &Settings::warmth, 0, 100, 0, "%" };
    SettingParam punch { "Punch", &Settings::punch, 0, 100, 0, "%" };   // (0.10.0)
    BoolParam mute { "Mute" }, solo { "Solo" };
};

struct SynthGroup : ParameterGroup
{
    SynthGroup() : ParameterGroup ("Synth") { add (level, detune, sub, cutoff, resonance, sweep, rise, fall, follow, wave, width, mute, solo); }
    SettingParam level { "Level", &Settings::synthLevel, -60, 6, -18, "dB", 1 };
    SettingParam detune { "Detune", &Settings::detune, 0, 20, 0, "cents", 1 };
    SettingParam sub { "Sub", &Settings::sub, -60, 0, -18, "dB", 1 };
    SettingParam cutoff { "Cutoff", &Settings::cutoff, 200, 4000, 900, "Hz" };
    SettingParam resonance { "Resonance", &Settings::resonance, 0, 80, 0, "%" };
    SettingParam sweep { "Sweep", &Settings::sweep, -2, 4, 0, "oct", 1 };
    SettingParam rise { "Sweep rise", &Settings::sweepRise, 1, 300, 40, "ms" };
    SettingParam fall { "Sweep fall", &Settings::sweepFall, 20, 1000, 150, "ms" };
    SettingParam follow { "Follow", &Settings::follow, 0, 100, 0, "%" };
    SettingParam wave { "Wave", &Settings::wave, 0, 2, 0, "wave" };   // (0.10.0) Saw, Pulse, Triangle: steps of one
    SettingParam width { "Width", &Settings::width, 5, 50, 0, "%" };   // (0.10.0) the pulse's; 50 % = a square
    BoolParam mute { "Mute" }, solo { "Solo" };
};

struct FuzzGroup : ParameterGroup
{
    FuzzGroup() : ParameterGroup ("Fuzz") { add (level, source, lowCut, sustain, tone, swell, swellTime, mids, bias, octave, mute, solo); }
    SettingParam level { "Level", &Settings::fuzzLevel, -60, 6, -18, "dB", 1 };
    SettingParam source { "Source", &Settings::fuzzSource, 0, 100, 0, "% synth" };
    SettingParam lowCut { "Low cut", &Settings::fuzzLowCut, 60, 400, 140, "Hz" };
    SettingParam sustain { "Sustain", &Settings::sustain, 0, 100, 0, "%" };
    SettingParam tone { "Tone", &Settings::tone, 0, 100, 0, "%" };
    SettingParam swell { "Swell", &Settings::swell, 0, 100, 0, "%" };
    SettingParam swellTime { "Swell time", &Settings::swellTime, 10, 400, 80, "ms" };
    SettingParam mids { "Mids", &Settings::mids, -12, 12, 0, "dB", 1 };       // (0.10.0)
    SettingParam bias { "Bias", &Settings::bias, 0, 100, 0, "%" };            // (0.10.0)
    SettingParam octave { "Octave", &Settings::octave, 0, 100, 0, "%" };      // (0.10.0)
    BoolParam mute { "Mute" }, solo { "Solo" };
};

struct StringGroup : ParameterGroup
{
    StringGroup() : ParameterGroup ("String") { add (input, leveler, gate, release); }
    SettingParam input { "Input", &Settings::input, -24, 24, 0, "dB", 1 };
    SettingParam leveler { "Leveler", &Settings::leveler, 0, 100, 0, "%" };
    SettingParam gate { "Gate", &Settings::gateDb, -75, -20, 0, "dB" };
    SettingParam release { "Release", &Settings::release, 40, 2000, 250, "ms" };
};

struct OutputGroup : ParameterGroup
{
    OutputGroup() : ParameterGroup ("Output") { add (glue, level); }
    SettingParam glue { "Glue", &Settings::glue, 0, 100, 0, "%" };
    SettingParam level { "Level", &Settings::output, -24, 12, 0, "dB", 1 };
};

// The envelope filter (0.11.0, the owner's mockup B): a low-pass each note opens by DEPTH over CUTOFF and lets close again, on the fuzz
// layer or on everything. Off in every preset made before it, so their sound stays as it was.
struct FilterGroup : ParameterGroup
{
    FilterGroup() : ParameterGroup ("Filter") { add (on, all, cutoff, depth, emphasis, attack, decay, sustain, release, touch); }
    SettingParam on { "On", &Settings::filterOn, 0, 1, 0, "onoff" };
    SettingParam all { "Apply to", &Settings::filterAll, 0, 1, 0, "target" };   // Fuzz, All
    SettingParam cutoff { "Cutoff", &Settings::filterCutoff, 40, 4000, 300, "Hz" };
    SettingParam depth { "Depth", &Settings::filterDepth, 0, 6, 0, "oct", 1 };
    SettingParam emphasis { "Emphasis", &Settings::filterEmphasis, 0, 100, 0, "%" };
    SettingParam attack { "Attack", &Settings::filterAttack, 0.5f, 500, 20, "ms", 1 };
    SettingParam decay { "Decay", &Settings::filterDecay, 5, 3000, 250, "ms" };
    SettingParam sustain { "Sustain", &Settings::filterSustain, 0, 100, 0, "%" };
    SettingParam release { "Release", &Settings::filterRelease, 5, 3000, 250, "ms" };
    SettingParam touch { "Touch", &Settings::filterTouch, 0, 100, 0, "%" };   // how much the playing scales the opening
};

struct FuzParams : ParameterGroup
{
    FuzParams() { add (string, clean, synth, fuzz, output, filter); }
    StringGroup string;
    CleanGroup clean;
    SynthGroup synth;
    FuzzGroup fuzz;
    OutputGroup output;
    FilterGroup filter;   // (0.11.0: last, so every earlier parameter keeps its place)
};

// What a song keeps beside the parameters: the preset its settings came from
struct FuzState : State<FuzParams>
{
    bool presetIsUser = false;
    std::string presetName = factoryPresets()[0].name;
    void reflect (Miro::Reflector& ref) override
    {
        State::reflect (ref);
        ref["presetIsUser"](presetIsUser);
        ref["presetName"](presetName);
    }
};

class FuzPlugin : public StatePlugin<FuzState>, public ny::HostLatencyTarget
{
public:
    FuzPlugin();
    std::string_view name() const override { return "DeepFuzz"; }
    BusLayout getBusLayout() const override;
    bool acceptsLayout (const BusLayout& proposed) const override;
    void prepare (const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process (ProcessContext& context) noexcept override;
    int tailSamples() const noexcept override { return (int) (0.3 * rate); }
    OwningPointer<Editor> createEditor() override;   // DeepFuzz's panel (FuzEditor.cpp)
    FuzParams& parameters() { return state.params; }
    Settings settings() const;

    // Presets: the factory ones are the host's programs too. A preset sets every parameter. (Message thread.)
    int numPrograms() const override { return (int) factoryPresets().size(); }
    std::string programName (int index) const override;
    int currentProgram() const override { return program; }
    void setCurrentProgram (int index) override;
    void loadState (std::string_view data, StateContext context) override;
    void loadParameters (std::string_view data, StateContext context) override;
    void loadStateExceptParameters (std::string_view data, StateContext context) override;
    using Values = std::vector<std::pair<std::string, float>>;   // "Fuzz/Tone", 25
    static Values valuesOf (const Settings&);
    static Settings settingsOf (const Values&);                  // (what they don't name: as in the first preset)
    struct PresetSource { bool user = false; std::string name; };
    PresetSource presetSource() const { return { state.presetIsUser, state.presetName }; }
    // the panel's way: every parameter with a host gesture (automation and undo see it), and where it came from
    void choosePreset (const Settings&, const PresetSource&);
    bool equals (const Settings&) const;                         // are these the settings now?

    // what the panel shows
    Engine& sound() { return engine; }
    double sampleRate() const { return rate; }
    float takeInputPeak() noexcept { return inPeak.exchange (0.0f); }
    float takeOutputPeak() noexcept { return outPeak.exchange (0.0f); }
    double secondsPlayed() const noexcept { return (double) framesPlayed.load (std::memory_order_relaxed) / rate; }   // stands still while the music app is stopped
    ny::HeardClock heardClock;                                   // how long after DeepFuzz has a block it is heard: the live displays wait as long
    void hostLatency (double seconds) noexcept override { heardClock.hostSays (seconds); }   // the host's own figure (a song with slow plug-ins elsewhere)
    static constexpr double longestWait = 1.1;                   // the screens can look this far back (s)
    const fx::LoudnessMeter& inputLoudness() const { return inLoudness; }
    const fx::LoudnessMeter& outputLoudness() const { return outLoudness; }

private:
    static constexpr int step = 64;
    Engine engine;
    std::vector<std::pair<std::string, SettingParam*>> all;      // every parameter by its id
    std::array<float, step> mono {};
    fx::LoudnessMeter inLoudness, outLoudness;
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
    std::atomic<long long> framesPlayed { 0 };
    double rate = 48000;
    int program = 0;
    int matchingProgram() const;   // the factory preset the settings equal now, else -1
    void programFromState();
};
} // namespace fuz
