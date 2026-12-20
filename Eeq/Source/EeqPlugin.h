// Eeq as a plug-in (makeasound; Audio Unit on macOS, VST3 on Windows): EQ sweeping done for you. LEARN listens to the
// sound (Learn.h, ResonanceScan) and sets up to twelve narrow cut bands on the resonances it finds (ringing,
// whistling, boxiness, mud); each band is Static or Dynamic (cuts only while its resonance sounds). Before them a
// high-pass and a low-pass (the owner, 2026-12-16: both off by default), Channel EQ's (Ox's filters: clean 6-48 dB or
// Mug Synth's characters). The sound is EffectsCore's (Channel EQ, then Resonance EQ). Identity: "NY: Eeq",
// aufx Eeqx NYsy. Latency: 0, unless a filter is on in its Vintage type (31 samples).
//
// Parameter ids are what songs keep ("Band 3/Cut", "EQ/Depth"): never rename a group or a parameter, never remove
// one; add new ones with a higher versionHint.
#pragma once

#include "Learn.h"
#include "LearnAll.h"
#include <EffectsCore/EffectsCore.h>
#include <HeardTime/HeardTime.h>
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace eacp::Threads { class Timer; }

namespace eeq
{
using namespace MakeASound;

constexpr int bandCount = fx::ResonanceView::bands;   // 12 (0.7.0, the owner; 8 before)
constexpr int firstAddedBand = 8;                      // bands 9-12 came in 0.7.0
const std::vector<std::string>& kindNames();     // "-", then ResonanceScan's kinds ("Boom" ... "Ring")
const std::vector<std::string>& sourceNames();   // ResonanceScan's sources ("General" ... "Mix / Room")

// A float parameter that reads as the effect writes its value ("-6.0 dB", "315 Hz")
class SpecParam : public FloatParam
{
public:
    SpecParam (std::string_view name, const fx::ParamSpec& s, ParameterOptions options = {});
    std::string valueToText (float plain) const override;
private:
    fx::ParamSpec spec;
};

struct BandGroup : ParameterGroup
{
    explicit BandGroup (int index);
    int band;
    BoolParam on;
    SpecParam frequency, cut, q;
    ChoiceParam mode;
    SpecParam threshold;
    ChoiceParam kind;   // what Learn called it (a label for the panel; not automatable)
};

// HPF and LPF: Channel EQ's first eight settings, under their own names ("Filters/HPF frequency")
struct FiltersGroup : ParameterGroup
{
    FiltersGroup();
    std::vector<std::unique_ptr<Parameter>> owned;   // in Channel EQ's order (its indices 0..7)
};

struct MainGroup : ParameterGroup
{
    MainGroup();
    SpecParam depth, attack, release;
    ChoiceParam listen;
    SpecParam output;
};

struct LearnGroup : ParameterGroup
{
    LearnGroup();
    ChoiceParam source;
    FloatParam sensitivity { "Sensitivity", FloatRange { 50.0f, 200.0f }, 100.0f, { .label = "%", .automatable = false } };
};

// (0.8.0, the owner: "vocalists singing B and P sounds too close to the mic") POPS: EffectsCore's Pop Guard, first in
// the chain, how much it takes the thump out of a plosive (0 = off, the default). It works only while Learn/Source is
// Voice (the owner); LEARN on Voice sets it when it hears pops. Added after every older parameter (versionHint 2).
class PopsParam : public FloatParam
{
public:
    PopsParam() : FloatParam ("Fix", FloatRange { 0.0f, 100.0f }, 0.0f, { .label = "%", .versionHint = 2 }) {}
    std::string valueToText (float plain) const override;
};

struct PopsGroup : ParameterGroup
{
    PopsGroup() : ParameterGroup ("Pops") { add (fix); }
    PopsParam fix;
};

struct PanelGroup : ParameterGroup
{
    PanelGroup() : ParameterGroup ("Panel") { add (analyser); }
    ChoiceParam analyser { "Analyser", { "Before + after", "After", "Before", "Off" }, 0, { .automatable = false } };
};

struct EeqParams : ParameterGroup
{
    EeqParams();
    std::array<std::unique_ptr<BandGroup>, bandCount> bands;
    FiltersGroup filters;
    MainGroup main;
    LearnGroup learn;
    PanelGroup panel;
    PopsGroup pops;   // (0.8.0)
};

// What a song keeps beside the parameters: whether Learn has set this Eeq up (0.3.0, the owner: opening the panel of
// an Eeq that has not learned starts Learn). A song from before 0.3.0 counts as learned if any band is on.
struct EeqState : State<EeqParams>
{
    bool learned = false;
    // (0.3.1) the panel has started Learn by itself once: it never does again (after CLEAR neither: a cleared Eeq
    // stays cleared when its window opens again)
    bool autoLearned = false;
    void reflect (Miro::Reflector& ref) override
    {
        State::reflect (ref);
        ref["autoLearned"](autoLearned);
        if (ref.isSaving()) { ref["learned"](learned); return; }
        int stored = -1;
        ref["learned"](stored);
        if (stored < 0)
        {
            stored = 0;
            for (auto& b : params.bands) if (b->on.getValue() >= 0.5f) stored = 1;
        }
        learned = stored > 0;
    }
};

class EeqPlugin : public StatePlugin<EeqState>, public ny::HostLatencyTarget
{
public:
    EeqPlugin();
    ~EeqPlugin() override;
    std::string_view name() const override { return "Eeq"; }
    BusLayout getBusLayout() const override;
    bool acceptsLayout (const BusLayout& proposed) const override;
    void prepare (const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process (ProcessContext& context) noexcept override;
    int tailSamples() const noexcept override { return (int) (0.5 * rate); }
    int latencySamples() const noexcept override;
    int maxLatencySamples() const noexcept override { return 31; }
    bool takeLatencyChanged() noexcept override;
    OwningPointer<Editor> createEditor() override;   // Eeq's panel (EeqEditor.cpp)

    EeqParams& parameters() { return state.params; }
    void applyParameters() noexcept;    // the parameters into the EQ (each block; tests)
    fx::Effect& eq() { return *effect; }
    fx::Effect& filters() { return *passes; }
    fx::Effect& popGuard() { return *pops; }
    bool popsWork() const;   // POPS acts only while Learn/Source is Voice
    static constexpr float learnedPops = 50.0f;   // what LEARN on Voice sets POPS to when it heard pops
    double sampleRate() const { return rate; }

    // LEARN (message thread): listen with the Learn group's source and sensitivity; stop; and the findings into the
    // bands (with host gestures, so automation and undo see them): band k = the k-th finding by frequency, the rest
    // switched off. Returns how many bands it set.
    Learner& learner() { return learning; }
    // clears this Eeq first (0.6.0: all but Source, Sensitivity and the analyser's view), then listens (not for LEARN
    // ALL: this Eeq leaves LEARN ALL's request)
    void startLearning (bool forLearnAll = false);
    // (0.5.0, the owner) and MAIN's Release as Learn proposes it (ms; < 0: left as it is): on a drum that rings, long
    // enough to hold the cut from hit to hit; the user may change it after
    int applyFindings (const std::vector<rs::Finding>& findings, double releaseMs = -1.0);
    int applyIfReady();   // the timers' (the plug-in's, the panel's): a finished Learn's result, once (0: none)
    // how many Learns have been applied so far (the panel tells "Set 3 bands" when this changes) and what the last
    // one set (bands on)
    int learnsApplied() const { return appliedRuns; }
    // CLEAR (the owner, 2026-12-16: "every click on that button always resets the plug-in entirely, except for its
    // mode"): any Learn stops; every parameter but Learn/Source back to its default, each with a host gesture, every
    // time (also one that already is: the host hears it); not learned. Learn does not start by itself afterwards.
    void clearAll();
    bool hasLearned() const { return state.learned; }
    // the panel opening: true once, for an Eeq that has never learned (then it starts Learn)
    bool takeAutoLearn();

    // LEARN ALL (0.4.0): every Eeq in the project learns (LearnAll.h); the plug-in's own 10 Hz timer (message thread)
    // answers the requests and applies a finished Learn, so instances whose panels are closed take part as well
    LearnAll& learnAll() { return *all; }
    void tickTimer();   // the timer's (tests call it)
    std::string trackNameForTests;   // tests: the track's name (a host says it through trackInfo())

    // what the panel draws: the input before the EQ and the output after it
    fx::SampleTap before, after;
    ny::HeardClock heardClock;   // (0.9.1) how long after Eeq has a block it is heard: the panel's live displays wait as long
    void hostLatency (double seconds) noexcept override { heardClock.hostSays (seconds); }   // (the host's own figure)
    void hostLatencySamples (double samples) noexcept override { heardClock.hostSaysSamples (samples); }   // (0.9.2: VST3, HeardTime 1.2.0)

private:
    std::unique_ptr<fx::Effect> effect, passes;   // Resonance EQ; Channel EQ for the HPF and LPF only
    std::unique_ptr<fx::Effect> pops;             // (0.8.0) Pop Guard, before both
    Learner learning;
    int learnRuns = 0, appliedRuns = 0, appliedRun = -1;   // Learns started, applied; the run last applied
    std::unique_ptr<LearnAll> all;
    std::shared_ptr<eacp::Threads::Timer> timer;
    std::shared_ptr<int> alive = std::make_shared<int> (0);
    LearnAll::Status learnStatus() const;
    int reportedLatency = 0;
    double rate = 48000.0;
    int maxBlock = 512;
    void setWithGesture (Parameter& p, float plain);
    // every parameter to its default with a host gesture, but Learn/Source (CLEAR); for LEARN, also Learn/Sensitivity
    // and the analyser's view
    void resetParameters (bool forLearn);
};
} // namespace eeq
