#include "DeepPlugin.h"
#include "DeepEditor.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace deep
{
TextParam::TextParam (std::string_view n, float min, float max, float def, std::string u, int d, bool off)
    : FloatParam (n, FloatRange { min, max }, def), unit (std::move (u)), decimals (d), offAtZero (off) {}

std::string TextParam::valueToText (float plain) const
{
    if (offAtZero && plain < 0.5f) return "off";
    char buf[32];
    if (unit == "note")
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int midi = (int) std::lround (69.0 + 12.0 * std::log2 (std::max (1.0f, plain) / 440.0));
        std::snprintf (buf, sizeof (buf), "%s%d  %.0f Hz", names[midi % 12], midi / 12 - 1, plain);
        return buf;
    }
    std::snprintf (buf, sizeof (buf), "%.*f", decimals, plain);
    return std::string (buf) + (unit == "%" ? "" : " ") + unit;
}

DeepPlugin::DeepPlugin()
{
    before.prepare (tapSize);
    after.prepare (tapSize);
    chain.apply (settings());
}

BusLayout DeepPlugin::getBusLayout() const
{
    auto layout = BusLayout {};
    layout.inputs.add ({ "Input", 2 });
    layout.outputs.add ({ "Output", 2 });
    return layout;
}

// mono or stereo, the same in and out
bool DeepPlugin::acceptsLayout (const BusLayout& proposed) const
{
    if (proposed.inputs.size() != 1 || proposed.outputs.size() != 1) return false;
    if (! proposed.midiInputs.empty() || ! proposed.midiOutputs.empty()) return false;
    const int in = proposed.inputs[0].numChannels, out = proposed.outputs[0].numChannels;
    return in == out && in >= 1 && in <= 2;
}

Settings DeepPlugin::settings() const
{
    const auto& p = state.params;
    Settings s;
    s.sub = p.bass.sub.get();
    s.boom = p.bass.boom.get();
    s.harmonics = p.bass.harmonics.get();
    s.smooth = p.bass.smooth.get();
    s.octave = p.bass.octave.get();
    s.octaveFrom = p.bass.octaveFrom.get();
    s.tone = p.tone.tone.get();
    s.lowCut = p.tone.lowCut.get();
    s.mud = p.tone.mud.get();
    s.highs = p.tone.highs.get();
    s.even = p.level.even.get();
    s.output = p.level.output.get();
    return s;
}

// ------------------------------------------------------------------------------------------------ presets
namespace
{
struct Field { const char* path; float Settings::* value; };
const std::vector<Field>& fields()
{
    static const std::vector<Field> list {
        { "Bass/Sub", &Settings::sub }, { "Bass/Boom", &Settings::boom }, { "Bass/Harmonics", &Settings::harmonics },
        { "Bass/Smooth", &Settings::smooth }, { "Bass/Octave", &Settings::octave }, { "Bass/Octave from", &Settings::octaveFrom },
        { "Tone/Tone", &Settings::tone }, { "Tone/Low cut", &Settings::lowCut }, { "Tone/Mud", &Settings::mud },
        { "Tone/Highs", &Settings::highs }, { "Level/Even notes", &Settings::even }, { "Level/Output", &Settings::output } };
    return list;
}
} // namespace

DeepPlugin::Values DeepPlugin::valuesOf (const Settings& s)
{
    Values v;
    for (const auto& f : fields()) v.push_back ({ f.path, s.*f.value });
    return v;
}
Settings DeepPlugin::settingsOf (const Values& values)
{
    Settings s;
    for (const auto& [path, value] : values)
        for (const auto& f : fields())
            if (path == f.path && std::isfinite (value)) s.*f.value = value;
    return s;
}

Parameter& DeepPlugin::parameter (const std::string& path)
{
    Parameter* found = nullptr;
    state.params.forEach ([&] (Parameter& p, std::string_view id, std::string_view, bool, bool, auto) { if (id == path) found = &p; });
    return found != nullptr ? *found : state.params.bass.sub;   // (always found: DeepTests checks every field's path)
}

bool DeepPlugin::equals (const Settings& s) const
{
    const auto now = settings();
    for (const auto& f : fields())
        if (std::abs (now.*f.value - s.*f.value) > 0.01f) return false;
    return true;
}

int DeepPlugin::matchingProgram() const
{
    const auto& list = factoryPresets();
    for (int i = 0; i < (int) list.size(); ++i) if (equals (list[(size_t) i].settings)) return i;
    return -1;
}

std::string DeepPlugin::programName (int index) const
{
    return index >= 0 && index < numPrograms() ? factoryPresets()[(size_t) index].name : std::string();
}

void DeepPlugin::setCurrentProgram (int index)   // (the host's preset menu)
{
    if (index < 0 || index >= numPrograms()) return;
    for (const auto& [path, value] : valuesOf (factoryPresets()[(size_t) index].settings)) parameter (path).setValue (value);
    program = index;
    state.presetIsUser = false;
    state.presetName = programName (index);
    state.markChanged();
}

void DeepPlugin::choosePreset (const Settings& s, const PresetSource& from)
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
void DeepPlugin::programFromState()
{
    // (0.9.2) Init was the sung-bass start until then: a song that kept it, unchanged, now finds it under its new name
    if (! state.presetIsUser && state.presetName == "Init" && ! equals (bassStart()) && equals (Settings {})) state.presetName = "Natural - Sung Start";
    program = matchingProgram();
    if (state.presetName.empty()) state.presetName = program >= 0 ? programName (program) : "";
}
void DeepPlugin::loadState (std::string_view data, StateContext context) { StatePlugin::loadState (data, context); programFromState(); }
void DeepPlugin::loadParameters (std::string_view data, StateContext context) { StatePlugin::loadParameters (data, context); program = matchingProgram(); }
void DeepPlugin::loadStateExceptParameters (std::string_view data, StateContext context) { StatePlugin::loadStateExceptParameters (data, context); programFromState(); }

void DeepPlugin::prepare (const ProcessSpec& spec)
{
    rate = spec.sampleRate;
    maxBlock = std::max (1, spec.maxBlockSize);
    chain.apply (settings());
    const int channels = std::max (1, spec.layout.getMainOutputChannels());
    chain.prepare (rate, channels, maxBlock);
    inLoudness.prepare (rate, channels);
    outLoudness.prepare (rate, channels);
}

void DeepPlugin::reset() noexcept
{
    chain.reset();
    inLoudness.reset();
    outLoudness.reset();
}

OwningPointer<Editor> DeepPlugin::createEditor() { return EA::makeOwned<DeepEditor> (*this); }

namespace
{
void notePeak (std::atomic<float>& held, const fx::Buffer& b) noexcept
{
    float p = held.load (std::memory_order_relaxed);
    for (int c = 0; c < b.numChannels(); ++c) p = std::max (p, b.peak (c, 0, b.numFrames()));
    held.store (p, std::memory_order_relaxed);   // (a reading the panel takes in between shows again: harmless)
}
} // namespace

void DeepPlugin::process (ProcessContext& context) noexcept
{
    chain.apply (settings());
    auto& out = context.mainOutput();
    const int n = out.getNumSamples(), ch = out.getNumChannels();
    if (ch <= 0 || n <= 0) return;
    heardClock.rendered (n);
    const float* left = out.getChannelPointers()[0];
    const float* right = ch > 1 ? out.getChannelPointers()[1] : nullptr;
    before.push (left, right, n);
    for (int pos = 0; pos < n; pos += maxBlock)   // (a host keeps to maxBlockSize; in pieces if not)
    {
        fx::Buffer audio (out.getChannelPointers(), ch, pos, std::min (maxBlock, n - pos));
        notePeak (inPeak, audio);
        inLoudness.process (audio);
        chain.process (audio);
        outLoudness.process (audio);
        notePeak (outPeak, audio);
    }
    after.push (left, right, n);
    framesPlayed.fetch_add (n, std::memory_order_relaxed);
}
} // namespace deep

namespace MakeASound
{
ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "NY";
    module.manufacturerCode = "NYsy";   // NY's (as Ox, Eeq, Jung, Chop and Mug Synth): Logic lists Deep under NY
    module.version = DEEP_VERSION_STRING;
    module.plugins.add ({ .name = "Deep",
                          .version = DEEP_VERSION_STRING,
                          .category = Category::Effect,
                          .pluginCode = "Deep",   // aufx Deep NYsy: the identity songs will know Deep by
                          .create = [] { return EA::makeOwned<deep::DeepPlugin>(); },
                          .auType = FourCC ("aufx") });
    return module;
}
} // namespace MakeASound
