// DeepMorph as a plug-in (makeasound; Audio Unit on macOS, VST3 on Windows): CYCLE SHAPER: every cycle of a sound
// redrawn in another shape, live. For any instrument that plays one note at a time (bass, guitar lines, wind, strings, a synth) or
// a voice; from a bass, or an octave down, it is a bass synth. The sound is EffectsCore's CycleShaper.h. No latency. Identity:
// CMakeLists.txt.
//
// Parameter ids are what songs keep ("Shape/Width"): after the first release never rename a group or a parameter, never
// remove one; add new ones with a higher versionHint.
#pragma once

#include <EffectsCore/Analysis.h>
#include <EffectsCore/CycleShaper.h>
#include <array>
#include "Presets.h"
#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <HeardTime/HeardTime.h>
#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace deepmorph
{
using namespace MakeASound;
using Settings = fx::cycleshaper::Settings;

// A float parameter that reads as it is spoken of ("67%", "-2.0 dB", "2.4 kHz", "off")
class TextParam : public FloatParam
{
public:
    enum class Off { never, atBottom, atTop };
    TextParam (std::string_view name, FloatRange range, float def, std::string unit, int decimals = 0, Off off = Off::never);
    std::string valueToText (float plain) const override;
private:
    std::string unit;
    int decimals;
    Off off;
};

// From every 2nd cycle removed to one shape stretched over two: "remove", "85% stretch", "stretch"
struct BlendParam : FloatParam
{
    BlendParam() : FloatParam ("Blend", { 0, 100 }, Settings {}.stretch) {}
    std::string valueToText (float plain) const override
    {
        return plain < 0.5f ? "remove" : plain >= 99.5f ? "stretch" : std::to_string ((int) (plain + 0.5f)) + "% stretch";
    }
};

struct CyclesGroup : ParameterGroup
{
    CyclesGroup() : ParameterGroup ("Cycles") { add (listen, gate); }
    ChoiceParam listen { "Listen for", { "Low", "Mid", "High" }, Settings {}.listen };
    TextParam gate { "Gate", { -80, -20 }, Settings {}.gate, "dB" };
};
struct ShapeGroup : ParameterGroup
{
    ShapeGroup() : ParameterGroup ("Shape") { add (shape, width, dynamics, consonants); }
    ChoiceParam shape { "Shape", { "Voice", "Sine", "Triangle", "Saw", "Pulse" }, Settings {}.shape };
    TextParam width { "Width", { 5, 95 }, Settings {}.width, "%" };
    TextParam dynamics { "Dynamics", { 0, 100 }, Settings {}.dynamics, "%" };
    TextParam consonants { "Consonants", FloatRange::withCentre (-60, 6, -12), Settings {}.consonants, "dB", 1, TextParam::Off::atBottom };
};
struct SecondGroup : ParameterGroup
{
    SecondGroup() : ParameterGroup ("Every 2nd cycle") { add (octave, blend, howMuch); }
    ChoiceParam octave { "Octave", { "Keep", "Octave down" }, Settings {}.every };
    BlendParam blend;
    TextParam howMuch { "How much", { 0, 100 }, Settings {}.howMuch, "%" };
};
struct FilterGroup : ParameterGroup
{
    FilterGroup() : ParameterGroup ("Filter") { add (cutoff, emphasis, follow, open); }
    TextParam cutoff { "Cutoff", FloatRange::withCentre (20, 20000, 1000), Settings {}.cutoff, "Hz", 0, TextParam::Off::atTop };
    TextParam emphasis { "Emphasis", { 0, 100 }, Settings {}.emphasis, "%" };
    TextParam follow { "Follow", { 0, 100 }, Settings {}.follow, "%" };
    TextParam open { "Open", { 0, 4 }, Settings {}.open, "oct", 1 };
};
struct OutputGroup : ParameterGroup
{
    OutputGroup() : ParameterGroup ("Output") { add (mix, output); }
    TextParam mix { "Mix", { 0, 100 }, Settings {}.mix, "%" };
    TextParam output { "Output", { -18, 12 }, Settings {}.output, "dB", 1 };
};
struct DeepMorphParams : ParameterGroup
{
    DeepMorphParams() { add (cycles, shape, second, filter, output); }
    CyclesGroup cycles;
    ShapeGroup shape;
    SecondGroup second;
    FilterGroup filter;
    OutputGroup output;
};

// Where the cycles start, for the panel: the newest, written on the audio thread and read on the message thread
class CycleMarks
{
public:
    struct Mark { double at = 0; bool found = false, second = false; };   // `at`: on the sample taps' clock
    void add (double at, bool found, bool second) noexcept
    {
        const auto n = count.load (std::memory_order_relaxed);
        auto& s = slots[(size_t) (n % size)];
        s.at.store (at, std::memory_order_relaxed);
        s.kind.store ((found ? 1 : 0) + (second ? 2 : 0), std::memory_order_relaxed);
        count.store (n + 1, std::memory_order_release);
    }
    void newest (std::vector<Mark>& out, int wanted) const   // oldest first
    {
        const auto n = count.load (std::memory_order_acquire);
        out.clear();
        for (auto i = n - std::min<unsigned> (n, (unsigned) wanted); i != n; ++i)
        {
            const auto& s = slots[(size_t) (i % size)];
            const int kind = s.kind.load (std::memory_order_relaxed);
            out.push_back ({ s.at.load (std::memory_order_relaxed), (kind & 1) != 0, (kind & 2) != 0 });
        }
    }
private:
    static constexpr unsigned size = 1024;   // (far more than anyone asks for: the ones being read are never the ones being written)
    struct Slot { std::atomic<double> at { 0 }; std::atomic<int> kind { 0 }; };
    std::array<Slot, size> slots;
    std::atomic<unsigned> count { 0 };
};

// What a song keeps beside the parameters: the preset its settings came from
struct DeepMorphState : State<DeepMorphParams>
{
    bool presetIsUser = false;
    std::string presetName = "Init";
    void reflect (Miro::Reflector& ref) override
    {
        State::reflect (ref);
        ref["presetIsUser"](presetIsUser);
        ref["presetName"](presetName);
    }
};

class DeepMorphPlugin : public StatePlugin<DeepMorphState>, public ny::HostLatencyTarget
{
public:
    DeepMorphPlugin();
    std::string_view name() const override { return "DeepMorph"; }
    BusLayout getBusLayout() const override;
    bool acceptsLayout (const BusLayout& proposed) const override;
    void prepare (const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process (ProcessContext& context) noexcept override;
    int tailSamples() const noexcept override { return (int) (0.5 * rate); }
    OwningPointer<Editor> createEditor() override;   // DeepMorph's panel (DeepMorphEditor.cpp)
    DeepMorphParams& parameters() { return state.params; }

    // Presets: the factory ones are the host's programs too. A preset sets every parameter. (Message thread.)
    int numPrograms() const override { return (int) factoryPresets().size(); }
    std::string programName (int index) const override;
    int currentProgram() const override { return program; }
    void setCurrentProgram (int index) override;
    void loadState (std::string_view data, StateContext context) override;
    void loadParameters (std::string_view data, StateContext context) override;
    void loadStateExceptParameters (std::string_view data, StateContext context) override;
    using Values = std::vector<std::pair<std::string, float>>;   // "Shape/Width", 50
    static Values valuesOf (const Settings&);
    static Settings settingsOf (const Values&);                  // (what they don't name: as in Settings {})
    struct PresetSource { bool user = false; std::string name; };
    PresetSource presetSource() const { return { state.presetIsUser, state.presetName }; }
    // the panel's way: every parameter with a host gesture (automation and undo see it), and where it came from
    void choosePreset (const Settings&, const PresetSource&);
    bool equals (const Settings&) const;                         // are these the settings now?
    Settings settings() const;
    float cycleSamples() const { return engine.shownCycle(); }   // 0: no cycles now
    double sampleRate() const { return rate; }

    // what the panel shows: the highest sample in and out since last asked (linear), how loud both are
    float takeInputPeak() noexcept { return inPeak.exchange (0.0f); }
    float takeOutputPeak() noexcept { return outPeak.exchange (0.0f); }
    // the sound before and after DeepMorph, for the panel's picture, and where its cycles start
    fx::SampleTap before, after;
    CycleMarks marks;
    static constexpr int tapSize = 1 << 17;
    // how long after DeepMorph has a block it is heard: the panel's live displays wait as long. The host says how far it holds
    // the tracks back for slower plug-ins (its delay compensation)
    ny::HeardClock heardClock;
    void hostLatency (double seconds) noexcept override { heardClock.hostSays (seconds); }            // (an Audio Unit's host)
    void hostLatencySamples (double samples) noexcept override { heardClock.hostSaysSamples (samples); }   // (a VST3's)
    // the sound played so far, in seconds: stands still while the music app is stopped (it stops calling process())
    double secondsPlayed() const noexcept { return (double) framesPlayed.load (std::memory_order_relaxed) / rate; }
    const fx::LoudnessMeter& inputLoudness() const { return inLoudness; }
    const fx::LoudnessMeter& outputLoudness() const { return outLoudness; }

private:
    fx::cycleshaper::Engine engine;
    double tapAhead = 0;   // the taps' clock, less the engine's
    int program = 0;
    int matchingProgram() const;   // the factory preset the settings equal now, else -1
    void programFromState();
    Parameter& parameter (const std::string& path);
    fx::LoudnessMeter inLoudness, outLoudness;
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
    std::atomic<long long> framesPlayed { 0 };
    double rate = 48000.0;
};
} // namespace deepmorph
