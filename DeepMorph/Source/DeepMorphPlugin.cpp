#include "DeepMorphPlugin.h"
#include "DeepMorphEditor.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace deepmorph
{
TextParam::TextParam (std::string_view n, FloatRange range, float def, std::string u, int d, Off o, ParameterOptions options)
    : FloatParam (n, range, def, options), unit (std::move (u)), decimals (d), off (o) {}

std::string TextParam::valueToText (float plain) const
{
    if (off == Off::atBottom && plain < minValue() + 0.5f) return "off";
    if (off == Off::atTop && plain > 0.95f * maxValue()) return "off";
    char buf[32];
    if (unit == "Hz" && plain >= 999.5f) { std::snprintf (buf, sizeof (buf), "%.1f kHz", plain / 1000); return buf; }
    if (unit == "Hz" && decimals == 1 && plain < 0.995f) { std::snprintf (buf, sizeof (buf), "%.2f Hz", plain); return buf; }
    if (unit == "ms") { std::snprintf (buf, sizeof (buf), plain < 9.95f ? "%.1f ms" : "%.0f ms", plain); return buf; }
    if (unit == "deg") { std::snprintf (buf, sizeof (buf), "%s%.0f\xc2\xb0", plain >= 0.5f ? "+" : "", std::abs (plain) < 0.5f ? 0.0f : plain); return buf; }
    std::snprintf (buf, sizeof (buf), "%s%.*f", (unit == "dB" || unit == "oct") && plain > 0.05f ? "+" : "", decimals, std::abs (plain) < 0.05f ? 0.0f : plain);
    return std::string (buf) + (unit == "%" ? "" : " ") + unit;
}

DeepMorphPlugin::DeepMorphPlugin()
{
    before.prepare (tapSize);
    after.prepare (tapSize);
    shape1.prepare (tapSize);
    shape2.prepare (tapSize);
    engine.onCycleData = this;
    engine.onCycle = [] (void* p, double t, bool found, bool second)
    {
        auto& me = *(DeepMorphPlugin*) p;
        me.marks.add (t + me.tapAhead, found, second);
    };
    engine.set (settings());
}

BusLayout DeepMorphPlugin::getBusLayout() const
{
    auto layout = BusLayout {};
    layout.inputs.add ({ "Input", 2 });
    layout.outputs.add ({ "Output", 2 });
    return layout;
}

// mono or stereo, the same in and out
bool DeepMorphPlugin::acceptsLayout (const BusLayout& proposed) const
{
    if (proposed.inputs.size() != 1 || proposed.outputs.size() != 1) return false;
    if (! proposed.midiInputs.empty() || ! proposed.midiOutputs.empty()) return false;
    const int in = proposed.inputs[0].numChannels, out = proposed.outputs[0].numChannels;
    return in == out && in >= 1 && in <= 2;
}

// ------------------------------------------------------------------------------------------------ presets
namespace
{
// every setting with its parameter's path: a number, or a choice's place in its list
struct Field { const char* path; float Settings::* value; int Settings::* choice; };
constexpr Field fields[] {
    { "Cycles/Listen for", nullptr, &Settings::listen }, { "Cycles/Gate", &Settings::gate, nullptr },
    { "Shape/Shape", nullptr, &Settings::shape }, { "Shape/Width", &Settings::width, nullptr },
    { "Shape/Dynamics", &Settings::dynamics, nullptr }, { "Shape/Consonants", &Settings::consonants, nullptr },
    { "Every 2nd cycle/Octave", nullptr, &Settings::every }, { "Every 2nd cycle/Blend", &Settings::stretch, nullptr },
    { "Every 2nd cycle/How much", &Settings::howMuch, nullptr },
    { "Shape 2/Shape", nullptr, &Settings::shape2 }, { "Shape 2/Width", &Settings::width2, nullptr }, { "Shape 2/Phase", &Settings::phase, nullptr },
    { "Every 2nd cycle, shape 2/Octave", nullptr, &Settings::every2 }, { "Every 2nd cycle, shape 2/Blend", &Settings::stretch2, nullptr },
    { "Every 2nd cycle, shape 2/How much", &Settings::howMuch2, nullptr }, { "Shapes/Balance", &Settings::balance, nullptr },
    { "Filter/Cutoff", &Settings::cutoff, nullptr }, { "Filter/Emphasis", &Settings::emphasis, nullptr },
    { "Filter/Follow", &Settings::follow, nullptr }, { "Filter/Open", &Settings::open, nullptr },   // (Open: DEPTH on the panel)
    { "Filter/Attack", &Settings::attack, nullptr }, { "Filter/Decay", &Settings::decay, nullptr }, { "Filter/Sustain", &Settings::sustain, nullptr },
    { "Filter/Release", &Settings::release, nullptr }, { "Filter/Touch", &Settings::touch, nullptr },
    { "LFO/Shape", nullptr, &Settings::lfoShape }, { "LFO/Rate", &Settings::lfoRate, nullptr }, { "LFO/Delay", &Settings::lfoDelay, nullptr }, { "LFO/Amount", &Settings::lfoAmount, nullptr },
    { "LFO/Width 1", nullptr, &Settings::lfoWidth1 }, { "LFO/Width 2", nullptr, &Settings::lfoWidth2 }, { "LFO/Phase 2", nullptr, &Settings::lfoPhase2 },
    { "Output/Mix", &Settings::mix, nullptr }, { "Output/Output", &Settings::output, nullptr } };
float get (const Settings& s, const Field& f) { return f.value != nullptr ? s.*f.value : (float) (s.*f.choice); }
void put (Settings& s, const Field& f, float v) { if (f.value != nullptr) s.*f.value = v; else s.*f.choice = std::clamp ((int) std::lround (v), 0, 4); }
} // namespace

Settings DeepMorphPlugin::settings() const
{
    const auto& p = state.params;
    Settings s;
    s.listen = p.cycles.listen.getIndex();
    s.gate = p.cycles.gate.get();
    s.shape = p.shape.shape.getIndex();
    s.width = p.shape.width.get();
    s.dynamics = p.shape.dynamics.get();
    s.consonants = p.shape.consonants.get();
    s.every = p.second.octave.getIndex();
    s.stretch = p.second.blend.get();
    s.howMuch = p.second.howMuch.get();
    s.shape2 = p.shape2.shape.getIndex();
    s.width2 = p.shape2.width.get();
    s.phase = p.shape2.phase.get();
    s.every2 = p.second2.octave.getIndex();
    s.stretch2 = p.second2.blend.get();
    s.howMuch2 = p.second2.howMuch.get();
    s.balance = p.shapes.balance.get();
    s.cutoff = p.filter.cutoff.get();
    s.emphasis = p.filter.emphasis.get();
    s.follow = p.filter.follow.get();
    s.open = p.filter.depth.get();
    s.attack = p.filter.attack.get();
    s.decay = p.filter.decay.get();
    s.sustain = p.filter.sustain.get();
    s.release = p.filter.release.get();
    s.touch = p.filter.touch.get();
    s.lfoShape = p.lfo.shape.getIndex();
    s.lfoRate = p.lfo.rate.get();
    s.lfoDelay = p.lfo.delay.get();
    s.lfoAmount = p.lfo.amount.get();
    s.lfoWidth1 = p.lfo.width1.getIndex();
    s.lfoWidth2 = p.lfo.width2.getIndex();
    s.lfoPhase2 = p.lfo.phase2.getIndex();
    s.mix = p.output.mix.get();
    s.output = p.output.output.get();
    return s;
}

DeepMorphPlugin::Values DeepMorphPlugin::valuesOf (const Settings& s)
{
    Values v;
    for (const auto& f : fields) v.push_back ({ f.path, get (s, f) });
    return v;
}
Settings DeepMorphPlugin::settingsOf (const Values& values)
{
    Settings s;
    for (const auto& [path, value] : values)
        for (const auto& f : fields)
            if (path == f.path && std::isfinite (value)) put (s, f, value);
    return s;
}

Parameter& DeepMorphPlugin::parameter (const std::string& path)
{
    Parameter* found = nullptr;
    state.params.forEach ([&] (Parameter& p, std::string_view id, std::string_view, bool, bool, auto) { if (id == path) found = &p; });
    return found != nullptr ? *found : state.params.output.mix;   // (always found: DeepMorphTests checks every field's path)
}

bool DeepMorphPlugin::equals (const Settings& s) const
{
    const auto now = settings();
    for (const auto& f : fields)
        if (const float want = get (s, f); std::abs (get (now, f) - want) > std::max (0.01f, 0.0005f * std::abs (want))) return false;   // (a host keeps a value as 0..1: rounded)
    return true;
}

int DeepMorphPlugin::matchingProgram() const
{
    const auto& list = factoryPresets();
    for (int i = 0; i < (int) list.size(); ++i) if (equals (list[(size_t) i].settings)) return i;
    return -1;
}

std::string DeepMorphPlugin::programName (int index) const
{
    return index >= 0 && index < numPrograms() ? factoryPresets()[(size_t) index].name : std::string();
}

void DeepMorphPlugin::setCurrentProgram (int index)   // (the host's preset menu)
{
    if (index < 0 || index >= numPrograms()) return;
    for (const auto& [path, value] : valuesOf (factoryPresets()[(size_t) index].settings)) parameter (path).setValue (value);
    program = index;
    state.presetIsUser = false;
    state.presetName = programName (index);
    state.markChanged();
}

void DeepMorphPlugin::choosePreset (const Settings& s, const PresetSource& from)
{
    auto* host = hostEditListener();
    for (const auto& [path, value] : valuesOf (s))
    {
        auto& p = parameter (path);
        if (host) host->beginParameterEdit (p.index());
        p.setValue (std::clamp (value, p.minValue(), p.maxValue()));
        if (host) host->performParameterEdit (p.index(), p.getNormalized());
        if (host) host->endParameterEdit (p.index());
    }
    program = from.user ? -1 : matchingProgram();
    state.presetIsUser = from.user;
    state.presetName = from.name;
    state.markChanged();
}

// after a restore: the kept factory preset if the settings still equal it, else one they equal
void DeepMorphPlugin::programFromState()
{
    program = matchingProgram();
    if (! state.presetIsUser) state.presetName = std::string (nameNow (state.presetName));
    if (state.presetName.empty()) state.presetName = program >= 0 ? programName (program) : "";
}
void DeepMorphPlugin::loadState (std::string_view data, StateContext context) { StatePlugin::loadState (data, context); programFromState(); }
void DeepMorphPlugin::loadParameters (std::string_view data, StateContext context) { StatePlugin::loadParameters (data, context); program = matchingProgram(); }
void DeepMorphPlugin::loadStateExceptParameters (std::string_view data, StateContext context) { StatePlugin::loadStateExceptParameters (data, context); programFromState(); }

void DeepMorphPlugin::prepare (const ProcessSpec& spec)
{
    rate = spec.sampleRate;
    const int channels = std::max (1, spec.layout.getMainOutputChannels());
    engine.set (settings());
    engine.prepare (rate);
    alone1.assign ((size_t) std::max (64, spec.maxBlockSize), 0.0f);
    alone2 = alone1;
    inLoudness.prepare (rate, channels);
    outLoudness.prepare (rate, channels);
}

void DeepMorphPlugin::reset() noexcept
{
    engine.set (settings());
    engine.reset();
    inLoudness.reset();
    outLoudness.reset();
}

OwningPointer<Editor> DeepMorphPlugin::createEditor() { return EA::makeOwned<DeepMorphEditor> (*this); }

namespace
{
void notePeak (std::atomic<float>& held, const fx::Buffer& b) noexcept
{
    float p = held.load (std::memory_order_relaxed);
    for (int c = 0; c < b.numChannels(); ++c) p = std::max (p, b.peak (c, 0, b.numFrames()));
    held.store (p, std::memory_order_relaxed);   // (a reading the panel takes in between shows again: harmless)
}
} // namespace

void DeepMorphPlugin::process (ProcessContext& context) noexcept
{
    engine.set (settings());
    auto& out = context.mainOutput();
    const int n = out.getNumSamples(), ch = std::min (2, out.getNumChannels());
    if (ch <= 0 || n <= 0) return;
    heardClock.rendered (n);
    float* const* io = out.getChannelPointers();
    fx::Buffer audio (io, ch, 0, n);
    tapAhead = (double) before.written() - (double) engine.time();   // (before the push: this block's first sample, on both clocks)
    before.push (io[0], ch > 1 ? io[1] : nullptr, n);
    notePeak (inPeak, audio);
    inLoudness.process (audio);
    for (int from = 0; from < n;)
    {
        const int part = std::min (n - from, (int) alone1.size());
        float* here[2] { io[0] + from, io[ch - 1] + from };
        engine.showShapes (alone1.data(), alone2.data());
        engine.process (here, ch, part);
        shape1.push (alone1.data(), nullptr, part);
        shape2.push (alone2.data(), nullptr, part);
        from += part;
    }
    outLoudness.process (audio);
    notePeak (outPeak, audio);
    after.push (io[0], ch > 1 ? io[1] : nullptr, n);
    framesPlayed.fetch_add (n, std::memory_order_relaxed);
}
} // namespace deepmorph

namespace MakeASound
{
ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "NY";
    module.manufacturerCode = "NYsy";   // NY's : music apps list it under NY
    module.version = DEEPMORPH_VERSION_STRING;
    module.plugins.add ({ .name = "DeepMorph",
                          .version = DEEPMORPH_VERSION_STRING,
                          .category = Category::Effect,
                          .pluginCode = "DpMo",
                          .create = [] { return EA::makeOwned<deepmorph::DeepMorphPlugin>(); },
                          .auType = FourCC ("aufx") });
    return module;
}
} // namespace MakeASound
