// An effect: a name, a list of parameters (atomic, so a window can change them while the audio thread previews),
// prepare / reset / process blocks in place, how long it keeps sounding after the input stops (its tail), and for
// EQs and filters its frequency response (for a curve in a window).
//
// Effects are found by name in a registry: EffectsCore's own (builtInEffects()) and any an app adds with
// addEffectResolver (Wuv adds its chains, Normalize, Room Tone Analysis and Audio Units). A new effect for the
// library: a class here (src/BuiltIns.cpp or a file of its own) plus a line in the list and in createBuiltIn.
#pragma once

#include "EffectsCore/Buffer.h"
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fx
{
struct ParamSpec
{
    std::string name, unit;
    float min = 0, max = 1, def = 0;
    float skewCentre = 0;              // a value shown in the middle of a slider (0 = linear)
    std::vector<std::string> choices;  // not empty: a choice (the value is the index)
    int decimals = 1;
};

class Effect
{
public:
    virtual ~Effect() = default;
    const std::string& name() const { return effectName; }
    const std::vector<ParamSpec>& params() const { return specs; }
    float get (int i) const { return values[(size_t) i].load(); }
    void set (int i, float v) { values[(size_t) i] = std::clamp (v, specs[(size_t) i].min, specs[(size_t) i].max); }
    void resetParams() { for (size_t i = 0; i < specs.size(); ++i) values[i] = specs[i].def; }
    void copyParamsFrom (const Effect& o) { for (size_t i = 0; i < specs.size() && i < o.specs.size(); ++i) values[i] = o.values[i].load(); }
    int paramIndex (const std::string& paramName) const;   // -1: none

    virtual void prepare (double sampleRate, int channels, int maxBlock) = 0;
    virtual void reset() = 0;
    virtual void process (Buffer& block) = 0;   // in place; any number of samples up to maxBlock
    virtual double tailSeconds() const { return 0.0; }
    // How many samples late the output is (a look-ahead limiter, an oversampled filter), for a host to line tracks
    // up; it may change with the settings (1.7.0)
    virtual int latencySamples() const { return 0; }
    // A dynamics effect's deepest gain since it was last asked (1 = it hasn't turned the sound down), for a meter; the
    // asking starts the next count. Others: always 1.
    virtual float takeLowestGain() { return 1.0f; }
    // Gain (linear) at freq, for a curve; < 0 when the effect has no fixed response
    virtual double magnitudeAt (double /*freq*/, double /*rate*/) const { return -1.0; }
    // An effect that does better on the whole selection at once than block by block (Pitch Shift: no delay, clean
    // ends) puts the result in `out` and returns true; renderEffect then uses that instead of process()
    virtual bool renderWhole (const Buffer& /*in*/, double /*rate*/, Buffer& /*out*/, bool /*withTail*/) const { return false; }
    // The name for an undo list (an app's chain gives its own name)
    virtual std::string displayName() const { return name(); }
    // Its values in a few words ("139 Hz, 48 dB/oct"); by default the first parameters
    virtual std::string summary() const;
    // How one parameter's value reads ("-18 dB", "4:1", "S-curve")
    std::string valueText (int index) const;
    // A line of explanation for its window (Noise Reduction: where its noise profile came from)
    virtual std::string note() const { return {}; }
    // Anything besides the parameters that a copy must take along (Noise Reduction: its noise profile)
    virtual void copyStateFrom (const Effect&) {}
    // Settings that aren't parameters, as text, for presets (a plug-in's own state); "" = none
    virtual std::string getState() const { return {}; }
    virtual void setState (const std::string&) {}

protected:
    Effect (std::string n, std::vector<ParamSpec> p) : effectName (std::move (n)), specs (std::move (p)), values (specs.size())
    {
        resetParams();
    }
    std::string effectName;
    std::vector<ParamSpec> specs;
    std::vector<std::atomic<float>> values;
};

// ------------------------------------------------------------------------------------------------ the registry
struct EffectInfo { std::string group, name; };
const std::vector<EffectInfo>& builtInEffects();    // EffectsCore's own, by group, in menu order
std::unique_ptr<Effect> createBuiltIn (const std::string& name);   // nullptr: not one of them

// An app's own effects: a resolver gets a name and returns the effect, or nullptr for names it doesn't know.
// Resolvers are asked in the order added, after the built-in effects.
using EffectResolver = std::function<std::unique_ptr<Effect> (const std::string& name)>;
void addEffectResolver (EffectResolver);
std::unique_ptr<Effect> createEffect (const std::string& name);    // built-in, else the resolvers
// A fresh copy with the same settings (an offline render uses its own; a preview keeps playing)
std::unique_ptr<Effect> cloneEffect (const Effect&);

// ------------------------------------------------------------------------------------------------ rendering
// Runs `input` (at `rate`) through a fresh copy of the effect. With tail the result is longer by the effect's tail
// (which ends early once it falls silent). The result goes into a buffer the caller provides: `output` is called once
// with the channels and the most samples needed and returns a Buffer (owning, or referring to the caller's memory) of
// that size; renderEffect returns how many samples it holds in the end (the rest can be dropped).
using OutputProvider = std::function<Buffer (int channels, int samples)>;
int renderEffect (const Effect&, const Buffer& input, double rate, bool withTail, const OutputProvider& output);
// The same into a new owning buffer
Buffer renderEffect (const Effect&, const Buffer& input, double rate, bool withTail);
} // namespace fx
