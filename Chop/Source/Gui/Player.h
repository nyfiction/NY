// What Chop's window plays and sets (1.3.0, the window on eacp): the engine, and the host's parameters (a change from
// the window reaches the host, a slider's drag as one gesture). The plug-in shell implements it; the Standalone adds
// its audio device's state and its MIDI inputs (the AU has none: MIDI comes from the track).

#pragma once

#include "../Engine/Engine.h"
#include <string>
#include <vector>

namespace sc::gui
{
class Player
{
public:
    virtual ~Player() = default;

    virtual Engine& engine() = 0;
    virtual float param (params::Id) const = 0;               // its plain value
    virtual void setParam (params::Id, float plain) = 0;      // from the window (the host is told)
    virtual void beginEdit (params::Id) = 0;                  // a drag starts / ends: one gesture for the host
    virtual void endEdit (params::Id) = 0;
    virtual bool insideHost() const = 0;                      // the AU in a host (not the Standalone app)

    // 2.21.2: a music app processes ahead of what is heard, so the live displays hold their readings back this many
    // seconds (Libs/HeardTime: its blocks, the device, its delay compensation for slower tracks); 0 in the app, on the web and in the snapshot modes
    static constexpr int ticksPerSecond = 30;
    double heardWait = 0.0;
    virtual void updateHeardWait() {}                         // the window's timer, once per tick

    // the Standalone's
    struct MidiPort { std::string id, name; };
    virtual bool canChooseMidi() const { return false; }
    virtual std::vector<MidiPort> midiInputs() const { return {}; }
    virtual std::string midiInput() const { return "*"; }    // "*" every input, "" none, else a port's id
    virtual void setMidiInput (const std::string&) {}
    virtual void refreshMidi() {}                             // inputs plugged in or out
    virtual std::string deviceError() const { return {}; }
    virtual void setTitle (const std::string&) {}             // the window's title

    // --- what the window asks ---
    using Choice = Engine::Choice;
    static constexpr Choice generalInstrument = Engine::generalInstrument, bassInstrument = Engine::bassInstrument,
                            drumInstrument = Engine::drumInstrument, chordInstrument = Engine::chordInstrument;
    static constexpr int dynamicPlay = Engine::dynamicPlay, polyphonicVoices = Engine::polyphonicVoices;

    Engine& e() const { return const_cast<Player&> (*this).engine(); }
    Choice instrumentChoice() const { return e().instrumentChoice(); }
    void setInstrument (Choice c) { setParam (params::instrument, (float) c); }
    int kind() const { return (int) std::lround (param (params::kind)); }
    void setKind (int k) { setParam (params::kind, (float) k); }
    int pitchMode() const { return (int) std::lround (param (params::pitch)); }
    void setPitchMode (int m) { setParam (params::pitch, (float) m); }
    bool loop() const { return param (params::loop) >= 0.5f; }
    void setLoop (bool b) { setParam (params::loop, b ? 1.0f : 0.0f); }
    bool polyphonic() const { return (int) std::lround (param (params::poly)) == 1; }
    void setPolyphonic (bool b) { setParam (params::poly, b ? 1.0f : 0.0f); }
    bool octaveUp() const { return param (params::octaveUp) >= 0.5f; }
    void setOctaveUp (bool b) { setParam (params::octaveUp, b ? 1.0f : 0.0f); }
    // a parameter as 0..1 along its control (the sliders and knobs) and back
    float normal (params::Id p) const { return params::info (p).toNormal (param (p)); }
    void setNormal (params::Id p, float v) { setParam (p, params::info (p).fromNormal (v)); }
};
} // namespace sc::gui
