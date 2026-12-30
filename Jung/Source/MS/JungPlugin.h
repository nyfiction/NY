// Jung, the Audio Unit (1.1.0): the plug-in shell around Jung's engine (JungEngine.h), on makeasound: "NY: Jung",
// aumu Jung NYsy, bundle com.ny.jung, the identities every song names. Its window is Jung's own, on eacp
// (Source/Window/JungWindow.h); every change made in it is told to the host as a gesture (automation records it).
//
// What carries over from the JUCE build (0.1.0-1.0.2), so songs open as they were:
//   - every parameter: the same ids, names, units, ranges, defaults, order and groups (Engine/ParamTable.h), the host
//     ids JUCE made from them (IdScheme::JUCE, each one's own id hashed), every one added in "release 1"
//   - the 9 stereo outputs: Main and Out 2..Out 9; the OUTPUTS switch decides Stereo or Multi, as since 0.23.0
//   - the factory presets, by index
//   - a song saved by the JUCE build loads as it is: its state (Jung's own "VC2!" document) goes straight to the engine
// Its own saved state is a small JSON document holding the engine's state (the same document, packed).
// (Until 1.1.0 this was "Jung Next", aumu Jnxt NYsy, a test identity beside the JUCE build.)

#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include "../JungEngine.h"

#include <memory>
#include <vector>

// 1.11.0: the same shell makes both plug-ins: Jung, and JungBass (aumu JnBs NYsy, com.ny.jungbass), its bass alone, played
// note by note, with a side chain for DUCK. The build says which.
#ifndef JUNG_BASS_PLUGIN
 #define JUNG_BASS_PLUGIN 0
#endif

namespace eacp::Threads { class Timer; }

namespace jung::ms
{
namespace MS = MakeASound;
inline constexpr bool isJungBass = JUNG_BASS_PLUGIN != 0;
inline constexpr const char* productName = isJungBass ? "JungBass" : "Jung";

// One parameter of the table, as the host sees it. Its values follow the table's arithmetic exactly (the JUCE build's).
class TableParam final : public MS::Parameter
{
public:
    TableParam (int index, const params::Info& info, std::string_view shownName);

    float minValue() const noexcept override { return info.range.start; }
    float maxValue() const noexcept override { return info.range.end; }
    float defaultValue() const noexcept override { return info.defaultValue; }
    int numSteps() const noexcept override;   // makeasound counts the steps between values (JUCE counts the values)
    bool isDiscrete() const noexcept override;
    bool isBoolean() const noexcept override { return info.kind == params::Kind::toggle; }
    void setValue (float plain) noexcept override;
    float getValue() const noexcept override { return real.load (std::memory_order_relaxed); }
    float toNormalized (float plain) const noexcept override { return info.toNormalised (plain); }
    float toPlain (float normalized) const noexcept override { return info.fromNormalised (normalized); }
    Curve curve() const noexcept override { return info.range.skew != 1.0f ? Curve::Other : Curve::Linear; }
    std::string valueToText (float plain) const override { return info.textFor (plain); }
    float textToValue (std::string_view text) const override;

    const std::atomic<float>* realValue() const noexcept { return &real; }

private:
    const params::Info& info;
    std::atomic<float> real;
};

// The parameters in the table's order and groups (the top level, then "voice1".."voice8", then "bass").
class Params final : public MS::ParameterGroup
{
public:
    Params();
    TableParam& at (int index) { return *all[(size_t) index]; }

private:
    std::vector<std::unique_ptr<TableParam>> all;
    std::vector<std::unique_ptr<MS::ParameterGroup>> groups;
};

class JungPlugin final : public MS::Plugin, public ny::HostLatencyTarget
{
public:
    JungPlugin();
    ~JungPlugin() override;

    std::string_view name() const override { return productName; }
    MS::BusLayout getBusLayout() const override;
    bool acceptsLayout (const MS::BusLayout& proposed) const override;

    void prepare (const MS::ProcessSpec& spec) override;
    void reset() noexcept override {}
    void process (MS::ProcessContext& context) noexcept override;
    int tailSamples() const noexcept override { return (int) (4.0 * (sampleRate > 0.0 ? sampleRate : 48000.0)); }

    int numPrograms() const override { return engine.numPrograms(); }
    std::string programName (int index) const override { return engine.programName (index); }
    int currentProgram() const override { return engine.currentProgram(); }
    void setCurrentProgram (int index) override { engine.selectProgram (index); }

    std::string saveState (MS::StateContext context) override;
    void loadState (std::string_view data, MS::StateContext context) override;
    void loadParameters (std::string_view, MS::StateContext) override {}   // all of it in loadState (message thread)
    bool loadForeignState (const MS::ForeignState& state) override;

    JungEngine& getEngine() { return engine; }
    // 1.5.2: the host's own figure for when this track is heard (its delay compensation and the device)
    void hostLatency (double seconds) noexcept override { engine.heardClock.hostSays (seconds); }
    // (HeardTime 1.2.0) the VST3 host's figure for the main output, in samples (0 or never called: as before)
    void hostLatencySamples (double samples) noexcept override { engine.heardClock.hostSaysSamples (samples); }
    MS::OwningPointer<MS::Editor> createEditor() override;
    // A parameter gesture from Jung's window, told to the host (index = the table's)
    void beginEdit (int index);
    void edited (int index, float normalised);
    void endEdit (int index);

private:
    struct Port final : ParamPort
    {
        explicit Port (JungPlugin& o) : owner (o) {}
        JungPlugin& owner;
        const std::atomic<float>* realValue (int index) const override { return owner.params.at (index).realValue(); }
        float normalised (int index) const override { return owner.params.at (index).getNormalized(); }
        void setNormalised (int index, float value) override;
    };

    Params params;
    Port port { *this };
    JungEngine engine { port, isJungBass };
    std::unique_ptr<eacp::Threads::Timer> timer;
    std::atomic<bool> parametersMoved { false };   // the engine set parameters: tell the host (tick)
    std::vector<MidiEvent> blockMidi;
    std::vector<float*> channelPointers;
    std::vector<float> silentScratch;
    double sampleRate = 0.0;
};
} // namespace jung::ms
