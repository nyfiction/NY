#include "EeqPlugin.h"
#include "EeqEditor.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <MakeASound/Plugin/Realtime/MessageThread.h>
#include <eacp/Core/Core.h>

namespace eeq
{
namespace
{
using namespace fx::resonance;

// the Resonance EQ's own settings (names, ranges, defaults, units): the parameters are made from them
const std::vector<fx::ParamSpec>& specs()
{
    static const auto list = fx::createEffect ("Resonance EQ")->params();
    return list;
}
const fx::ParamSpec& bandSpec (int band, BandParam p) { return specs()[(size_t) bandParam (band, p)]; }
const fx::ParamSpec& globalSpec (Global g) { return specs()[(size_t) g]; }

FloatRange rangeOf (const fx::ParamSpec& s)
{
    if (s.skewCentre > s.min && s.skewCentre < s.max) return FloatRange::withCentre (s.min, s.max, s.skewCentre);
    return { s.min, s.max };
}

Vector<std::string> choicesOf (const std::vector<std::string>& c)
{
    Vector<std::string> v;
    for (const auto& s : c) v.add (s);
    return v;
}

std::string bandName (int index) { return "Band " + std::to_string (index + 1); }
} // namespace

const std::vector<std::string>& kindNames()
{
    static const std::vector<std::string> names { "-", rs::kindName (rs::Kind::boom), rs::kindName (rs::Kind::mud),
        rs::kindName (rs::Kind::boxy), rs::kindName (rs::Kind::honk), rs::kindName (rs::Kind::harsh),
        rs::kindName (rs::Kind::whistle), rs::kindName (rs::Kind::ring) };
    return names;
}

const std::vector<std::string>& sourceNames()
{
    static const std::vector<std::string> names = []
    {
        std::vector<std::string> n;
        for (int s = 0; s <= (int) rs::Source::mix; ++s) n.push_back (rs::sourceName ((rs::Source) s));
        return n;
    }();
    return names;
}

// ------------------------------------------------------------------------------------------------ parameters
SpecParam::SpecParam (std::string_view n, const fx::ParamSpec& s, ParameterOptions options)
    : FloatParam (n, rangeOf (s), s.def, options), spec (s) {}

std::string SpecParam::valueToText (float plain) const
{
    char buf[48];
    if (spec.unit == "Hz" && plain >= 1000.0f) std::snprintf (buf, sizeof (buf), "%.2f kHz", plain / 1000.0f);
    else std::snprintf (buf, sizeof (buf), "%.*f", std::max (0, spec.decimals), plain);
    std::string text = buf;
    if (spec.unit == "Hz" && plain >= 1000.0f) return text;
    if (spec.unit == "%") return text + "%";
    return spec.unit.empty() ? text : text + " " + spec.unit;
}

// (0.7.0) bands 9-12 came a version later: their versionHint puts them after every older parameter in the host's list
// (Logic automates by that list's index), so a song from before keeps its automation
static ParameterOptions bandOptions (int index, ParameterOptions o = {})
{
    o.versionHint = index >= firstAddedBand ? 1 : 0;
    return o;
}

std::string PopsParam::valueToText (float plain) const
{
    if (plain < 0.5f) return "off";
    char buf[16];
    std::snprintf (buf, sizeof (buf), "%.0f%%", plain);
    return buf;
}

BandGroup::BandGroup (int index)
    : ParameterGroup (bandName (index)), band (index),
      on ("On", false, bandOptions (index)),
      frequency ("Frequency", bandSpec (index, BandParam::frequency), bandOptions (index)),
      cut ("Cut", bandSpec (index, BandParam::cut), bandOptions (index)),
      q ("Q", bandSpec (index, BandParam::q), bandOptions (index)),
      mode ("Mode", choicesOf (bandSpec (index, BandParam::mode).choices), 0, bandOptions (index)),
      threshold ("Threshold", bandSpec (index, BandParam::threshold), bandOptions (index)),
      kind ("Kind", choicesOf (kindNames()), 0, bandOptions (index, { .automatable = false }))
{
    add (on, frequency, cut, q, mode, threshold, kind);
}

FiltersGroup::FiltersGroup() : ParameterGroup ("Filters")
{
    static const auto list = fx::createEffect ("Channel EQ")->params();
    for (int i = 0; i < 8; ++i)   // HPF, HPF frequency, HPF type, HPF resonance, then the same for LPF
    {
        const auto& spec = list[(size_t) i];
        std::unique_ptr<Parameter> p;
        if (spec.choices == std::vector<std::string> { "Off", "On" }) p = std::make_unique<BoolParam> (spec.name, spec.def >= 0.5f);
        else if (! spec.choices.empty()) p = std::make_unique<ChoiceParam> (spec.name, choicesOf (spec.choices), (int) spec.def);
        else p = std::make_unique<SpecParam> (spec.name, spec);
        add (*p);
        owned.push_back (std::move (p));
    }
}

MainGroup::MainGroup()
    : ParameterGroup ("EQ"),
      depth ("Depth", globalSpec (Global::depth)),
      attack ("Attack", globalSpec (Global::attack)),
      release ("Release", globalSpec (Global::release)),
      listen ("Listen", choicesOf (globalSpec (Global::listen).choices), 0, { .automatable = false }),
      output ("Output", globalSpec (Global::output))
{
    add (depth, attack, release, listen, output);
}

LearnGroup::LearnGroup()
    : ParameterGroup ("Learn"), source ("Source", choicesOf (sourceNames()), 0, { .automatable = false })
{
    add (source, sensitivity);
}

EeqParams::EeqParams()
{
    for (int k = 0; k < bandCount; ++k) bands[(size_t) k] = std::make_unique<BandGroup> (k);
    for (int k = 0; k < firstAddedBand; ++k) add (*bands[(size_t) k]);
    add (filters, main, learn, panel);
    for (int k = firstAddedBand; k < bandCount; ++k) add (*bands[(size_t) k]);   // (0.7.0: after the rest)
    add (pops);   // (0.8.0: after those)
}

// ------------------------------------------------------------------------------------------------ the plug-in
EeqPlugin::EeqPlugin() : effect (fx::createEffect ("Resonance EQ")), passes (fx::createEffect ("Channel EQ")), pops (fx::createEffect ("Pop Guard"))
{
    before.prepare (8192);
    after.prepare (8192);
    LearnAll::Hooks hooks;
    hooks.start = [this] { startLearning (true); state.autoLearned = true; };
    hooks.stop = [this] { if (learning.phase() == Learner::Phase::listening) learning.stop(); };
    hooks.status = [this] { return learnStatus(); };
    hooks.name = [this] { return trackNameForTests.empty() ? trackInfo().name : trackNameForTests; };
    hooks.seconds = [this] { return learning.secondsHeard(); };
    // (a drum is known once it is recognised; under General before that: not known yet)
    hooks.source = [this]
    {
        const auto set = (rs::Source) std::clamp (state.params.learn.source.getIndex(), 0, (int) rs::Source::mix);
        const auto heard = learning.recognised().source;
        if (set != rs::Source::general) return (int) set;
        const bool unknown = learning.phase() == Learner::Phase::listening || learning.tooShort();
        return heard == rs::Source::general && unknown ? -1 : (int) heard;
    };
    all = std::make_unique<LearnAll> (std::move (hooks));
    // its timer lives on the message thread: made there (a host may make the plug-in elsewhere), never after it is gone
    auto start = [this] { timer = std::make_shared<eacp::Threads::Timer> ([this] { tickTimer(); }, 10); };
    if (isMessageThread()) start();
    else callOnMessageThread ([weak = std::weak_ptr<int> (alive), start] { if (weak.lock() != nullptr) start(); });
}

EeqPlugin::~EeqPlugin()
{
    alive.reset();
    timer.reset();   // (the timer first: it calls into the plug-in)
    all.reset();
}

void EeqPlugin::tickTimer()
{
    applyIfReady();
    all->tick();
}

LearnAll::Status EeqPlugin::learnStatus() const
{
    switch (learning.phase())
    {
        case Learner::Phase::listening: return LearnAll::listening;
        case Learner::Phase::finishing:
        case Learner::Phase::ready: return LearnAll::working;
        default: break;
    }
    if (appliedRun == learnRuns) return LearnAll::set;
    return learning.tooShort() ? LearnAll::tooLittle : LearnAll::stopped;
}

BusLayout EeqPlugin::getBusLayout() const
{
    auto layout = BusLayout {};
    layout.inputs.add ({ "Input", 2 });
    layout.outputs.add ({ "Output", 2 });
    return layout;
}

// mono or stereo, the same in and out
bool EeqPlugin::acceptsLayout (const BusLayout& proposed) const
{
    if (proposed.inputs.size() != 1 || proposed.outputs.size() != 1) return false;
    if (! proposed.midiInputs.empty() || ! proposed.midiOutputs.empty()) return false;
    const int in = proposed.inputs[0].numChannels, out = proposed.outputs[0].numChannels;
    return in == out && in >= 1 && in <= 2;
}

void EeqPlugin::applyParameters() noexcept
{
    auto& p = state.params;
    auto& e = *effect;
    for (int k = 0; k < bandCount; ++k)
    {
        const auto& b = *p.bands[(size_t) k];
        e.set (bandParam (k, BandParam::on), b.on.isOn() ? 1.0f : 0.0f);
        e.set (bandParam (k, BandParam::frequency), b.frequency.get());
        e.set (bandParam (k, BandParam::cut), b.cut.get());
        e.set (bandParam (k, BandParam::q), b.q.get());
        e.set (bandParam (k, BandParam::mode), (float) b.mode.getIndex());
        e.set (bandParam (k, BandParam::threshold), b.threshold.get());
    }
    e.set (Global::depth, p.main.depth.get());
    e.set (Global::attack, p.main.attack.get());
    e.set (Global::release, p.main.release.get());
    e.set (Global::listen, (float) p.main.listen.getIndex());
    e.set (Global::output, p.main.output.get());
    for (int i = 0; i < (int) p.filters.owned.size(); ++i) passes->set (i, p.filters.owned[(size_t) i]->getValue());
    pops->set (fx::pops::amount, popsWork() ? p.pops.fix.get() : 0.0f);
}

bool EeqPlugin::popsWork() const { return state.params.learn.source.getIndex() == (int) rs::Source::voice; }

int EeqPlugin::latencySamples() const noexcept
{
    // Channel EQ's Vintage filters run at twice the rate through linear-phase half-band filters: 31 samples
    const auto& f = state.params.filters.owned;
    const bool vh = f[0]->getValue() >= 0.5f && (int) f[2]->getValue() == 8, vl = f[4]->getValue() >= 0.5f && (int) f[6]->getValue() == 8;
    return vh || vl ? 31 : 0;
}

bool EeqPlugin::takeLatencyChanged() noexcept
{
    const int now = latencySamples();
    if (now == reportedLatency) return false;
    reportedLatency = now;
    return true;
}

void EeqPlugin::prepare (const ProcessSpec& spec)
{
    rate = spec.sampleRate;
    maxBlock = std::max (1, spec.maxBlockSize);
    applyParameters();
    effect->prepare (rate, std::max (1, spec.layout.getMainOutputChannels()), maxBlock);
    passes->prepare (rate, std::max (1, spec.layout.getMainOutputChannels()), maxBlock);
    pops->prepare (rate, std::max (1, spec.layout.getMainOutputChannels()), maxBlock);
    reportedLatency = latencySamples();
    learning.prepare (rate);
}

void EeqPlugin::reset() noexcept { pops->reset(); passes->reset(); effect->reset(); }

void EeqPlugin::process (ProcessContext& context) noexcept
{
    applyParameters();
    auto& out = context.mainOutput();
    const int n = out.getNumSamples(), ch = out.getNumChannels();
    if (ch <= 0 || n <= 0) return;
    heardClock.rendered (n);
    const float* left = out.getChannelPointers()[0];
    const float* right = ch > 1 ? out.getChannelPointers()[1] : nullptr;
    learning.push (left, right, n);   // (only while LEARN listens)
    before.push (left, right, n);
    for (int pos = 0; pos < n; pos += maxBlock)   // (a host keeps to maxBlockSize; in pieces if not)
    {
        fx::Buffer audio (out.getChannelPointers(), ch, pos, std::min (maxBlock, n - pos));
        pops->process (audio);     // (POPS off, or not Voice: untouched)
        passes->process (audio);   // (both off: untouched)
        effect->process (audio);
    }
    after.push (left, right, n);
}

OwningPointer<Editor> EeqPlugin::createEditor() { return EA::makeOwned<EeqEditor> (*this); }

// ------------------------------------------------------------------------------------------------ learning
void EeqPlugin::startLearning (bool forLearnAll)
{
    if (! forLearnAll && all != nullptr) all->leave();
    // (0.6.0, the owner: "when I press LEARN the plug-in first clears, then starts learning"; LEARN ALL the same, in
    // every Eeq) as CLEAR, but Learn's own settings stay (Source, Sensitivity: how to listen) and so does the
    // analyser's view
    learning.cancel();
    resetParameters (true);
    state.learned = false;
    const auto source = (rs::Source) std::clamp (state.params.learn.source.getIndex(), 0, (int) rs::Source::mix);
    auto settings = rs::settingsFor (source);
    settings.sensitivity *= state.params.learn.sensitivity.get() / 100.0f;
    settings.maxFindings = bandCount;
    ++learnRuns;
    learning.start (settings);
}

void EeqPlugin::setWithGesture (Parameter& p, float plain)
{
    auto* host = hostEditListener();
    if (host) host->beginParameterEdit (p.index());
    p.setValue (std::clamp (plain, p.minValue(), p.maxValue()));
    if (host) host->performParameterEdit (p.index(), p.getNormalized());
    if (host) host->endParameterEdit (p.index());
}

int EeqPlugin::applyFindings (const std::vector<rs::Finding>& findings, double releaseMs)
{
    if (releaseMs >= 0.0) setWithGesture (state.params.main.release, (float) releaseMs);
    int used = 0;
    for (int k = 0; k < bandCount; ++k)
    {
        auto& b = *state.params.bands[(size_t) k];
        if (k < (int) findings.size())
        {
            const auto& f = findings[(size_t) k];
            setWithGesture (b.frequency, f.hz);
            setWithGesture (b.q, f.q);
            setWithGesture (b.cut, f.cutDb);
            setWithGesture (b.mode, f.dynamic ? 1.0f : 0.0f);
            setWithGesture (b.threshold, f.thresholdDb);
            setWithGesture (b.kind, (float) ((int) f.kind + 1));
            setWithGesture (b.on, 1.0f);
            ++used;
        }
        else
        {
            setWithGesture (b.on, 0.0f);
            setWithGesture (b.kind, 0.0f);
        }
    }
    return used;
}

void EeqPlugin::clearAll()
{
    learning.cancel();
    if (all != nullptr) all->leave();
    resetParameters (false);
    state.learned = false;
    state.autoLearned = true;
}

void EeqPlugin::resetParameters (bool forLearn)
{
    auto& p = state.params;
    p.forEach ([&] (Parameter& q, std::string_view, std::string_view, bool, bool, auto)
    {
        if (&q == &p.learn.source) return;
        if (forLearn && (&q == &p.learn.sensitivity || &q == &p.panel.analyser)) return;
        setWithGesture (q, q.defaultValue());
    });
}

bool EeqPlugin::takeAutoLearn()
{
    if (state.learned || state.autoLearned) return false;
    state.autoLearned = true;
    return true;
}

int EeqPlugin::applyIfReady()
{
    std::vector<rs::Finding> findings;
    if (! learning.takeReady (findings)) return 0;
    state.learned = true;
    appliedRun = learnRuns;
    ++appliedRuns;
    // (0.8.0) on Voice, pops heard: POPS on (LEARN cleared it to off first)
    if (popsWork() && learning.popsHeard() >= Learner::popsForFix) setWithGesture (state.params.pops.fix, learnedPops);
    return std::max (1, applyFindings (findings, learning.releaseMs()));   // (none found: every band off; still "applied")
}
} // namespace eeq

namespace MakeASound
{
ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "NY";
    module.manufacturerCode = "NYsy";   // NY's (as Ox, Jung, Chop and Mug Synth): Logic lists Eeq under NY
    module.version = EEQ_VERSION_STRING;
    module.plugins.add ({ .name = "Eeq",
                          .version = EEQ_VERSION_STRING,
                          .category = Category::Effect,
                          .pluginCode = "Eeqx",   // aufx Eeqx NYsy: the identity songs will know Eeq by
                          .create = [] { return EA::makeOwned<eeq::EeqPlugin>(); },
                          .auType = FourCC ("aufx") });
    return module;
}
} // namespace MakeASound
