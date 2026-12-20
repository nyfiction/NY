// Mug Synth on makeasound (1.2.0, step 2 of the move off JUCE): the plug-in shell around the same engine as the JUCE
// build (Engine.h). For now a TEST-ONLY Audio Unit beside the real one: its own code (Mug2) and name, so both can be
// installed at once. It takes the real identity (aumu Mug1 NYsy) once it has Mug's own editor (step 4); until then
// makeasound shows its generic parameter editor.
//
// What it keeps from the JUCE build, so songs and presets carry over:
//   - every parameter: the same ids, ranges, defaults and order (ParamSpecs.h), host ids as JUCE made them
//     (IdScheme::JUCE), every one added in "release 1" (versionHint 1)
//   - the factory presets, by index
//   - a song saved by the JUCE build loads: its parameter tree (with the pre-0.24.0 migration), its preset index and
//     User preset name
// Its own saved state is makeasound's JSON: the parameters, `preset` and `userPreset`.

#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include "../Engine.h"
#include <HeardTime/HeardTime.h>
#include "../ParamSpecs.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace mug::ms
{
namespace MS = MakeASound;

// Every parameter of ParamSpecs.h, made in its order.
class Params : public MS::ParameterGroup
{
public:
    Params();

    MS::Parameter* find (std::string_view id) const;
    const std::vector<std::unique_ptr<MS::Parameter>>& all() const { return owned; }

private:
    std::vector<std::unique_ptr<MS::Parameter>> owned;
    std::map<std::string, MS::Parameter*, std::less<>> byId;
};

// The saved state: the parameters plus which preset the sound came from.
struct MugState : MS::State<Params>
{
    int preset = 0;              // the factory preset index (shown in the preset box)
    std::string userPreset;      // a User preset's name, empty when the sound came from a factory preset

    void reflect (Miro::Reflector& ref) override;
};

class MugSynthMS : public MS::StatePlugin<MugState>, public ny::HostLatencyTarget
{
public:
    MugSynthMS();

    std::string_view name() const override { return "Mug Synth"; }
    MS::BusLayout getBusLayout() const override { return MS::BusLayout::instrument(); }

    void prepare (const MS::ProcessSpec& spec) override;
    void reset() noexcept override;
    void process (MS::ProcessContext& context) noexcept override;
    int tailSamples() const noexcept override { return (int) (10.0 * sampleRate); }   // release + delay + reverb

    // The factory presets (Presets.h), by index.
    int numPrograms() const override;
    std::string programName (int index) const override;
    int currentProgram() const override { return state.preset; }
    void setCurrentProgram (int index) override;

    Engine& getEngine() { return engine; }   // the panel and the test tool read its displays
    ny::HeardClock heardClock;   // 1.5.1: how long after Mug makes a block it is heard; the panel's displays wait as long
    void hostLatency (double seconds) noexcept override { heardClock.hostSays (seconds); }   // the host's own figure (AU)
    double currentSampleRate() const { return sampleRate; }

    // The panel (1.4.0: Mug's own editor, MugEditorMS.h).
    MS::OwningPointer<MS::Editor> createEditor() override;

    // User presets (UserPresetsMS.h). Message thread.
    const std::string& currentUserPreset() const { return state.userPreset; }
    bool loadUserPreset (const std::string& name);   // false if there is no such preset
    bool saveUserPreset (const std::string& name);   // the current settings under this name
    // 1.4.14: the User preset of this name was taken away (the browser's x): if it is the current one, the sound stays
    // and counts as changed from the factory preset it came from.
    void forgetUserPreset (const std::string& name);
    int browserAxis = 0;   // the preset browser's grouping (0 ROLE, 1 CHARACTER): kept while the plug-in lives
    // True when any parameter differs from the preset that was loaded (factory or User): SAVE / SAVE AS is enabled
    // only then. Moving a knob back makes it false again.
    bool isModifiedSincePresetLoad() const;

    void loadState (std::string_view data, MS::StateContext context) override;

protected:
    // A song or preset saved by the JUCE build (its APVTS tree, as XML).
    bool loadLegacy (const MS::ForeignState& foreign) override;

private:
    friend bool loadJuceState (MugSynthMS&, std::string_view);
    // What the loaded preset holds, as 0..1 values in parameter order (what "modified" compares against).
    std::vector<float> presetSnapshot;
    void snapshotFactory (int index);
    bool snapshotUser (const std::string& name);
    void settleUserPreset();   // after a load: keep the User preset name only if its file still exists

    Engine engine;
    std::vector<MidiEvent> blockMidi;   // the block's MIDI for the engine (reserved in prepare)
    double sampleRate = 44100.0;
};

// The JUCE build's saved state (copyXmlToBinary of its APVTS tree, root "MugSynth") applied to `plugin`: parameters,
// preset index and User preset name. Also what loadLegacy() does. False when the bytes are no such state.
bool loadJuceState (MugSynthMS& plugin, std::string_view bytes);

} // namespace mug::ms
