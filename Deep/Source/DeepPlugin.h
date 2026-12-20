// Deep as a plug-in (makeasound; Audio Unit on macOS, VST3 on Windows): BASS SHAPER: follows every note of a bass line
// and gives it what it lacks. The sound is Chain.h's, every effect in it EffectsCore's. Identity: "NY: Deep", aufx Deep NYsy. No
// latency.
//
// Parameter ids are what songs keep ("Bass/Sub", "Tone/Mud"): never rename a group or a parameter, never remove one; add
// new ones with a higher versionHint.
#pragma once

#include "Chain.h"
#include "Presets.h"
#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <HeardTime/HeardTime.h>
#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace deep
{
using namespace MakeASound;

// A float parameter that reads as it is spoken of ("67%", "-2.0 dB", "82 Hz", "off")
class TextParam : public FloatParam
{
public:
    TextParam (std::string_view name, float min, float max, float def, std::string unit, int decimals = 0, bool offAtZero = false);
    std::string valueToText (float plain) const override;
private:
    std::string unit;
    int decimals;
    bool offAtZero;
};

struct BassGroup : ParameterGroup
{
    BassGroup() : ParameterGroup ("Bass") { add (sub, boom, harmonics, smooth, octave, octaveFrom); }
    TextParam sub { "Sub", 0, 100, bassStart().sub, "%", 0, true };
    TextParam boom { "Boom", 0, 100, bassStart().boom, "%", 0, true };
    TextParam harmonics { "Harmonics", 0, 100, bassStart().harmonics, "%", 0, true };
    TextParam smooth { "Smooth", 0, 100, bassStart().smooth, "%", 0, true };
    TextParam octave { "Octave", 0, 100, bassStart().octave, "%", 0, true };
    TextParam octaveFrom { "Octave from", 82.4f, 200, bassStart().octaveFrom, "note" };   // (reads "E2  82 Hz")
};

struct ToneGroup : ParameterGroup
{
    ToneGroup() : ParameterGroup ("Tone") { add (tone, lowCut, mud, highs); }
    TextParam tone { "Tone", -9, 9, bassStart().tone, "dB", 1 };       // the mids against the bass
    TextParam lowCut { "Low cut", 20, 80, bassStart().lowCut, "Hz" };
    TextParam mud { "Mud", -9, 3, bassStart().mud, "dB", 1 };
    TextParam highs { "Highs", -15, 6, bassStart().highs, "dB", 1 };
};

struct LevelGroup : ParameterGroup
{
    LevelGroup() : ParameterGroup ("Level") { add (even, output); }
    TextParam even { "Even notes", 0, 100, bassStart().even, "%", 0, true };
    TextParam output { "Output", -18, 12, bassStart().output, "dB", 1 };
};

struct DeepParams : ParameterGroup
{
    DeepParams() { add (bass, tone, level); }
    BassGroup bass;
    ToneGroup tone;
    LevelGroup level;
};

// What a song keeps beside the parameters: the preset its settings came from
struct DeepState : State<DeepParams>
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

class DeepPlugin : public StatePlugin<DeepState>, public ny::HostLatencyTarget
{
public:
    DeepPlugin();
    std::string_view name() const override { return "Deep"; }
    BusLayout getBusLayout() const override;
    bool acceptsLayout (const BusLayout& proposed) const override;
    void prepare (const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process (ProcessContext& context) noexcept override;
    int tailSamples() const noexcept override { return (int) (0.5 * rate); }
    OwningPointer<Editor> createEditor() override;   // Deep's panel (DeepEditor.cpp)
    DeepParams& parameters() { return state.params; }

    // Presets: the factory ones are the host's programs too. A preset sets every parameter. (Message thread.)
    int numPrograms() const override { return (int) factoryPresets().size(); }
    std::string programName (int index) const override;
    int currentProgram() const override { return program; }
    void setCurrentProgram (int index) override;
    void loadState (std::string_view data, StateContext context) override;
    void loadParameters (std::string_view data, StateContext context) override;
    void loadStateExceptParameters (std::string_view data, StateContext context) override;
    using Values = std::vector<std::pair<std::string, float>>;   // "Bass/Sub", 67
    static Values valuesOf (const Settings&);
    static Settings settingsOf (const Values&);                  // (what they don't name: as in the sung-bass start, Settings {})
    struct PresetSource { bool user = false; std::string name; };
    PresetSource presetSource() const { return { state.presetIsUser, state.presetName }; }
    // the panel's way: every parameter with a host gesture (automation and undo see it), and where it came from
    void choosePreset (const Settings&, const PresetSource&);
    bool equals (const Settings&) const;                         // are these the settings now?
    Settings settings() const;
    Chain& sound() { return chain; }
    double sampleRate() const { return rate; }

    // what the panel shows: the highest sample in and out since last asked (linear), how loud both are
    float takeInputPeak() noexcept { return inPeak.exchange (0.0f); }
    float takeOutputPeak() noexcept { return outPeak.exchange (0.0f); }
    // the sound before and after Deep, for the panel's spectrum
    fx::SampleTap before, after;
    static constexpr int tapSize = 1 << 16;
    // how long after Deep has a block it is heard: the panel's live displays wait as long. The host says how far it holds
    // the tracks back for slower plug-ins (its delay compensation)
    ny::HeardClock heardClock;
    void hostLatency (double seconds) noexcept override { heardClock.hostSays (seconds); }            // (an Audio Unit's host)
    void hostLatencySamples (double samples) noexcept override { heardClock.hostSaysSamples (samples); }   // (a VST3's)
    // the sound played so far, in seconds: stands still while the music app is stopped (it stops calling process())
    double secondsPlayed() const noexcept { return (double) framesPlayed.load (std::memory_order_relaxed) / rate; }
    const fx::LoudnessMeter& inputLoudness() const { return inLoudness; }
    const fx::LoudnessMeter& outputLoudness() const { return outLoudness; }

private:
    Chain chain;
    int program = 0;
    int matchingProgram() const;   // the factory preset the settings equal now, else -1
    void programFromState();
    Parameter& parameter (const std::string& path);
    fx::LoudnessMeter inLoudness, outLoudness;
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
    std::atomic<long long> framesPlayed { 0 };
    double rate = 48000.0;
    int maxBlock = 512;
};
} // namespace deep
