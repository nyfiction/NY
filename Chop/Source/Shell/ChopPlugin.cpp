#include "ChopPlugin.h"
#include "HostKeys.h"
#include "../Gui/Host.h"
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/ThreadUtils.h>
#include <cstdlib>
#include <optional>

namespace sc
{
ChopParams::ChopParams()
{
    for (const auto& in : params::table())
    {
        MS::ParameterOptions o;
        o.id = in.id;
        o.hostKey = in.id;              // the ids Chop's songs know
        o.versionHint = 1;              // (every parameter of Chop's first plug-in version's numbering)
        o.reportsPluginMoves = true;    // the window's changes reach the host (and its automation)
        if (in.unit[0] != 0 && ! in.percent)
            o.label = in.unit;
        std::unique_ptr<MS::Parameter> p;
        if (in.kind == params::Info::choice)
            p = std::make_unique<MS::ChoiceParam> (in.name, [&] { MS::Vector<std::string> v; for (const auto& c : in.choices) v.add (std::string (c)); return v; }(), (int) in.def, o);
        else if (in.kind == params::Info::toggle)
            p = std::make_unique<MS::BoolParam> (in.name, in.def >= 0.5f, o);
        else
        {
            MS::FloatRange range { in.min, in.max, 0.0f, in.skew };
            if (in.percent)
            {
                o.label = "%";
                p = std::make_unique<PercentParam> (in.name, range, in.def, o);
            }
            else
                p = std::make_unique<MS::FloatParam> (in.name, range, in.def, o);
        }
        all.push_back (std::move (p));
        add (*all.back());
    }
}

ChopPlugin::ChopPlugin()
{
    midiIn.reserve (4096);
    idle = std::make_unique<eacp::Threads::Timer> ([this] { chopEngine.idle(); publishSong(); }, 2);
}

ChopPlugin::~ChopPlugin()
{
    idle.reset();
}

bool ChopPlugin::acceptsLayout (const MS::BusLayout& proposed) const
{
    return proposed == MS::BusLayout::instrument (2) || proposed == MS::BusLayout::instrument (1);   // stereo or mono out
}

void ChopPlugin::prepare (const MS::ProcessSpec& spec)
{
    rate = spec.sampleRate;
    chopEngine.prepare (spec.sampleRate, spec.maxBlockSize);
}

void ChopPlugin::process (MS::ProcessContext& context) noexcept
{
    midiIn.clear();
    for (const auto& event : context.mainMidiIn())
        if (const auto bytes = MS::MIDI::channelMessageBytes (event); bytes && midiIn.size() < midiIn.capacity())
        {
            Engine::Midi m;
            m.offset = event.sampleOffset;
            m.size = std::min (3, bytes->size);
            for (int i = 0; i < m.size; ++i)
                m.bytes[i] = bytes->data[(size_t) i];
            midiIn.push_back (m);
        }
    auto& out = context.mainOutput();
    heardClock.rendered (out.getNumSamples());
    float* channels[2] { nullptr, nullptr };
    const int numOut = std::min (2, out.getNumChannels());
    for (int c = 0; c < numOut; ++c)
        channels[c] = out.getChannelPointer (c);
    if (numOut > 0)
        chopEngine.process (channels, numOut, out.getNumSamples(), midiIn.data(), (int) midiIn.size());
}

float ChopPlugin::param (params::Id p) const
{
    return state.params.all[(size_t) p]->getValue();
}

void ChopPlugin::setParam (params::Id p, float plain)
{
    auto& param = *state.params.all[(size_t) p];
    param.setNormalized (param.toNormalized (plain));   // (through 0..1, as songs store a value)
}

int ChopPlugin::indexOf (params::Id p) const
{
    const auto& list = parameters();
    for (int i = 0; i < list.size(); ++i)
        if (&list[i] == state.params.all[(size_t) p].get())
            return i;
    return -1;
}

void ChopPlugin::beginEdit (params::Id p)
{
    if (auto* l = hostEditListener(); l != nullptr && indexOf (p) >= 0)
        l->beginParameterEdit (indexOf (p));
}

void ChopPlugin::endEdit (params::Id p)
{
    if (auto* l = hostEditListener(); l != nullptr && indexOf (p) >= 0)
        l->endParameterEdit (indexOf (p));
}

// The window (Source/Gui/MainView): 1280 x 800 as before, resizable (no smaller than its panels need)
class ChopEditor final : public MS::Editor
{
public:
    explicit ChopEditor (ChopPlugin& p) : plugin (p), host (p)
    {
        ++plugin.openEditors;
        // 2.20.1 (the owner): inside a music app the space bar is the host's (play / stop) and every key the window
        // doesn't use goes on to it; the note preview stays on the Play buttons and double-clicks
        if (plugin.insideHost())
        {
            host.main().setSpaceToHost (true);
            hostKeys.emplace (host);   // (2.21.8: only here, so the app's own Cmd-. stays as it was)
            host.passToHost = [this] (const eacp::Graphics::KeyEvent& key)
            { return forwardUnhandledKey (key) || hostKeys->pass (key); };
        }
    }
    ~ChopEditor() override { --plugin.openEditors; }
    eacp::Graphics::View& view() override { return host; }
    MS::EditorSize initialSize() const override { return { 1280, 800 }; }
    MS::EditorConstraints constraints() const override
    {
        MS::EditorConstraints c;
        c.resizable = true;
        c.minimum = { gui::MainView::minWidth, gui::MainView::minHeight };
        return c;
    }
    gui::MainView& window() { return host.main(); }

private:
    ChopPlugin& plugin;
    gui::WindowHost host;   // 2.1.0: eacp's component host, MainView its root
    std::optional<HostKeys> hostKeys;   // inside a music app
};

MS::OwningPointer<MS::Editor> ChopPlugin::createEditor() { return EA::makeOwned<ChopEditor> (*this); }

void ChopPlugin::post (std::function<void()> job) { eacp::Threads::callAsync (std::move (job)); }

bool ChopPlugin::onMessageThread() const { return eacp::Threads::isMainThread(); }

void ChopPlugin::restoreSong()
{
    chopEngine.restore ({ { "preset", state.preset }, { "document", state.document } });
}

void ChopPlugin::publishSong()
{
    const auto s = chopEngine.state();
    if (s.at ("document") != state.document || s.at ("preset") != state.preset)
    {
        state.document = s.at ("document");
        state.preset = s.at ("preset");
        state.markChanged();
    }
}

void ChopPlugin::loadState (std::string_view data, MS::StateContext context)
{
    // The Standalone app starts empty with only its instrument remembered (0.34.0), as it always did: the session
    // makeasound's app keeps is not restored
    if (MS::currentPluginFormat() == MS::PluginFormat::Standalone && context == MS::StateContext::Session)
        return;
    StatePlugin::loadState (data, context);
    restoreSong();
}

void ChopPlugin::loadStateExceptParameters (std::string_view data, MS::StateContext context)
{
    if (MS::currentPluginFormat() == MS::PluginFormat::Standalone && context == MS::StateContext::Session)
        return;
    StatePlugin::loadStateExceptParameters (data, context);
    restoreSong();
}

bool ChopPlugin::loadLegacy (const MS::ForeignState& foreign)
{
    // Chop 0.16.0-1.2.0's state: binary XML, <Chop version= document= preset= instrument= ...> ("SampleCutter" before 0.35.0)
    const auto xml = MS::Compat::juceXmlText (foreign.bytes);
    if (! xml)
        return false;
    const std::string text (*xml);
    const auto open = text.find ('<', text.find ("?>") == std::string::npos ? 0 : text.find ("?>") + 2);
    if (open == std::string::npos || ! (text.compare (open, 5, "<Chop") == 0 || text.compare (open, 13, "<SampleCutter") == 0))
        return false;
    const auto tag = text.substr (open, text.find ('>', open) - open);
    auto attribute = [&] (const std::string& name) -> std::optional<std::string>
    {
        const auto key = " " + name + "=\"";
        const auto at = tag.find (key);
        if (at == std::string::npos)
            return std::nullopt;
        const auto start = at + key.size(), end = tag.find ('"', start);
        std::string v = tag.substr (start, end - start);
        const std::pair<const char*, const char*> entities[] { { "&quot;", "\"" }, { "&apos;", "'" }, { "&lt;", "<" }, { "&gt;", ">" }, { "&amp;", "&" } };
        for (const auto& [from, to] : entities)
            for (size_t i = 0; (i = v.find (from, i)) != std::string::npos; i += std::string (to).size())
                v.replace (i, std::string (from).size(), to);
        return v;
    };
    for (int p = 0; p < params::count; ++p)
        if (const auto v = attribute (params::info ((params::Id) p).id))
            setParam ((params::Id) p, (float) std::atof (v->c_str()));
    state.document = attribute ("document").value_or ("");
    state.preset = attribute ("preset").value_or ("");
    restoreSong();
    return true;   // (StatePlugin marks the state changed)
}
} // namespace sc

namespace MakeASound
{
ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "NY";
    module.manufacturerCode = "NYsy";
    module.version = CHOP_VERSION;
    PluginDescription chop;
    chop.name = CHOP_PLUGIN_NAME;            // the test build: "Chop Next" (code Scnx); the switch: "Chop" (Scut)
    chop.version = CHOP_VERSION;
    chop.category = Category::Instrument;
    chop.pluginCode = CHOP_PLUGIN_CODE;
    chop.idScheme = IdScheme::JUCE;          // the ids, value space and order songs were made with: they keep their automation
    chop.create = [] { return EA::makeOwned<sc::ChopPlugin>(); };
    module.plugins.add (chop);
    return module;
}
} // namespace MakeASound
