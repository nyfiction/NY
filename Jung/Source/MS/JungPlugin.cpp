#include "JungPlugin.h"
#include "../AddOns.h"
#include "../StateXml.h"
#if JUNG_BASS_PLUGIN
 #include "../Window/BassWindow.h"
#else
 #include "../Window/JungWindow.h"
#endif
#include "../Window/KeyRoute.h"
#include "HostKeys.h"
#include <MakeASound/Plugin/Core/Editor.h>
#include <eacp/UI/UI.h>
#include <eacp/Core/Threads/Timer.h>
#include <Miro/Miro.h>
#include <cmath>
#include <cstdlib>

namespace jung::ms
{
// 1.7.1: Jung itself reads the add-on packs installed beside its library (AddOns.h); set before any instance exists.
[[maybe_unused]] static const bool addOnsAllowed = (addons::allowed() = true);

//==============================================================================
// TableParam

namespace
{
    MS::ParameterOptions optionsFor (const params::Info& info)
    {
        MS::ParameterOptions o;
        o.id = info.id;
        o.label = info.unit;
        o.versionHint = info.versionHint;
        return o;
    }
}

TableParam::TableParam (int, const params::Info& i, std::string_view shownName)
    : MS::Parameter (shownName, optionsFor (i)), info (i), real (i.fromNormalised (i.defaultNormalised()))
{
}

int TableParam::numSteps() const noexcept
{
    switch (info.kind)
    {
        case params::Kind::choice:  return (int) info.choices.size() - 1;
        case params::Kind::integer: return (int) (info.range.end - info.range.start);
        case params::Kind::toggle:  return 1;
        case params::Kind::real:    break;
    }
    return info.range.interval > 0.0f ? (int) ((info.range.end - info.range.start) / info.range.interval) : 0;
}

bool TableParam::isDiscrete() const noexcept
{
    return info.kind == params::Kind::choice || info.kind == params::Kind::toggle;
}

void TableParam::setValue (float plain) noexcept
{
    // What a host parameter of this kind keeps: the legal value its 0..1 form gives back.
    real.store (info.fromNormalised (info.toNormalised (plain)), std::memory_order_relaxed);
}

float TableParam::textToValue (std::string_view text) const
{
    if (info.kind == params::Kind::choice)
        for (size_t c = 0; c < info.choices.size(); ++c)
            if (info.choices[c] == text)
                return (float) c;
    if (info.kind == params::Kind::toggle)
        return (text == "On" || text == "on" || text == "1" || text == "true") ? 1.0f : 0.0f;
    return std::strtof (std::string (text).c_str(), nullptr);
}

//==============================================================================
// Params

namespace
{
    // A named group of the table ("voice1" "Voice 1", "bass" "Bass").
    struct TableGroup final : MS::ParameterGroup
    {
        TableGroup (const std::string& id, const std::string& name)
            : MS::ParameterGroup (name, { .id = id }), groupKey (id) {}
        void take (MS::Parameter& p) { add (p); }
        std::string groupKey;
    };
}

Params::Params()
{
    // Hosts show a grouped parameter as "<group> <name>". The JUCE build's names already start with their group's prefix
    // ("V1 Cutoff", "Bass Level"), so each group is named by that prefix and its parameters by the rest: the names hosts
    // show stay the JUCE build's exactly. (Its groups were called "Voice 1".. and "Bass": an AU's group headings now read
    // "V1".., "Bass".)
    const auto& table = params::table();
    auto prefixOf = [] (const params::Info& info) -> std::string
    {
        if (info.groupId == "bass")
            return "Bass";
        return "V" + info.groupId.substr (5);   // "voice3" -> "V3"
    };
    TableGroup* current = nullptr;
    for (size_t i = 0; i < table.size(); ++i)
    {
        const auto& info = table[i];
        if (! params::isForHost (info, isJungBass))
        {
            all.push_back (std::make_unique<TableParam> ((int) i, info, info.name));   // the engine's own, not the host's
            continue;
        }
        if (isJungBass)   // one flat list: "Cutoff", not "Bass Cutoff"
        {
            all.push_back (std::make_unique<TableParam> ((int) i, info, info.name.rfind ("Bass ", 0) == 0 ? info.name.substr (5) : info.name));
            add (*all.back());
            continue;
        }
        if (info.groupId.empty())
        {
            all.push_back (std::make_unique<TableParam> ((int) i, info, info.name));
            add (*all.back());
            continue;
        }
        const auto prefix = prefixOf (info);
        const auto shown = info.name.rfind (prefix + " ", 0) == 0 ? info.name.substr (prefix.size() + 1) : info.name;
        all.push_back (std::make_unique<TableParam> ((int) i, info, shown));
        if (current == nullptr || current->groupKey != info.groupId)
        {
            auto g = std::make_unique<TableGroup> (info.groupId, prefix);
            current = g.get();
            groups.push_back (std::move (g));
        }
        current->take (*all.back());
    }
    for (auto& g : groups)
        add (*g);
}

//==============================================================================
// JungPlugin

void JungPlugin::Port::setNormalised (int index, float value)
{
    owner.params.at (index).setNormalized (value);
    owner.parametersMoved.store (true, std::memory_order_relaxed);
}

JungPlugin::JungPlugin()
{
    setParameters (MS::ParameterList { params });
    engine.onPresetChanged = [this] { parametersMoved.store (true); };
    timer = std::make_unique<eacp::Threads::Timer> ([this]
    {
        engine.tick();
        if (parametersMoved.exchange (false))
            notifyHostParameterValuesChanged();
    }, 30);
    blockMidi.reserve ((size_t) MS::ProcessContext::defaultMidiCapacity);
}

JungPlugin::~JungPlugin()
{
    timer.reset();
}

MS::BusLayout JungPlugin::getBusLayout() const
{
    // Main and Out 2..Out 9, stereo each, fixed (songs' channel strips are bound to them); one MIDI input.
    MS::BusLayout layout;
    if (isJungBass)
    {
        layout.inputs.add ({ .name = "Side Chain", .numChannels = 2, .isMain = false, .activeByDefault = false });
        layout.outputs.add ({ "Main", 2, true, true });
        layout.midiInputs.add ({ "MIDI" });
        return layout;
    }
    layout.outputs.add ({ "Main", 2, true, true });
    for (int b = 2; b <= numOutputBuses; ++b)
        layout.outputs.add ({ "Out " + std::to_string (b), 2, false, false });
    layout.midiInputs.add ({ "MIDI" });
    return layout;
}

bool JungPlugin::acceptsLayout (const MS::BusLayout& proposed) const
{
    if (! isJungBass)
        return getBusLayout().acceptsExactly (proposed);
    // stereo out; the side chain mono, stereo or not there
    return proposed.outputs.size() == 1 && proposed.outputs[0].numChannels == 2 && proposed.inputs.size() <= 1
           && (proposed.inputs.empty() || proposed.inputs[0].numChannels <= 2) && proposed.midiOutputs.empty();
}

void JungPlugin::prepare (const MS::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    engine.prepare (spec.sampleRate, spec.maxBlockSize);
    channelPointers.assign ((size_t) (2 * numOutputBuses), nullptr);
    silentScratch.assign ((size_t) std::max (1, spec.maxBlockSize) * 2 * numOutputBuses, 0.0f);
}

void JungPlugin::process (MS::ProcessContext& context) noexcept
{
    const int numSamples = context.mainOutput().getNumSamples();
    if (numSamples <= 0 || channelPointers.empty())
        return;

    // Every bus's two channels in one list (bus b at 2b, 2b + 1); a bus the host gave fewer channels writes into
    // scratch (the engine routes nothing it can't play to it: OutputLayout says which buses are real).
    OutputLayout layout;
    const int maxFrames = (int) (silentScratch.size() / (size_t) (2 * numOutputBuses));
    for (int b = 0; b < numOutputBuses; ++b)
    {
        const bool real = b < context.outputs.size() && context.outputs[b].getNumChannels() >= 2
                          && context.outputs[b].getNumSamples() >= numSamples;
        for (int side = 0; side < 2; ++side)
            channelPointers[(size_t) (2 * b + side)] = real ? context.outputs[b].getChannelPointer (side)
                                                            : silentScratch.data() + (size_t) ((2 * b + side) * maxFrames);
        layout.busLeftChannel[(size_t) b] = real || b == 0 ? 2 * b : -1;
    }
    if (numSamples > maxFrames && ! (context.outputs.size() >= numOutputBuses))
        return;   // a block longer than prepared, with a missing bus: nothing safe to write to

    if (isJungBass && ! context.inputs.empty() && context.inputs[0].getNumChannels() > 0 && context.inputs[0].getNumSamples() >= numSamples)
        engine.setSideChain (context.inputs[0].getChannelPointer (0),
                             context.inputs[0].getNumChannels() > 1 ? context.inputs[0].getChannelPointer (1) : nullptr);

    blockMidi.clear();
    for (const auto& event : context.mainMidiIn())
        if (const auto bytes = MS::MIDI::channelMessageBytes (event); bytes && bytes->size <= 3 && blockMidi.size() < blockMidi.capacity())
        {
            MidiEvent e;
            e.offset = event.sampleOffset;
            for (int k = 0; k < bytes->size; ++k)
                e.message.bytes[k] = bytes->data[(size_t) k];
            blockMidi.push_back (e);
        }

    HostInfo host;
    const auto& ph = context.playhead;
    if (ph.isValid)
    {
        if (ph.hasTempo && ph.bpm > 0.0) host.bpm = ph.bpm;
        host.playing = ph.isPlaying;
        host.timeInSamples = ph.sampleTime;
        host.hasTimeInSamples = true;
        if (ph.hasPpqPosition) { host.ppq = ph.ppqPosition; host.hasPpq = true; }
        if (ph.hasBarStart) { host.barStartPpq = ph.barStartPpq; host.hasBarStart = true; }
        if (ph.hasTimeSignature && ph.timeSignature.numerator > 0 && ph.timeSignature.denominator > 0)
        {
            host.numerator = ph.timeSignature.numerator;
            host.denominator = ph.timeSignature.denominator;
        }
    }

    engine.process (channelPointers.data(), 2 * numOutputBuses, numSamples, blockMidi.data(), (int) blockMidi.size(), host, layout);
}

std::string JungPlugin::saveState (MS::StateContext)
{
    // {"jung": "<the engine's document, packed>"}: the engine's own form, byte for byte what the JUCE build saved.
    const auto blob = engine.saveState();
    return "{\"jung\":\"" + xml::packedText (blob) + "\"}";
}

void JungPlugin::loadState (std::string_view data, MS::StateContext)
{
    auto quiet = quietStateChanges();
    const auto key = data.find ("\"jung\"");
    if (key == std::string_view::npos)
        return;
    const auto open = data.find ('"', data.find (':', key) + 1);
    const auto close = open == std::string_view::npos ? open : data.find ('"', open + 1);
    if (close == std::string_view::npos)
        return;
    if (const auto blob = xml::unpackedBytes (data.substr (open + 1, close - open - 1)))
        engine.loadState (blob->data(), blob->size());
    parametersMoved.store (false);
}

bool JungPlugin::loadForeignState (const MS::ForeignState& state)
{
    // A song the JUCE build saved: its bytes are the engine's own document.
    auto quiet = quietStateChanges();
    if (! xml::fromBinary (state.bytes.data(), state.bytes.size()))
        return false;
    engine.loadState (state.bytes.data(), state.bytes.size());
    parametersMoved.store (false);
    return true;
}
} // namespace jung::ms

//==============================================================================
// The module

namespace MakeASound
{
ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "NY";
    module.manufacturerCode = "NYsy";
    module.version = JUNG_VERSION;
    module.plugins.add ({ .name = jung::ms::productName,
                          .version = JUNG_VERSION,
                          .category = Category::Instrument,
                          .pluginCode = jung::ms::isJungBass ? "JnBs" : "Jung",   // aumu Jung NYsy: the identity every song names
                          .create = [] { return EA::makeOwned<jung::ms::JungPlugin>(); },
                          .idScheme = IdScheme::JUCE,
                          .juce = { .pluginName = jung::ms::productName },
                          .auType = FourCC ("aumu") });
    return module;
}
} // namespace MakeASound

//==============================================================================
// The editor: Jung's window in an eacp view

namespace jung::ms
{
namespace
{
    namespace kit = jung::kit;
#if JUNG_BASS_PLUGIN
    using PluginWindow = window::BassWindow;
#else
    using PluginWindow = window::JungWindow;
#endif

    // The window is laid out in design units and shown at 87.5 %: the kit's scale is set before it is built.
    JungEngine& withShownScale (JungEngine& e)
    {
        kit::setDesignScale (PluginWindow::shownScale);
        return e;
    }

    struct HostEdits final : window::Edits
    {
        explicit HostEdits (JungPlugin& p) : plugin (p) {}
        JungPlugin& plugin;
        void begin (int index) override { plugin.beginEdit (index); }
        void changed (int index, float n) override { plugin.edited (index, n); }
        void end (int index) override { plugin.endEdit (index); }
    };

    struct WindowView final : eacp::UI::ComponentHost
    {
        explicit WindowView (JungPlugin& p) : edits (p), window (withShownScale (p.getEngine()), edits)
        {
            setBackgroundColour (window::colours::background);
            setFontFamily (eacp::UI::defaultUIFontFamily());
            setRootComponent (window);
            const float k = kit::designScale();
            setBounds ({ 0.0f, 0.0f, PluginWindow::width * k, PluginWindow::height * k });
            window.setBounds (kit::Box { 0.0f, 0.0f, PluginWindow::width, PluginWindow::height });
        }
        HostEdits edits;
        PluginWindow window;

        // Keys the window does not use (the space bar: the transport) go on to the music app (1.3.2, the owner): the
        // focused panel, a text field or the window keeps what it uses, the host gets the rest
        MS::Editor* editor = nullptr;
        HostKeys hostKeys { *this };
        void keyDown (const eacp::Graphics::KeyEvent& key) override { handKey (key, true); }
        void keyUp (const eacp::Graphics::KeyEvent& key) override { handKey (key, false); }
        void handKey (const eacp::Graphics::KeyEvent& key, bool down)
        {
            if (window::offerKey (*this, key, down)) return;
            if (! ((editor != nullptr && editor->forwardUnhandledKey (key)) || hostKeys.pass (key)))
                passKeyOn();
        }
    };

    class JungEditor final : public MS::Editor
    {
    public:
        explicit JungEditor (JungPlugin& p) : plugin (p) {}
        eacp::Graphics::View& view() override { return page(); }
        MS::EditorSize initialSize() const override
        {
            return MS::roundedEditorSize (PluginWindow::width * PluginWindow::shownScale,
                                          PluginWindow::height * PluginWindow::shownScale);
        }
        void onAttached() override { page().window.refreshNow(); page().window.startRefreshing(); }
        void onRemoved() override { if (view_ != nullptr) view_->window.stopRefreshing(); }

    private:
        WindowView& page()
        {
            if (view_ == nullptr)
            {
                view_ = std::make_unique<WindowView> (plugin);
                view_->editor = this;
                view_->resized();
            }
            return *view_;
        }
        JungPlugin& plugin;
        std::unique_ptr<WindowView> view_;
    };
}

MS::OwningPointer<MS::Editor> JungPlugin::createEditor() { return EA::makeOwned<JungEditor> (*this); }

void JungPlugin::beginEdit (int index)
{
    if (auto* l = hostEditListener(); l != nullptr && jung::params::isForHost (jung::params::table()[(size_t) index], isJungBass)) l->beginParameterEdit (params.at (index).index());
}

void JungPlugin::edited (int index, float normalised)
{
    if (auto* l = hostEditListener(); l != nullptr && jung::params::isForHost (jung::params::table()[(size_t) index], isJungBass)) l->performParameterEdit (params.at (index).index(), normalised);
}

void JungPlugin::endEdit (int index)
{
    if (auto* l = hostEditListener(); l != nullptr && jung::params::isForHost (jung::params::table()[(size_t) index], isJungBass)) l->endParameterEdit (params.at (index).index());
}
} // namespace jung::ms
