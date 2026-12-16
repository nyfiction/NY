// Ox as an Audio Unit (makeasound): the parameters, the buses (main in / out, mono or stereo, and a sidechain input),
// and the strip (Strip.h) doing the sound. Identity: "NY: Ox", aufx Oxst NYsy (describeModule in OxPlugin.cpp).
//
// The parameters are made from the EffectsCore effects' own settings (sections(): which ones each section shows),
// under a group per section: "Compressor/Threshold". Those ids are what songs keep: never rename a section, never
// remove a parameter (EffectsCore never renames its settings either).
#pragma once

#include "Strip.h"
#include "Quick.h"
#include "Presets.h"
#include <atomic>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace ox::plugin
{
using namespace MakeASound;

// A float parameter that reads as the effect writes its value ("-18.0 dB", "4.0:1", "150 Hz")
class SpecParam : public FloatParam
{
public:
    SpecParam (const fx::ParamSpec& s, ParameterOptions options);
    std::string valueToText (float plain) const override;
private:
    fx::ParamSpec spec;
    static FloatRange rangeOf (const fx::ParamSpec& s);
};

// One section's group: On, then the effect's settings it shows
struct SectionGroup : ParameterGroup
{
    SectionGroup (Section s);
    Section section;
    BoolParam on;
    std::vector<std::unique_ptr<Parameter>> owned;
    std::vector<std::pair<Parameter*, int>> settings;   // (parameter, the effect's parameter index)
    std::vector<int> quickSlots;                         // per setting: its place in quickValues(), -1 if Voice leaves it
    int onQuickSlot = -1;
    std::unique_ptr<ChoiceParam> eqChannels;            // the EQ's group only
};

struct InputGroup : ParameterGroup
{
    InputGroup() : ParameterGroup ("Input") { add (trim, polarity); }
    DecibelParam trim { "Trim", -24.0f, 24.0f, 0.0f, { .versionHint = 1 } };
    BoolParam polarity { "Polarity invert", false, { .versionHint = 1 } };
};

struct RoutingGroup : ParameterGroup
{
    RoutingGroup() : ParameterGroup ("Routing") { add (order); }
    ChoiceParam order { "Order", { "EQ > Compressor", "Compressor > EQ" }, 0, { .versionHint = 1 } };
};

struct OutputGroup : ParameterGroup
{
    OutputGroup() : ParameterGroup ("Output") { add (width, level, levelMode, lift); }
    FloatParam width { "Width", FloatRange { 0.0f, 200.0f }, 100.0f, { .label = "%", .versionHint = 1 } };
    DecibelParam level { "Level", -24.0f, 12.0f, 0.0f, { .versionHint = 1 } };
    // 0.10.0 (the owner): the header's LEVEL switch. Match: the presets keep a track's loudness (Ox's rule since 0.5.0);
    // Lift: Lift's gain on top, a fixed gain after the compressor as a console strip's own output gain, so how much
    // louder a track gets depends on how hard it is compressed (the presets fitted to the reference strip carry its
    // lift). Match by default: saved songs keep their sound.
    ChoiceParam levelMode { "Level mode", { "Match", "Lift" }, 0, { .versionHint = 3 } };
    DecibelParam lift { "Lift", 0.0f, 12.0f, 3.0f, { .versionHint = 3 } };
    float liftDb() const { return levelMode.getIndex() == 1 ? lift.decibels() : 0.0f; }
};

// A Voice fader in dB ("Off" at the bottom of GATE and COMP)
class QuickDbParam : public FloatParam
{
public:
    QuickDbParam (std::string_view name, float min, float max, float def, bool offAtMin)
        : FloatParam (name, FloatRange { min, max }, def, { .label = "dB", .versionHint = 2 }), offAtMinimum (offAtMin) {}
    std::string valueToText (float plain) const override;
private:
    bool offAtMinimum;
};

// Quick mode (Quick.h): added in 0.4.0, so versionHint 2 (Logic's parameter numbers of 0.3 stay)
struct QuickGroup : ParameterGroup
{
    QuickGroup() : ParameterGroup ("Quick") { add (on, mode, gate, comp, gain, speed, limiter, key, duck); }
    BoolParam on { "On", false, { .versionHint = 2 } };
    ChoiceParam mode { "Mode", { "Voice", "Guitars", "Drums", "Bass", "Mix" }, 0, { .versionHint = 2 } };   // (quickModeNames; songs save the name)
    QuickDbParam gate { "Gate", quickGateOffDb, quickGateMaxDb, quickGateOffDb, true };
    QuickDbParam comp { "Comp", 0.0f, quickCompMaxDb, 6.0f, true };
    QuickDbParam gain { "Gain", quickGainMinDb, quickGainMaxDb, 0.0f, false };
    // 0.10.0 (the owner's choice of option B): how quickly COMP grabs; Normal is each mode's timing as before
    ChoiceParam speed { "Speed", { "Fast", "Normal", "Slow" }, 1, { .versionHint = 3 } };
    // 0.12.0 (the owner): the limiter's latency mode in Quick (Zero: as before, no delay)
    ChoiceParam limiter { "Limiter", { "Zero (no delay)", "Fast (0.4 ms)", "Brickwall (true peak)" }, 0, { .versionHint = 4 } };
    // 0.12.1 (the owner): COMP KEY, what COMP listens to (Auto: the mode's own sidechain high-pass, as before)
    ChoiceParam key { "Comp key", { "Auto", "Above 125 Hz", "Above 250 Hz", "Above 500 Hz" }, 0, { .versionHint = 5 } };
    // 0.14.0 (the owner): DUCK, the Duck section while Quick is on (quickDuckDb)
    ChoiceParam duck { "Duck", { "Off", "3 dB", "6 dB", "9 dB" }, 0, { .versionHint = 6 } };
    // the faders as set (no lift: what EDIT IN FULL copies; the plug-in adds the LEVEL switch's lift: quickFaders())
    QuickFaders faders() const
    { return { (QuickMode) mode.getIndex(), gate.get(), comp.get(), gain.get(), (QuickSpeed) speed.getIndex(), 0.0f, (QuickLimiter) limiter.getIndex(), (QuickKey) key.getIndex(),
               quickDuckDb[(size_t) std::clamp (duck.getIndex(), 0, 3)] }; }
};

// Panel settings: saved with the song, not automatable (the host never shows them)
struct PanelGroup : ParameterGroup
{
    PanelGroup() : ParameterGroup ("Panel") { add (analyser, quickPanel); }
    ChoiceParam analyser { "Analyser", { "Before + after", "After", "Before", "Off" }, 0, { .automatable = false, .versionHint = 1 } };
    BoolParam quickPanel { "Quick panel", false, { .automatable = false, .versionHint = 2 } };   // the QUICK column shown (0.13.0, the owner: hidden when Ox opens; songs keep theirs)
};

struct OxParams : ParameterGroup
{
    OxParams();
    InputGroup input;
    std::vector<std::unique_ptr<SectionGroup>> sectionGroups;   // in sections() order
    RoutingGroup routing;
    OutputGroup output;
    QuickGroup quick;
    PanelGroup panel;
};

// What a song keeps beside the parameters: the preset its settings came from (0.14.1, the owner: a reopened song shows
// "<preset> *" once changed, not "Custom settings"). A factory preset's or a user preset's name; "" none.
struct OxState : State<OxParams>
{
    bool presetIsUser = false;
    std::string presetName;
    void reflect (Miro::Reflector& ref) override
    {
        State::reflect (ref);
        ref["presetIsUser"](presetIsUser);
        ref["presetName"](presetName);
    }
};

class OxPlugin : public StatePlugin<OxState>
{
public:
    // liteEdition: OxLite (0.9.0): the same sound and parameters (presets move between the two), Quick always on,
    // its own factory presets, a panel with only Quick and live displays
    explicit OxPlugin (bool liteEdition = false);
    std::string_view name() const override { return lite ? "OxLite" : "Ox"; }
    bool isLite() const noexcept { return lite; }
    const std::vector<Preset>& presetList() const { return lite ? litePresets() : factoryPresets(); }
    BusLayout getBusLayout() const override;
    bool acceptsLayout (const BusLayout& proposed) const override;
    void prepare (const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process (ProcessContext& context) noexcept override;
    int latencySamples() const noexcept override;
    int maxLatencySamples() const noexcept override;
    bool takeLatencyChanged() noexcept override;
    OwningPointer<Editor> createEditor() override;   // Ox's panel (OxEditor.cpp)

    // Factory presets (Presets.cpp): the host's preset menu
    int numPrograms() const override { return (int) presetList().size(); }
    std::string programName (int index) const override;
    int currentProgram() const override { return program; }
    void setCurrentProgram (int index) override;

    // Presets as values: every parameter a preset holds (not Panel/*, not Bypass), and what a preset sets them all
    // to (its values, the rest at their defaults). The panel applies them with host gestures.
    std::vector<std::pair<std::string, float>> presetValues() const;
    std::map<std::string, float> targetsOf (const std::vector<std::pair<std::string, float>>& values) const;
    std::map<std::string, float> targetsOfFactory (int index) const;
    void noteProgram (int index) { program = index; }   // the panel chose a factory preset (-1: a user preset)
    // The preset the settings came from, as the song keeps it (message thread; the host is told the song changed)
    struct PresetSource { bool user = false; std::string name; };
    PresetSource presetSource() const { return { state.presetIsUser, state.presetName }; }
    void notePresetSource (const PresetSource& source);
    int programNamed (std::string_view presetName) const;   // a factory preset's index by name, else -1
    int loadCount() const noexcept { return loads.load(); }   // a restore happened (the panel takes its preset again)
    // A state the host restores (a song, undo, a VST3 host's state round trip) brings back the factory preset its
    // values equal, as the program (0.11.0; the VST3 validator checks the program parameter survives a restore)
    void loadState (std::string_view data, StateContext context) override;
    void loadParameters (std::string_view data, StateContext context) override;
    void loadStateExceptParameters (std::string_view data, StateContext context) override;
    int matchingProgram();   // the first factory preset the parameters equal now, else -1
    static bool inPresets (std::string_view path) { return ! path.starts_with ("Panel/") && path != "Bypass"; }

    Strip& strip() { return sound; }   // (tests, and later the panel's meters)
    void applyParameters() noexcept;   // the parameters into the strip (each block; tests)

    // Quick mode: on, and what a parameter is now (Quick's value for one it sets while on, else its own)
    bool quickActive() const noexcept { return lite || params.quick.on.isOn(); }
    // Quick's faders as the sound uses them: with the LEVEL switch's lift (into the limiter: Quick never clips)
    QuickFaders quickFaders() const noexcept { auto f = params.quick.faders(); f.liftDb = params.output.liftDb(); return f; }
    float effectiveValue (const Parameter& param, int quickSlot) const noexcept;
    float quickValue (int quickSlot) const noexcept;

private:
    Strip sound;
    int maxBlock = 512;
    double rate = 48000.0;
    // the latency, worked out from the parameters by copies of the two effects that delay the sound (set and asked on
    // the message thread; never processed)
    mutable std::unique_ptr<fx::Effect> filtersProbe, limiterProbe;
    int reportedLatency = 0;
    int program = -1;
    bool lite = false;
    std::atomic<int> loads { 0 };
    bool equalsProgram (int index, const std::map<std::string, Parameter*>& byId) const;
    void programFromState();   // after a restore: the kept factory preset if the values still equal it, else a match
};
} // namespace ox::plugin
