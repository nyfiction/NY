#include "OxPlugin.h"
#include "OxEditor.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <MakeASound/Plugin/Realtime/MessageThread.h>
#include <eacp/Core/Core.h>

namespace ox::plugin
{
// ------------------------------------------------------------------------------------------------ parameters
SpecParam::SpecParam (const fx::ParamSpec& s, ParameterOptions options)
    : FloatParam (s.name, rangeOf (s), s.def, options), spec (s) {}

FloatRange SpecParam::rangeOf (const fx::ParamSpec& s)
{
    if (s.skewCentre > s.min && s.skewCentre < s.max) return FloatRange::withCentre (s.min, s.max, s.skewCentre);
    return { s.min, s.max };
}

std::string SpecParam::valueToText (float plain) const
{
    char buf[48];
    std::snprintf (buf, sizeof (buf), "%.*f", std::max (0, spec.decimals), plain);
    std::string text = buf;
    if (spec.unit == ":1" || spec.unit == "%") return text + spec.unit;
    return spec.unit.empty() ? text : text + " " + spec.unit;
}

std::string QuickDbParam::valueToText (float plain) const
{
    if (offAtMinimum && plain <= range().min + 0.05f) return "Off";
    char buf[32];
    const bool sign = range().min < 0.0f && range().max > 0.0f;   // GAIN: "+2.0 dB"
    std::snprintf (buf, sizeof (buf), sign ? "%+.*f dB" : "%.*f dB", std::abs (plain) < 9.95f ? 1 : 0, plain);
    return buf;
}

SectionGroup::SectionGroup (Section s)
    : ParameterGroup (sections()[(size_t) s].name), section (s),
      on ("On", sections()[(size_t) s].onByDefault, { .versionHint = s == duck ? 6 : 1 })
{
    add (on);
    onQuickSlot = quickSlotOf (sections()[(size_t) s].name + "/On");
    if (s == eq)
    {
        eqChannels = std::make_unique<ChoiceParam> ("Channels", Vector<std::string> { "Stereo", "Mid", "Side" }, 0,
                                                    ParameterOptions { .versionHint = 1 });
        add (*eqChannels);
    }
    const auto& info = sections()[(size_t) s];
    const auto effect = fx::createEffect (info.effect);
    const auto& specs = effect->params();
    auto shows = [&info] (const std::string& n)
    {
        return info.shown.empty() || std::find (info.shown.begin(), info.shown.end(), n) != info.shown.end();
    };
    const int hint = s == duck ? 6 : 1;   // (Duck: 0.14.0)
    for (int i = 0; i < (int) specs.size(); ++i)
    {
        const auto& spec = specs[(size_t) i];
        if (! shows (spec.name)) continue;
        std::unique_ptr<Parameter> p;
        if (spec.choices == std::vector<std::string> { "Off", "On" })
            p = std::make_unique<BoolParam> (spec.name, spec.def >= 0.5f, ParameterOptions { .versionHint = hint });
        else if (! spec.choices.empty())
        {
            Vector<std::string> names;
            for (const auto& c : spec.choices) names.add (c);
            p = std::make_unique<ChoiceParam> (spec.name, names, (int) spec.def, ParameterOptions { .versionHint = hint });
        }
        else
            p = std::make_unique<SpecParam> (spec, ParameterOptions { .versionHint = hint });
        settings.push_back ({ p.get(), i });
        quickSlots.push_back (quickSlotOf (info.name + "/" + spec.name));
        add (*p);
        owned.push_back (std::move (p));
    }
}

OxParams::OxParams()
{
    add (input);
    for (int s = 0; s < sectionCount; ++s)
    {
        sectionGroups.push_back (std::make_unique<SectionGroup> ((Section) s));
        add (*sectionGroups.back());
    }
    add (routing, output, quick, panel);
}

// ------------------------------------------------------------------------------------------------ the plug-in
OxPlugin::OxPlugin (bool liteEdition)
    : filtersProbe (fx::createEffect ("Channel EQ")), limiterProbe (fx::createEffect ("Channel Limiter")),
      compressorProbe (fx::createEffect ("Channel Compressor")), lite (liteEdition)
{
    AutoPolarity::Hooks hooks;
    hooks.trackName = [this] { return trackInfo().name; };
    hooks.channels = [this] { return channelsNow; };
    hooks.sampleRate = [this] { return rate; };
    hooks.signsNow = [this]
    {
        const bool inv = params.input.polarity.isOn();
        const int side = channelsNow >= 2 ? params.input.side.getIndex() : 0;
        return std::array<int, 2> { inv && side != 2 ? -1 : 1, inv && side != 1 ? -1 : 1 };
    };
    hooks.apply = [this] (const Proposal& p) { applyPolarity (p); };
    polarity = std::make_unique<AutoPolarity> (std::move (hooks), ! polarityBusForTests.empty() ? polarityBusForTests
                                                                  : lite ? AutoPolarity::liteBus : AutoPolarity::oxBus);
    // its timer lives on the message thread: made there (a host may make the plug-in elsewhere), never after it is gone
    auto start = [this] { polarityTimer = std::make_shared<eacp::Threads::Timer> ([this] { tickPolarity(); }, 10); };
    if (isMessageThread()) start();
    else callOnMessageThread ([weak = std::weak_ptr<int> (alive), start] { if (weak.lock() != nullptr) start(); });
}

OxPlugin::~OxPlugin()
{
    alive.reset();
    polarityTimer.reset();   // (the timer first: it calls into the engine)
}

void OxPlugin::setWithGesture (Parameter& p, float plain)
{
    if (std::abs (p.getValue() - plain) < 1.0e-6f) return;
    auto* l = hostEditListener();
    if (l != nullptr) l->beginParameterEdit (p.index());
    p.setValue (plain);
    if (l != nullptr) { l->performParameterEdit (p.index(), p.getNormalized()); l->endParameterEdit (p.index()); }
}

// Apply (message thread): this track's proposal. Not sure: left Normal (a one-side fix the scan found on its own
// still applies) and marked, for the panel's red ring; no signal: left as it was, marked
void OxPlugin::applyPolarity (const Proposal& p)
{
    if (p.hasSignal)
    {
        const bool stereo = channelsNow >= 2;
        const bool invert = p.invert && (p.sure || (stereo && p.side != 0));
        setWithGesture (params.input.polarity, invert ? 1.0f : 0.0f);
        if (stereo) setWithGesture (params.input.side, invert ? (float) p.side : 0.0f);
    }
    state.polarityAuto = true;
    state.polarityUnsure = ! p.hasSignal || ! p.sure;
    state.markChanged();
}

void OxPlugin::tickPolarity()
{
    polarity->tick();
    tickSides();
}

// (0.15.0, the owner) the sides check, on the message thread: what the audio thread copied since the last tick into
// PolarityScan's PairWatch (it remembers ~8 s of sound), then the mark
int OxPlugin::readSides (float* left, float* right, int n) const noexcept
{
    const uint32_t w = sidesRing.written.load (std::memory_order_acquire);
    if (channelsNow < 2 || n <= 0 || (uint32_t) n > SidesRing::size / 2 || w < (uint32_t) n) return 0;
    for (int i = 0; i < n; ++i)
    {
        const uint32_t at = (w - (uint32_t) n + (uint32_t) i) & (SidesRing::size - 1);
        left[i] = sidesRing.l[at];
        right[i] = sidesRing.r[at];
    }
    return n;
}

void OxPlugin::tickSides()
{
    const double r = sidesRate.load();
    if (r <= 0.0) return;
    if (r != sidesWatchRate)   // (prepared at a new rate: start again)
    {
        sidesWatch.start (r);
        sidesWatchRate = r;
        sidesRing.read = sidesRing.written.load (std::memory_order_acquire);
        sidesShown = sidesPending = sidesHeld = 0;
    }
    auto& ring = sidesRing;
    const uint32_t w = ring.written.load (std::memory_order_acquire);
    if (w - ring.read > SidesRing::size / 2) ring.read = w - SidesRing::size / 2;   // (fell behind: the newest half)
    while (ring.read != w)
    {
        const uint32_t at = ring.read & (SidesRing::size - 1);
        const uint32_t n = std::min (w - ring.read, SidesRing::size - at);
        sidesWatch.feed (ring.l.data() + at, ring.r.data() + at, (int) n);
        ring.read += n;
    }
    const bool stereo = channelsNow >= 2;
    const bool oneSide = stereo && params.input.polarity.isOn() && params.input.side.getIndex() != 0;
    const int flipKey = (params.input.polarity.isOn() ? 4 : 0) + params.input.side.getIndex();
    const bool flipChanged = flipKey != sidesFlipKey;
    sidesFlipKey = flipKey;
    if (! flipChanged && ++sidesTicks % 5 != 0) return;   // (the verdict twice a second; at once when the flip changes)
    int now = 0;
    if (stereo)
    {
        const auto v = sidesWatch.verdict();
        now = v.opposite && ! oneSide ? 1 : v.same && oneSide ? 2 : 0;
    }
    if (now == sidesShown) { sidesPending = now; sidesHeld = 0; return; }
    if (now == 0 && flipChanged) { sidesShown = 0; sidesPending = 0; sidesHeld = 0; return; }   // (the user fixed it)
    if (now != sidesPending) { sidesPending = now; sidesHeld = 0; }
    if (++sidesHeld >= (now == 0 ? 2 : 4)) { sidesShown = now; sidesHeld = 0; }   // (held 1 s to go, 2 s to show)
}

void OxPlugin::notePolarityManual()
{
    if (! state.polarityAuto && ! state.polarityUnsure) return;
    state.polarityAuto = false;
    state.polarityUnsure = false;
    state.markChanged();
}

BusLayout OxPlugin::getBusLayout() const
{
    auto layout = BusLayout {};
    layout.inputs.add ({ "Input", 2 });
    layout.inputs.add ({ .name = "Sidechain", .numChannels = 2, .isMain = false, .activeByDefault = false });
    layout.outputs.add ({ "Output", 2 });
    return layout;
}

// mono or stereo, the same in and out; the sidechain mono or stereo (or absent)
bool OxPlugin::acceptsLayout (const BusLayout& proposed) const
{
    if (proposed.inputs.empty() || proposed.inputs.size() > 2 || proposed.outputs.size() != 1) return false;
    if (! proposed.midiInputs.empty() || ! proposed.midiOutputs.empty()) return false;
    const int in = proposed.inputs[0].numChannels, out = proposed.outputs[0].numChannels;
    if (in != out || in < 1 || in > 2) return false;
    return proposed.inputs.size() < 2 || (proposed.inputs[1].numChannels >= 1 && proposed.inputs[1].numChannels <= 2);
}

float OxPlugin::quickValue (int quickSlot) const noexcept
{
    if (quickSlot < 0 || quickSlot >= quickValueCount) return 0.0f;
    return quickValues (quickFaders())[(size_t) quickSlot].value;
}

float OxPlugin::effectiveValue (const Parameter& param, int quickSlot) const noexcept
{
    return quickSlot >= 0 && quickActive() ? quickValue (quickSlot) : param.getValue();
}

void OxPlugin::applyParameters() noexcept
{
    // Quick mode: its values in place of the parameters it sets (worked out once a block, no allocation); a change
    // glides in each effect as any setting does, and a section switched on or off cross-fades: no click
    const bool voice = quickActive();
    const auto voiced = quickValues (quickFaders());
    auto value = [&] (const Parameter& p, int slot) { return voice && slot >= 0 ? voiced[(size_t) slot].value : p.getValue(); };
    static const int levelSlot = quickSlotOf ("Output/Level");

    auto& s = sound.settings;
    s.trimDb = params.input.trim.decibels();
    s.invert = params.input.polarity.isOn();
    s.invertSide = params.input.side.getIndex();
    s.order = params.routing.order.getIndex();
    s.widthPercent = params.output.width.get();
    // the LEVEL switch's lift: at the output (after the limiter) as a console's output gain; in Quick it went into
    // Quick's GAIN (quickFaders): its limiter keeps the peaks under -1 dBTP
    s.outputDb = value (params.output.level, levelSlot) + (voice ? 0.0f : params.output.liftDb());
    for (const auto& group : params.sectionGroups)
    {
        s.on[(size_t) group->section] = value (group->on, group->onQuickSlot) >= 0.5f;
        auto& effect = sound.effect (group->section);
        for (size_t i = 0; i < group->settings.size(); ++i)
            effect.set (group->settings[i].second, value (*group->settings[i].first, group->quickSlots[i]));
        if (group->eqChannels) s.eqChannels = group->eqChannels->getIndex();
    }
}

void OxPlugin::prepare (const ProcessSpec& spec)
{
    rate = spec.sampleRate;
    maxBlock = std::max (1, spec.maxBlockSize);
    channelsNow = std::max (1, spec.layout.getMainOutputChannels());
    polarity->prepare (maxBlock);
    sidesRate = rate;
    applyParameters();
    sound.prepare (rate, std::max (1, spec.layout.getMainOutputChannels()), maxBlock);
    filtersProbe->prepare (rate, 1, 64);
    limiterProbe->prepare (rate, 1, 64);
    compressorProbe->prepare (rate, 1, 64);
    reportedLatency = latencySamples();
}

void OxPlugin::reset() noexcept { sound.reset(); }

namespace
{
// Whether a sidechain block is the track's own sound (0.14.0, the owner): some hosts hand a plug-in its own input on
// the sidechain when none is chosen (Logic), or a track can be chosen as its own key. Ducking (or a gate / compressor
// on External) would then follow the track itself. The same sound, at any level, correlates fully with the input
// before Ox touches it; another track (a kick under a bass) does not. Silence on either side: not a copy.
bool isOwnSound (const fx::Buffer& in, const fx::Buffer& key)
{
    double xx = 0.0, kk = 0.0, xk = 0.0;
    for (int c = 0; c < in.numChannels(); ++c)
    {
        const int kc = std::min (c, key.numChannels() - 1);
        for (int i = 0; i < in.numFrames(); ++i)
        {
            const double x = in.sampleAt (c, i), k = key.sampleAt (kc, i);
            xx += x * x; kk += k * k; xk += x * k;
        }
    }
    const double floor = 1.0e-10 * in.numFrames();   // (about -100 dBFS)
    return xx > floor && kk > floor && xk / std::sqrt (xx * kk) > 0.999;
}
} // namespace

void OxPlugin::process (ProcessContext& context) noexcept
{
    applyParameters();
    auto& out = context.mainOutput();
    const int n = out.getNumSamples(), ch = out.getNumChannels();
    heardClock.rendered (n);
    const Buffer* key = context.inputs.size() > 1 ? &context.inputs[1] : nullptr;
    const bool keyed = key != nullptr && key->getNumChannels() > 0 && key->getNumSamples() >= n;
    for (int pos = 0; pos < n; pos += maxBlock)   // (a host keeps to maxBlockSize; in pieces if not)
    {
        const int len = std::min (maxBlock, n - pos);
        fx::Buffer audio (out.getChannelPointers(), ch, pos, len);
        {   // auto polarity hears the input (before Ox's own polarity) while a session it takes part in listens
            const float* in[2] { out.getChannelPointers()[0] + pos, ch > 1 ? out.getChannelPointers()[1] + pos : nullptr };
            const auto& ph = context.playhead;
            polarity->listen (ph.isValid && ph.isPlaying, ph.sampleTime + pos, in, std::min (ch, 2), len);
            if (ch >= 2)   // (the sides check: a copy for the timer)
            {
                auto& ring = sidesRing;
                uint32_t w = ring.written.load (std::memory_order_relaxed);
                for (int i = 0; i < len; ++i, ++w)
                {
                    ring.l[w & (SidesRing::size - 1)] = in[0][i];
                    ring.r[w & (SidesRing::size - 1)] = in[1][i];
                }
                ring.written.store (w, std::memory_order_release);
            }
        }
        if (keyed)
        {
            fx::Buffer keyView (key->getChannelPointers(), key->getNumChannels(), pos, len);
            sound.process (audio, isOwnSound (audio, keyView) ? nullptr : &keyView);   // (the track's own sound: no key)
        }
        else
            sound.process (audio, nullptr);
    }
}

int OxPlugin::latencySamples() const noexcept
{
    // what the strip will need with the parameters as they are now (the filters only while their section is on)
    int filtering = 0;
    for (const auto& group : params.sectionGroups)
    {
        auto* probe = group->section == filters ? filtersProbe.get() : group->section == limiter ? limiterProbe.get()
                    : group->section == compressor ? compressorProbe.get() : nullptr;
        if (probe == nullptr) continue;
        for (size_t i = 0; i < group->settings.size(); ++i)
            probe->set (group->settings[i].second, effectiveValue (*group->settings[i].first, group->quickSlots[i]));
        if (group->section == filters) filtering = group->on.isOn() ? probe->latencySamples() : 0;
    }
    return filtering + compressorProbe->latencySamples() + limiterProbe->latencySamples();
}

int OxPlugin::maxLatencySamples() const noexcept { return sound.maxLatencySamples(); }

OwningPointer<Editor> OxPlugin::createEditor() { return EA::makeOwned<OxEditor> (*this); }

std::string OxPlugin::programName (int index) const
{
    const auto& list = presetList();
    return index >= 0 && index < (int) list.size() ? std::string (list[(size_t) index].name) : std::string();
}

std::vector<std::pair<std::string, float>> OxPlugin::presetValues() const
{
    std::vector<std::pair<std::string, float>> out;
    const_cast<OxParams&> (params).forEach ([&out] (Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
                                            { if (inPresets (id)) out.push_back ({ std::string (id), p.getValue() }); });
    return out;
}

std::map<std::string, float> OxPlugin::targetsOf (const std::vector<std::pair<std::string, float>>& values) const
{
    std::map<std::string, float> t;
    std::map<std::string, Parameter*> byPath;
    const_cast<OxParams&> (params).forEach ([&] (Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
    {
        if (! inPresets (id)) return;
        t[std::string (id)] = p.defaultValue();
        byPath[std::string (id)] = &p;
    });
    for (const auto& [path, v] : values)
        if (auto it = byPath.find (path); it != byPath.end())
            t[path] = std::clamp (v, it->second->minValue(), it->second->maxValue());
    return t;
}

std::map<std::string, float> OxPlugin::targetsOfFactory (int index) const
{
    const auto& list = presetList();
    if (index < 0 || index >= (int) list.size()) return {};
    std::vector<std::pair<std::string, float>> v;
    for (const auto& pv : list[(size_t) index].values) v.push_back ({ std::string (pv.path), pv.value });
    return targetsOf (v);
}

// Every parameter back to its default (the panel's own settings and bypass stay), then the preset's values
void OxPlugin::setCurrentProgram (int index)
{
    const auto targets = targetsOfFactory (index);
    if (targets.empty()) return;
    params.forEach ([&targets] (Parameter& p, std::string_view id, std::string_view, bool, bool, auto)
    {
        if (auto it = targets.find (std::string (id)); it != targets.end()) p.setValue (it->second);
    });
    program = index;
    if (isMessageThread()) notePresetSource ({ false, programName (index) });   // (the host's preset menu)
}

bool OxPlugin::equalsProgram (int index, const std::map<std::string, Parameter*>& byId) const
{
    const auto targets = targetsOfFactory (index);
    if (targets.empty()) return false;
    for (const auto& [id, target] : targets)
    {
        auto it = byId.find (id);
        if (it == byId.end()) continue;
        const float span = std::max (1.0e-6f, it->second->maxValue() - it->second->minValue());
        if (std::abs (it->second->getValue() - target) > 1.0e-4f * span) return false;
    }
    return true;
}

int OxPlugin::matchingProgram()
{
    std::map<std::string, Parameter*> byId;
    params.forEach ([&byId] (Parameter& p, std::string_view id, std::string_view, bool, bool, auto) { byId[std::string (id)] = &p; });
    for (int i = 0; i < (int) presetList().size(); ++i)
        if (equalsProgram (i, byId)) return i;
    return -1;
}

int OxPlugin::programNamed (std::string_view presetName) const
{
    if (presetName.empty()) return -1;
    const auto& list = presetList();
    for (int i = 0; i < (int) list.size(); ++i)
        if (list[(size_t) i].name == presetName) return i;
    return -1;
}

void OxPlugin::notePresetSource (const PresetSource& source)
{
    if (source.user == state.presetIsUser && source.name == state.presetName) return;
    state.presetIsUser = source.user;
    state.presetName = source.name;
    state.markChanged();
}

void OxPlugin::programFromState()
{
    std::map<std::string, Parameter*> byId;
    params.forEach ([&byId] (Parameter& p, std::string_view id, std::string_view, bool, bool, auto) { byId[std::string (id)] = &p; });
    const int kept = state.presetIsUser ? -1 : programNamed (state.presetName);
    program = kept >= 0 && equalsProgram (kept, byId) ? kept : matchingProgram();
}

void OxPlugin::loadState (std::string_view data, StateContext context)
{
    StatePlugin::loadState (data, context);
    programFromState();
    ++loads;
}

// (any thread: the parameters only; the preset's name comes with loadStateExceptParameters)
void OxPlugin::loadParameters (std::string_view data, StateContext context)
{
    StatePlugin::loadParameters (data, context);
    program = matchingProgram();
}

void OxPlugin::loadStateExceptParameters (std::string_view data, StateContext context)
{
    StatePlugin::loadStateExceptParameters (data, context);
    programFromState();
    ++loads;
}

bool OxPlugin::takeLatencyChanged() noexcept
{
    const int now = latencySamples();
    if (now == reportedLatency) return false;
    reportedLatency = now;
    return true;
}
} // namespace ox::plugin

namespace MakeASound
{
ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "NY";
    module.manufacturerCode = "NYsy";   // NY's (as Jung, Chop and Mug Synth): Logic lists Ox under NY
    module.version = OX_VERSION_STRING;
#ifdef OX_LITE
    // OxLite (0.9.0): its own bundle and identity, aufx OxLt NYsy
    module.plugins.add ({ .name = "OxLite",
                          .version = OX_VERSION_STRING,
                          .category = Category::Effect,
                          .pluginCode = "OxLt",
                          .create = [] { return EA::makeOwned<ox::plugin::OxPlugin> (true); },
                          .auType = FourCC ("aufx") });
#else
    module.plugins.add ({ .name = "Ox",
                          .version = OX_VERSION_STRING,
                          .category = Category::Effect,
                          .pluginCode = "Oxst",   // aufx Oxst NYsy: the identity songs will know Ox by
                          .create = [] { return EA::makeOwned<ox::plugin::OxPlugin>(); },
                          .auType = FourCC ("aufx") });
#endif
    return module;
}
} // namespace MakeASound
