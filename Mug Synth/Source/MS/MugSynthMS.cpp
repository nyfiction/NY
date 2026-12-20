#include "MugSynthMS.h"
#include "../Presets.h"
#include "MugEditorMS.h"
#include "UserPresetsMS.h"

#include <algorithm>

namespace mug::ms
{
namespace
{
    // A real-valued parameter whose readout is Mug's own (ParamSpecs.h).
    class SpecFloat : public MS::FloatParam
    {
    public:
        SpecFloat (const ParamSpec& s, MS::FloatRange range, MS::ParameterOptions options)
            : MS::FloatParam (s.name, range, s.def, options), text (s.text) {}

        std::string valueToText (float plain) const override
        {
            return text ? text (plain) : MS::FloatParam::valueToText (plain);
        }

    private:
        std::function<std::string (float)> text;
    };

    MS::FloatRange rangeOf (const ParamSpec& s)
    {
        if (s.centre)
            return MS::FloatRange::withCentre (s.min, s.max, *s.centre, s.interval);
        auto r = MS::FloatRange { s.min, s.max, s.interval };
        r.skew = s.skew;
        r.symmetricSkew = s.symmetric;
        return r;
    }

    // The JUCE build's pre-0.24.0 migration on a parsed state (what its migrateState did):
    // a state without osc*Pw values is from before Pulse got its width; its wave 4 (Narrow Pulse) becomes Pulse
    // at 10 %. Missing values are written in, so nothing keeps whatever the instance held before.
    void migrate (MS::Compat::JuceTree& tree)
    {
        auto param = [&tree] (const char* pid) -> MS::Compat::JuceTree*
        {
            for (auto& child : tree.children)
                if (const auto* v = child.property ("id"); v != nullptr && *v == pid)
                    return &child;
            return nullptr;
        };
        auto add = [&tree] (const char* pid, const char* value)
        {
            MS::Compat::JuceTree p;
            p.type = "PARAM";
            p.properties = { { "id", pid }, { "value", value } };
            tree.children.push_back (std::move (p));
        };
        auto setValue = [] (MS::Compat::JuceTree& node, const char* value)
        {
            for (auto& [k, v] : node.properties)
                if (k == "value") v = value;
        };
        const char* waveIds[] { id::osc1Wave, id::osc2Wave, id::osc3Wave };
        const char* pwIds[]   { id::osc1Pw, id::osc2Pw, id::osc3Pw };
        for (int i = 0; i < 3; ++i)
        {
            if (param (pwIds[i]) != nullptr)
                continue;
            const char* pw = "30";
            if (auto* wave = param (waveIds[i]))
                if (const auto* v = wave->property ("value");
                    v != nullptr && std::lround (MS::Compat::juceStringToDouble (*v)) >= 4)
                {
                    setValue (*wave, "3");
                    pw = "10";
                }
            add (pwIds[i], pw);
        }
        if (param (id::stPw) == nullptr)
            add (id::stPw, "0");
        for (const char* sid : { id::osc1Stereo, id::osc2Stereo, id::osc3Stereo })   // 0.37.0: older = centred stacks
            if (param (sid) == nullptr)
                add (sid, "0");
        for (const char* sid : { id::osc1Morph, id::osc2Morph, id::osc3Morph, id::osc1Fan, id::osc2Fan, id::osc3Fan })
            if (param (sid) == nullptr)   // 1.4.11: older = no morph
                add (sid, "0");
        if (param (id::bendMode) == nullptr)   // 1.4.15: older = a smooth wheel
            add (id::bendMode, "0");
    }
} // namespace

// ------------------------------------------------------------------------------------------------ Params
Params::Params()
{
    for (const auto& s : parameterSpecs())
    {
        const MS::ParameterOptions options { .id = s.id, .versionHint = 1 };
        std::unique_ptr<MS::Parameter> p;
        switch (s.kind)
        {
            case ParamSpec::Kind::choice:
            {
                MS::Vector<std::string> names;
                for (const auto& c : s.choices) names.add (c);
                p = std::make_unique<MS::ChoiceParam> (s.name, std::move (names), (int) s.def, options);
                break;
            }
            case ParamSpec::Kind::toggle:
                p = std::make_unique<MS::BoolParam> (s.name, s.def > 0.5f, options);
                break;
            case ParamSpec::Kind::real:
                p = std::make_unique<SpecFloat> (s, rangeOf (s), options);
                break;
        }
        byId[s.id] = p.get();
        owned.push_back (std::move (p));
    }
    add (owned);
}

MS::Parameter* Params::find (std::string_view pid) const
{
    const auto it = byId.find (pid);
    return it != byId.end() ? it->second : nullptr;
}

void MugState::reflect (Miro::Reflector& ref)
{
    MS::State<Params>::reflect (ref);
    ref["preset"](preset);
    ref["userPreset"](userPreset);
}

// ------------------------------------------------------------------------------------------------ the plug-in
MugSynthMS::MugSynthMS()
    : engine ([this] (const char* pid) -> ParameterReader::Getter
      {
          auto* p = params.find (pid);
          return [p] { return p->getValue(); };
      })
{
    // A new instance starts on "Pad: Twin Horizons" (user's choice, 0.8.0); a song's state replaces it.
    setCurrentProgram (presetIndex ("Twin Horizons"));
}

void MugSynthMS::prepare (const MS::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    engine.prepare (spec.sampleRate, spec.maxBlockSize);
    blockMidi.reserve ((size_t) MS::ProcessContext::defaultMidiCapacity);
}

void MugSynthMS::reset() noexcept {}

void MugSynthMS::process (MS::ProcessContext& context) noexcept
{
    MS::ScopedNoDenormals noDenormals;   // no slow "denormal" floats in decaying filters
    auto& out = context.mainOutput();
    const int numSamples = out.getNumSamples();
    heardClock.rendered (numSamples);

    blockMidi.clear();
    for (const auto& event : context.mainMidiIn())
        if (const auto bytes = MS::MIDI::channelMessageBytes (event); bytes && blockMidi.size() < blockMidi.capacity())
        {
            MidiEvent e;
            e.offset = event.sampleOffset;
            e.size = std::min (bytes->size, 3);
            std::copy_n (bytes->data.data(), e.size, e.data);
            blockMidi.push_back (e);
        }

    engine.render (blockMidi.data(), (int) blockMidi.size(), numSamples);
    const float* l = engine.left();
    const float* r = engine.right();

    if (out.getNumChannels() >= 2)
    {
        std::copy (l, l + numSamples, out.getChannelPointer (0));
        std::copy (r, r + numSamples, out.getChannelPointer (1));
        for (int ch = 2; ch < out.getNumChannels(); ++ch)
            std::fill_n (out.getChannelPointer (ch), numSamples, 0.0f);
    }
    else if (out.getNumChannels() == 1)
    {
        auto* m = out.getChannelPointer (0);
        for (int n = 0; n < numSamples; ++n)
            m[n] = l[n] * 0.5f + r[n] * 0.5f;
    }
}

int MugSynthMS::numPrograms() const { return (int) factoryPresets().size(); }

std::string MugSynthMS::programName (int index) const
{
    const auto& presets = factoryPresets();
    if (index < 0 || index >= (int) presets.size())
        return {};
    return std::string (presets[(size_t) index].category) + ": " + presets[(size_t) index].name;
}

void MugSynthMS::setCurrentProgram (int index)
{
    const auto& presets = factoryPresets();
    if (index < 0 || index >= (int) presets.size())
        return;
    const auto& preset = presets[(size_t) index];

    // Every parameter goes back to its default unless the preset sets it (the value itself, snapped to its range;
    // the JUCE build stores it after a trip through 0..1, which can differ in the last bits).
    for (const auto& s : parameterSpecs())
    {
        float value = s.def;
        for (const auto& [pid, v] : preset.values)
            if (std::string_view (pid) == s.id)
                value = v;
        params.find (s.id)->setValue (value);
    }
    state.preset = index;
    state.userPreset.clear();
    snapshotFactory (index);
    state.markChanged();
}

namespace
{
    // What a parameter holds once set to `value` (clamped, snapped), as 0..1, without changing it.
    float storedNormalized (const MS::Parameter& p, const ParamSpec& s, float value)
    {
        float plain = value;
        if (s.kind == ParamSpec::Kind::real)
            plain = static_cast<const MS::FloatParam&> (p).range().snap (value);
        else if (s.kind == ParamSpec::Kind::choice)
            plain = std::clamp ((float) std::lround (value), s.min, s.max);
        else
            plain = value >= 0.5f ? 1.0f : 0.0f;
        return p.toNormalized (plain);
    }
}

void MugSynthMS::snapshotFactory (int index)
{
    const auto& presets = factoryPresets();
    if (index < 0 || index >= (int) presets.size())
        return;
    std::vector<float> values;
    for (const auto& s : parameterSpecs())
    {
        float value = s.def;
        for (const auto& [pid, v] : presets[(size_t) index].values)
            if (std::string_view (pid) == s.id)
                value = v;
        values.push_back (storedNormalized (*params.find (s.id), s, value));
    }
    presetSnapshot = std::move (values);
}

bool MugSynthMS::snapshotUser (const std::string& name)
{
    const auto tree = UserPresetFiles::load (name);
    if (! tree)
        return false;
    std::vector<float> values;
    for (const auto& s : parameterSpecs())
    {
        float value = s.def;
        for (const auto& child : tree->children)
            if (const auto* pid = child.property ("id"); pid != nullptr && *pid == s.id)
                if (const auto* v = child.property ("value"))
                    value = (float) MS::Compat::juceStringToDouble (*v);
        values.push_back (storedNormalized (*params.find (s.id), s, value));
    }
    presetSnapshot = std::move (values);
    return true;
}

void MugSynthMS::settleUserPreset()
{
    // "Changed since loading" compares with the preset itself, not with the song, so a song saved with tweaks has
    // SAVE enabled right away. A User preset whose file is gone falls back to the factory preset.
    if (state.userPreset.empty() || ! snapshotUser (state.userPreset))
    {
        state.userPreset.clear();
        snapshotFactory (state.preset);
    }
}

bool MugSynthMS::isModifiedSincePresetLoad() const
{
    const auto& specs = parameterSpecs();
    if (presetSnapshot.size() != specs.size())
        return true;
    for (size_t i = 0; i < specs.size(); ++i)
        if (std::abs (params.find (specs[i].id)->getNormalized() - presetSnapshot[i]) > 1.0e-5f)
            return true;
    return false;
}

bool MugSynthMS::loadUserPreset (const std::string& name)
{
    auto tree = UserPresetFiles::load (name);
    if (! tree)
        return false;
    migrate (*tree);
    if (! MS::Compat::loadApvtsTree (*tree, params, { .rootType = "MugSynth" }))
        return false;
    state.userPreset = UserPresetFiles::trimmed (name);
    snapshotUser (state.userPreset);
    state.markChanged();
    notifyHostParameterValuesChanged();
    return true;
}

bool MugSynthMS::saveUserPreset (const std::string& name)
{
    std::vector<std::pair<std::string, float>> values;
    for (const auto& s : parameterSpecs())
        values.emplace_back (s.id, params.find (s.id)->getValue());
    if (! UserPresetFiles::save (name, values))
        return false;
    state.userPreset = UserPresetFiles::trimmed (name);
    snapshotUser (state.userPreset);
    state.markChanged();
    return true;
}

void MugSynthMS::forgetUserPreset (const std::string& name)
{
    if (state.userPreset.empty() || state.userPreset != UserPresetFiles::trimmed (name))
        return;
    state.userPreset.clear();
    snapshotFactory (state.preset);
    state.markChanged();
}

void MugSynthMS::loadState (std::string_view data, MS::StateContext context)
{
    MS::StatePlugin<MugState>::loadState (data, context);
    if (state.preset < 0 || state.preset >= numPrograms())
        state.preset = 0;
    settleUserPreset();
}

MS::OwningPointer<MS::Editor> MugSynthMS::createEditor()
{
    return EA::makeOwned<MugEditorMS> (*this);
}

bool MugSynthMS::loadLegacy (const MS::ForeignState& foreign)
{
    return loadJuceState (*this, foreign.bytes);
}

bool loadJuceState (MugSynthMS& plugin, std::string_view bytes)
{
    const auto xml = MS::Compat::juceXmlText (bytes);
    if (! xml)
        return false;
    auto tree = MS::Compat::parseJuceXml (*xml);
    if (! tree || tree->type != "MugSynth")
        return false;

    // Songs saved before 0.8.0 have no "preset" property (they showed preset 0).
    int preset = 0;
    if (const auto* v = tree->property ("preset"))
        preset = (int) MS::Compat::juceStringToDouble (*v);
    if (preset < 0 || preset >= plugin.numPrograms())
        preset = 0;
    std::string userPreset;
    if (const auto* v = tree->property ("userPreset"))
        userPreset = *v;

    migrate (*tree);
    if (! MS::Compat::loadApvtsTree (*tree, plugin.params, { .rootType = "MugSynth" }))
        return false;
    plugin.state.preset = preset;
    plugin.state.userPreset = userPreset;
    plugin.settleUserPreset();
    return true;
}

} // namespace mug::ms

// ------------------------------------------------------------------------------------------------ the module
namespace MakeASound
{
ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "NY";
    module.manufacturerCode = "NYsy";
    module.version = MUG_VERSION_STRING;
    module.plugins.add ({ .name = "Mug Synth",
                          .version = MUG_VERSION_STRING,
                          .category = Category::Instrument,
                          .pluginCode = "Mug1",   // aumu Mug1 NYsy: the identity songs know Mug by (unchanged since 0.1.0)
                          .create = [] { return EA::makeOwned<mug::ms::MugSynthMS>(); },
                          .idScheme = IdScheme::JUCE,
                          .juce = { .pluginName = "Mug Synth" },
                          .auType = FourCC ("aumu") });
    return module;
}
} // namespace MakeASound
