// Chop's plug-in shell (2.0.0, makeasound): the AU and the Standalone around the Engine.
//
// The parameters come from Source/Engine/Parameters.h, declared under makeasound's IdScheme::JUCE (the id scheme Chop's
// songs were made with from 0.16.0 to 1.2.0: the same host ids, order and 0..1 values), so a song's automation and
// parameters keep their meaning. The state is makeasound's JSON (the parameters + the song's recording and preset); a
// song saved by Chop 0.16.0-1.2.0 (its binary XML) is read by loadLegacy.

#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <eacp/Core/Threads/Timer.h>
#include "../Engine/Engine.h"
#include "../Gui/Player.h"
#include <HeardTime/HeardTime.h>
#include <memory>
#include <vector>

namespace sc
{
namespace MS = MakeASound;

// A 0..1 value shown as a whole percentage (the effects' knobs)
struct PercentParam : MS::FloatParam
{
    using MS::FloatParam::FloatParam;
    std::string valueToText (float plain) const override { return std::to_string ((int) std::lround (plain * 100.0f)); }
};

struct ChopParams : MS::ParameterGroup
{
    ChopParams();
    std::vector<std::unique_ptr<MS::Parameter>> all;   // by params::Id
};

struct ChopState : MS::State<ChopParams>
{
    std::string document, preset;   // the song's recording / preset (as songs have saved them since 0.16.0)
    void reflect (Miro::Reflector& ref) override
    {
        State::reflect (ref);
        ref["document"](document);
        ref["preset"](preset);
    }
};

// What only the Standalone app has (its MIDI inputs, its device, its window's title): set by the app (Source/Shell/App)
struct AppSide
{
    bool standalone = false;
    std::function<std::vector<gui::Player::MidiPort>()> midiInputs;
    std::function<std::string()> midiInput, deviceError;
    std::function<void (const std::string&)> setMidiInput, setTitle;
    std::function<void()> refreshMidi;
};

class ChopPlugin : public MS::StatePlugin<ChopState>, private Engine::Host, public gui::Player,
                         public ny::HostLatencyTarget
{
public:
    ChopPlugin();
    ~ChopPlugin() override;

    std::string_view name() const override { return "Chop"; }
    MS::BusLayout getBusLayout() const override { return MS::BusLayout::instrument(); }
    bool acceptsLayout (const MS::BusLayout& proposed) const override;
    void prepare (const MS::ProcessSpec&) override;
    void reset() noexcept override {}
    void process (MS::ProcessContext&) noexcept override;
    int tailSamples() const noexcept override { return (int) (chopEngine.tailSeconds() * rate); }

    int numPrograms() const override { return chopEngine.numPrograms(); }
    std::string programName (int i) const override { return chopEngine.programName (i); }
    int currentProgram() const override { return chopEngine.currentProgram(); }
    void setCurrentProgram (int i) override { chopEngine.setCurrentProgram (i); }

    void loadState (std::string_view data, MS::StateContext context) override;
    void loadStateExceptParameters (std::string_view data, MS::StateContext context) override;

    Engine& chop() { return chopEngine; }
    MS::OwningPointer<MS::Editor> createEditor() override;
    void setAppSide (AppSide a) { app = std::move (a); }

    // gui::Player (the window)
    Engine& engine() override { return chopEngine; }
    float param (params::Id) const override;
    void setParam (params::Id, float plain) override;
    void beginEdit (params::Id) override;
    void endEdit (params::Id) override;
    bool insideHost() const override { return ! app.standalone; }
    void updateHeardWait() override { heardWait = insideHost() ? heardClock.secondsToWait (rate, 1.0 / ticksPerSecond) : 0.0; }
    void hostLatency (double seconds) noexcept override { heardClock.hostSays (seconds); }   // the host's own figure (its delay compensation)
    void hostLatencySamples (double samples) noexcept override { heardClock.hostSaysSamples (samples); }   // VST3 hosts (HeardTime 1.2.0): the main output's figure; none or 0 = as before
    bool canChooseMidi() const override { return (bool) app.midiInputs; }
    std::vector<MidiPort> midiInputs() const override { return app.midiInputs ? app.midiInputs() : std::vector<MidiPort> {}; }
    std::string midiInput() const override { return app.midiInput ? app.midiInput() : std::string ("*"); }
    void setMidiInput (const std::string& w) override { if (app.setMidiInput) app.setMidiInput (w); }
    void refreshMidi() override { if (app.refreshMidi) app.refreshMidi(); }
    std::string deviceError() const override { return app.deviceError ? app.deviceError() : std::string(); }
    void setTitle (const std::string& t) override { if (app.setTitle) app.setTitle (t); }
    int openEditors = 0;
    void renderedForTest (int frames) { heardClock.rendered (frames); }   // (as a host's block would; --host-keys-check)

protected:
    bool loadLegacy (const MS::ForeignState&) override;   // a song saved by Chop 0.16.0-1.2.0
    // 2.20.0: the engine's preset into the state first (a VST3 host's program pick, read back and saved at once)
    std::string saveState (MS::StateContext context) override { publishSong(); return StatePlugin::saveState (context); }

private:
    // Engine::Host (param / setParam: above)
    void post (std::function<void()>) override;
    bool onMessageThread() const override;
    void presetsChanged() override {}
    bool editorOpen() const override { return openEditors > 0; }
    int indexOf (params::Id) const;

    void restoreSong();        // the state's recording / preset into the engine
    void publishSong();        // the engine's recording / preset into the state (when they changed)

    double rate = 48000.0;
    ny::HeardClock heardClock;   // 2.21.2: how long until a processed block is heard
    std::vector<Engine::Midi> midiIn;
    AppSide app;
    Engine chopEngine { *this };
    std::unique_ptr<eacp::Threads::Timer> idle;
};
} // namespace sc
