#pragma once
// Effect chains: several effects run one after another, previewed live and applied as one undo step. A chain is
// itself an Effect, so Preview, Apply, undo and Repeat treat it like any other effect.
//
// Factory chains are the recipes for podcasts, audiobooks, voice-over, vocals and mastering; the user's own are kept
// with their presets (UserPresets). A chain can hold a Normalize step (to LUFS, RMS or peak): it measures whatever
// reaches it, so it belongs after the compressor and before the limiter.
#include "Presets.h"
#include "RoomTone.h"
#include "TwoMics.h"
#include <array>

namespace wuv
{
bool tunedByRoomTone (const Effect&);   // High-pass, Parametric EQ, Noise Reduction (0.24.0), Compressor, De-esser (0.25.0)
// Normalize as a chain step (not in the Effects menu: the Process menu has its own Normalize)
std::unique_ptr<Effect> createNormalizeEffect();
// 1.0.4: Noise Reduction (alone or as chain steps) with no profile yet gets one estimated from the quietest moments of
// `audio` - the audio it is about to clean. Applying calls this inside its render (behind the progress window): the
// estimate takes seconds on a long recording, and done before the render it froze the window with nothing shown.
bool needsNoiseProfile (const Effect&);
void fillMissingNoiseProfiles (Effect&, const Buffer& audio, double rate, int channelMask);

// (2026-12-17, the owner) the EQ shapes a chain applied, before its (first) compressor and after it, for the
// Spectrum panel's curves - per microphone when there were two. Holds the very EQ / filter steps that ran.
struct EqShapes
{
    struct Side { std::vector<std::shared_ptr<Effect>> pre, post; };
    double rate = 48000.0;
    bool twoSides = false;
    std::array<Side, 2> sides;
    bool empty() const { return sides[0].pre.empty() && sides[0].post.empty() && sides[1].pre.empty() && sides[1].post.empty(); }
    // the combined response (dB) at `points` frequencies, log-spaced from lo to hi
    std::vector<float> curve (int side, bool post, int points, double lo, double hi) const;
};
bool isEqStep (const std::string& effectName);   // the EQs and filters (a shape over frequency)

class EffectChain : public Effect
{
public:
    static constexpr const char* typeName = "Effect Chain";
    struct Step
    {
        std::shared_ptr<Effect> effect;
        bool on = true;
        std::string preset;   // what it started from (shown under its name)
        // Tuned by a Room Tone Analysis step: its own values and label from before, which every new analysis
        // starts from again (a high-pass raised for one recording comes down for the next)
        std::vector<float> untuned;
        std::string untunedPreset;
    };

    EffectChain();

    // Editing (on the message thread; safe while the chain is being previewed)
    std::vector<Step> steps() const;
    void add (std::shared_ptr<Effect>, const std::string& preset = {}, int at = -1);
    void remove (int index);
    void move (int from, int to);
    void setOn (int index, bool on);
    void setPresetLabel (int index, const std::string&);
    void clear();
    std::string chainName;
    // 1.2.0: a stereo recording with one microphone per side (TwoMics.h). A chain with a Room Tone Analysis treats
    // each side as its own recording. `twoMics`: found beforehand (the window asked about the spread); null = look
    // on Apply. `twoMicResult` (shared by the chain's copies) says what was done.
    std::shared_ptr<const TwoMicFinding> twoMics;
    TwoMicSpread twoMicSpread = TwoMicSpread::keep;
    std::shared_ptr<TwoMicResult> twoMicResult = std::make_shared<TwoMicResult>();
    // (1.2.2, the owner) every EQ and filter the last Apply ran, one line each, for its note (one side: here; two
    // microphones: in twoMicResult, per side). Shared by the chain's copies.
    std::shared_ptr<std::vector<std::string>> eqApplied = std::make_shared<std::vector<std::string>>();
    std::shared_ptr<EqShapes> eqShapes = std::make_shared<EqShapes>();   // (the curves, the same way)
    std::atomic<bool> bypassAll { false };   // preview only: hear the selection without the chain

    // While previewing, a Normalize step can't measure what's coming: this works out its gain beforehand from (up to
    // the first 30 s of) the selection, run through the steps before it
    // roomToo: a Room Tone Analysis step analyses again (and sets the steps after it); else they stay as they are
    void estimateForPreview (const Buffer& selection, double rate, bool roomToo = true);
    bool hasNormalize() const;
    // A Room Tone Analysis step (0.16.0) tunes the High-pass / Parametric EQ steps after it: on Apply from the whole
    // selection (in copies), for the preview from the selection given here, written into the steps themselves
    bool hasRoomAnalysis() const;
    bool needsEstimate() const { return hasNormalize() || hasRoomAnalysis(); }
    // The Room Tone Analysis step at `index` analyses the selection now (after the steps before it) and sets the
    // High-pass / Parametric EQ steps after it, labelled "Tuned by Room Tone Analysis" (its Analyse button)
    void tuneFromRoomTone (int index, const Buffer& selection, double rate);
    // Sets step `index` from a tuning, starting from its untuned values; its label says so (false: not tunable)
    bool retune (int index, const RoomTuning&);
    // An edit by hand (its Edit window): the values now are its own again
    void forgetTuning (int index);

    void prepare (double rate, int channels, int maxBlock) override;
    void reset() override;
    void process (fx::Buffer&) override;
    double tailSeconds() const override;
    bool renderWhole (const fx::Buffer& in, double rate, fx::Buffer& out, bool withTail) const override;
    void copyStateFrom (const Effect&) override;
    std::string displayName() const override;

private:
    bool renderSteps (const Buffer& in, double rate, Buffer& out, bool withTail, const std::vector<Step>& all,
                      const std::string& label, int stepBase, int stepTotal, std::vector<std::string>* eq,
                      EqShapes::Side* shapes = nullptr) const;
    bool renderTwoMics (const Buffer& in, double rate, Buffer& out, bool withTail, const TwoMicFinding&) const;
    mutable SpinLock lock;
    std::vector<Step> list;
    double rate = 48000.0;
    int channels = 2, maxBlock = 512;
    bool prepared = false;
};

// (1.2.2) the EQ lines as a block for a note ("EQ APPLIED" and one indented line each)
std::string eqBlock (const std::vector<std::string>& lines, const std::string& heading = "EQ APPLIED");

// The factory chains (recipes)
const std::vector<ChainPreset>& factoryChains();
// Fills the chain from a saved one; returns the effects or presets it couldn't find
std::vector<std::string> buildChain (EffectChain&, const ChainPreset&, const UserPresets* user = nullptr);
// The chain as it is now, for saving (every step with all its values)
ChainPreset chainToPreset (const EffectChain&, const std::string& name);
// 0.32.0: for each step, whether a Room Tone Analysis before it sets it (the first step of each kind it tunes)
std::vector<bool> stepsTunedByRoomTone (const std::vector<EffectChain::Step>&);
} // namespace wuv
