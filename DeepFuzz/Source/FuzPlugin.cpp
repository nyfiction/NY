#include "FuzPlugin.h"
#include "FuzEditor.h"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>

namespace fuz
{
SettingParam::SettingParam (std::string_view n, float Settings::* f, float min, float max, float centre, std::string u, int d)
    : FloatParam (n, u == "wave" || u == "onoff" || u == "target" ? FloatRange { min, max, 1.0f } : centre > min && centre != 0 ? FloatRange::withCentre (min, max, centre) : FloatRange { min, max }, startingSound().*f),
      field (f), unit (std::move (u)), decimals (d) {}

std::string SettingParam::valueToText (float plain) const
{
    if (unit == "wave") return fx::bassfuzz::waveNames()[(size_t) std::clamp ((int) std::lround (plain), 0, (int) fx::bassfuzz::waveCount - 1)];
    if (unit == "onoff") return plain > 0.5f ? "On" : "Off";
    if (unit == "target") return plain > 0.5f ? "All" : "Fuzz";
    if (unit == "dB" && minValue() <= -60 && field != &Settings::gateDb && plain <= -59.9f) return "off";
    char buf[32];
    std::snprintf (buf, sizeof (buf), "%.*f", decimals, plain);
    return std::string (buf) + (unit[0] == '%' ? "" : " ") + unit;
}

float SettingParam::textToValue (std::string_view text) const
{
    if (unit == "wave")
    {
        const auto& names = fx::bassfuzz::waveNames();
        for (size_t i = 0; i < names.size(); ++i)
            if (text.size() >= 2 && names[i].size() >= text.size() && std::equal (text.begin(), text.end(), names[i].begin(), [] (char a, char b) { return std::tolower ((unsigned char) a) == std::tolower ((unsigned char) b); }))
                return (float) i;
    }
    auto is = [&] (std::string_view word) { return text.size() == word.size() && std::equal (text.begin(), text.end(), word.begin(), [] (char a, char b) { return std::tolower ((unsigned char) a) == std::tolower ((unsigned char) b); }); };
    if (unit == "onoff") return is ("on") ? 1.0f : is ("off") ? 0.0f : FloatParam::textToValue (text);
    if (unit == "target") return is ("all") ? 1.0f : is ("fuzz") ? 0.0f : FloatParam::textToValue (text);
    return FloatParam::textToValue (text);
}

FuzPlugin::FuzPlugin()
{
    state.params.forEach ([this] (Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
                          { if (auto* s = dynamic_cast<SettingParam*> (&p)) all.push_back ({ std::string (id), s }); });
}

BusLayout FuzPlugin::getBusLayout() const
{
    auto layout = BusLayout {};
    layout.inputs.add ({ "Input", 2 });
    layout.outputs.add ({ "Output", 2 });
    return layout;
}

// mono or stereo, the same in and out
bool FuzPlugin::acceptsLayout (const BusLayout& proposed) const
{
    if (proposed.inputs.size() != 1 || proposed.outputs.size() != 1) return false;
    if (! proposed.midiInputs.empty() || ! proposed.midiOutputs.empty()) return false;
    const int in = proposed.inputs[0].numChannels, out = proposed.outputs[0].numChannels;
    return in == out && in >= 1 && in <= 2;
}

Settings FuzPlugin::settings() const
{
    Settings s;
    for (const auto& [id, p] : all) s.*(p->field) = p->get();
    return s;
}

// ------------------------------------------------------------------------------------------------ presets
namespace
{
// every parameter's id and the setting it stands for (the same in every DeepFuzz)
const std::vector<std::pair<std::string, float Settings::*>>& fields()
{
    static const auto list = []
    {
        std::vector<std::pair<std::string, float Settings::*>> v;
        FuzParams params;
        params.forEach ([&] (Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
                        { if (auto* s = dynamic_cast<SettingParam*> (&p)) v.push_back ({ std::string (id), s->field }); });
        return v;
    }();
    return list;
}
} // namespace

FuzPlugin::Values FuzPlugin::valuesOf (const Settings& s)
{
    Values v;
    for (const auto& [id, field] : fields()) v.push_back ({ id, s.*field });
    return v;
}
Settings FuzPlugin::settingsOf (const Values& values)
{
    Settings s = startingSound();
    for (const auto& [id, value] : values)
        for (const auto& [known, field] : fields())
            if (id == known && std::isfinite (value)) s.*field = value;
    return s;
}

bool FuzPlugin::equals (const Settings& s) const
{
    const auto now = settings();
    for (const auto& [id, field] : fields())
        if (std::abs (now.*field - s.*field) > std::max (0.01f, 2e-4f * std::abs (s.*field))) return false;
    return true;
}

int FuzPlugin::matchingProgram() const
{
    const auto& list = factoryPresets();
    for (int i = 0; i < (int) list.size(); ++i) if (equals (list[(size_t) i].settings)) return i;
    return -1;
}

std::string FuzPlugin::programName (int index) const
{
    return index >= 0 && index < numPrograms() ? factoryPresets()[(size_t) index].name : std::string();
}

void FuzPlugin::setCurrentProgram (int index)   // (the host's preset menu)
{
    if (index < 0 || index >= numPrograms()) return;
    const auto& s = factoryPresets()[(size_t) index].settings;
    for (auto& [id, p] : all) p->setValue (s.*(p->field));
    program = index;
    state.presetIsUser = false;
    state.presetName = programName (index);
    state.markChanged();
}

void FuzPlugin::choosePreset (const Settings& s, const PresetSource& from)
{
    auto* host = hostEditListener();
    for (auto& [id, p] : all)
    {
        if (host) host->beginParameterEdit (p->index());
        p->setValue (std::clamp (s.*(p->field), p->minValue(), p->maxValue()));
        if (host) host->performParameterEdit (p->index(), p->getNormalized());
        if (host) host->endParameterEdit (p->index());
    }
    program = from.user ? -1 : matchingProgram();
    state.presetIsUser = from.user;
    state.presetName = from.name;
    state.markChanged();
}

void FuzPlugin::programFromState()
{
    program = matchingProgram();
    if (state.presetName.empty()) state.presetName = program >= 0 ? programName (program) : "";
}
void FuzPlugin::loadState (std::string_view data, StateContext context) { StatePlugin::loadState (data, context); programFromState(); }
void FuzPlugin::loadParameters (std::string_view data, StateContext context) { StatePlugin::loadParameters (data, context); program = matchingProgram(); }
void FuzPlugin::loadStateExceptParameters (std::string_view data, StateContext context) { StatePlugin::loadStateExceptParameters (data, context); programFromState(); }

OwningPointer<Editor> FuzPlugin::createEditor() { return EA::makeOwned<FuzEditor> (*this); }

void FuzPlugin::prepare (const ProcessSpec& spec)
{
    rate = spec.sampleRate;
    engine.set (settings());
    engine.prepare (rate, step);
    engine.layers.prepare ((int) (2.0 * (longestWait + 0.4) * rate));   // (half of it can be read: the wait, and the 0.4 s the screens need)
    inLoudness.prepare (rate, 1);
    outLoudness.prepare (rate, 1);
}

void FuzPlugin::reset() noexcept 
{
    engine.reset();
    inLoudness.reset();
    outLoudness.reset();
}

namespace
{
void notePeak (std::atomic<float>& held, const fx::Buffer& b) noexcept
{
    held.store (std::max (held.load (std::memory_order_relaxed), b.peak (0, 0, b.numFrames())), std::memory_order_relaxed);   // (a reading the panel takes in between shows again: harmless)
}
} // namespace

void FuzPlugin::process (ProcessContext& context) noexcept
{
    engine.set (settings());
    {   // MUTE and SOLO: any layer soloed, the soloed ones are heard; else every one not muted
        auto& p = state.params;
        const bool solo = p.clean.solo.isOn() || p.synth.solo.isOn() || p.fuzz.solo.isOn();
        engine.hear = { solo ? p.clean.solo.isOn() : ! p.clean.mute.isOn(), solo ? p.synth.solo.isOn() : ! p.synth.mute.isOn(), solo ? p.fuzz.solo.isOn() : ! p.fuzz.mute.isOn() };
    }
    auto& out = context.mainOutput();   // (holds the input: makeasound processes in place)
    const int n = out.getNumSamples(), channels = out.getNumChannels();
    if (channels <= 0) return;
    heardClock.rendered (n);
    float* const* io = out.getChannelPointers();
    const float share = 1.0f / (float) channels;
    for (int pos = 0; pos < n; pos += step)
    {
        const int count = std::min (step, n - pos);
        for (int i = 0; i < count; ++i)
        {
            float v = 0;
            for (int c = 0; c < channels; ++c) v += io[c][pos + i];
            mono[(size_t) i] = v * share;
        }
        float* one = mono.data();
        fx::Buffer heard (&one, 1, 0, count);
        notePeak (inPeak, heard);
        inLoudness.process (heard);
        engine.process (one, count);
        outLoudness.process (heard);
        notePeak (outPeak, heard);
        for (int c = 0; c < channels; ++c) std::copy_n (mono.data(), count, io[c] + pos);
    }
    framesPlayed.fetch_add (n, std::memory_order_relaxed);
}
} // namespace fuz

namespace MakeASound
{
ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "NY";
    module.manufacturerCode = "NYsy";   // NY's (as Ox, Eeq, Deep, Jung, Chop and Mug Synth)
    module.version = FUZ_VERSION_STRING;
    module.plugins.add ({ .name = "DeepFuzz",
                          .version = FUZ_VERSION_STRING,
                          .category = Category::Effect,
                          .pluginCode = "Fuz1",   // aufx Fuz1 NYsy: its first name was Fuz (until 0.6.0); songs know it by this, so it stays
                          .create = [] { return EA::makeOwned<fuz::FuzPlugin>(); },
                          .auType = FourCC ("aufx") });
    return module;
}
} // namespace MakeASound
