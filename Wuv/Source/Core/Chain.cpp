#include "Chain.h"
#include "Progress.h"
#include "Restoration.h"
#include "Text.h"
#include <optional>
#include <mutex>
#include "Process.h"
#include "Loudness.h"
#include "RoomTone.h"
#include "Analysis.h"

namespace wuv
{
namespace
{
// ---------------------------------------------------------------------------------------- Normalize step
class NormalizeStep : public Effect
{
public:
    NormalizeStep() : Effect ("Normalize", {
        // (1.0.15) "True peak ceiling": only turns down, and only if the peaks between the samples go over the target
        { "Target type", {}, 0, 3, 0, 0, { "Loudness (LUFS)", "RMS level (dB)", "Peak level (dBFS)", "True peak ceiling (dBTP)" }, 0 },
        { "Target", "dB", -40, 0, -16, 0, {}, 1 } }) {}
    std::atomic<float> previewGain { 1.0f };

    void prepare (double, int, int) override {}
    void reset() override {}
    void process (fx::Buffer& b) override { b.multiply (previewGain.load()); }
    float gainDbFor (const Buffer& in, double rate) const
    {
        const int mode = (int) get (0);
        const float target = get (1);
        if (mode == 3) return std::min (0.0f, target - truePeakDb (in, 0, in.numFrames(), -1));
        if (mode == 2) return peakNormalizeGainDb (in, -1, target);
        // (1.2.0) one side of a two-microphone recording: the level of that person's own turns. RMS is the mean of
        // the channels' power: a voice on one side (or spread over both at constant power) reads half - 3 dB - of what
        // it reads on its own, so it aims 3 dB higher; loudness (LUFS) adds the channels' power, so it aims as it is
        const auto* spans = currentVoiceSpans();
        const Buffer voice = spanAudio (in, spans);
        const float oneSide = spans != nullptr && mode == 1 ? twoMicLevelOffsetDb : 0.0f;
        return oneSide + (mode == 0 ? loudnessNormalizeGainDb (voice, rate, -1, target) : rmsNormalizeGainDb (voice, -1, target));
    }
    bool renderWhole (const fx::Buffer& in, double rate, fx::Buffer& out, bool) const override
    {
        out = in;
        out.multiply (fx::dbToGain (gainDbFor (in, rate), -200.0f));
        return true;
    }
    std::string summary() const override
    {
        const int type = (int) get (0);
        if (type == 3) return "True peak at most " + text::fixed (get (1), 1) + " dBTP";
        return std::string (type == 0 ? "Loudness to " : type == 1 ? "RMS level to " : "Peak level to ")
               + text::fixed (get (1), 1) + (type == 0 ? " LUFS" : type == 1 ? " dB" : " dBFS");
    }
    std::string note() const override
    {
        return "Measures what reaches it (put it after the compressor, before the limiter). Preview uses a gain measured "
               "when it starts.";
    }
};

void setValues (Effect& fx, const std::vector<std::pair<std::string, float>>& values)
{
    for (const auto& [name, value] : values)
        for (size_t i = 0; i < fx.params().size(); ++i)
            if (fx.params()[i].name == name) { fx.set ((int) i, value); break; }
}

using V = std::vector<std::pair<std::string, float>>;
ChainStepSpec step (const char* effect, const char* preset, V values = {}) { return { effect, preset, std::move (values), true, {} }; }
ChainStepSpec plainStep (const char* effect) { return { effect, {}, V {}, true, {} }; }
ChainStepSpec normalizeTo (int type, float target) { return { "Normalize", {}, V { { "Target type", (float) type }, { "Target", target } }, true, {} }; }
// (1.0.16, the owner: zero clipping in every chain) the last step of each: true peaks at most -1 dBTP - it only turns down
ChainStepSpec tpCeiling() { return normalizeTo (3, -1.0f); }
} // namespace

std::unique_ptr<Effect> createNormalizeEffect() { return std::make_unique<NormalizeStep>(); }

// ---------------------------------------------------------------------------------------- the chain
EffectChain::EffectChain() : Effect (typeName, {}) {}

std::vector<EffectChain::Step> EffectChain::steps() const
{
    const std::lock_guard<SpinLock> l (lock);
    return list;
}

void EffectChain::add (std::shared_ptr<Effect> fx, const std::string& preset, int at)
{
    if (fx == nullptr) return;
    if (prepared) { fx->prepare (rate, channels, maxBlock); fx->reset(); }   // ready before the audio thread sees it
    const std::lock_guard<SpinLock> l (lock);
    Step s { std::move (fx), true, preset };
    if (at < 0 || at >= (int) list.size()) list.push_back (std::move (s));
    else list.insert (list.begin() + at, std::move (s));
}

void EffectChain::remove (int index)
{
    std::shared_ptr<Effect> keepAlive;   // freed outside the lock
    const std::lock_guard<SpinLock> l (lock);
    if (index < 0 || index >= (int) list.size()) return;
    keepAlive = list[(size_t) index].effect;
    list.erase (list.begin() + index);
}

void EffectChain::move (int from, int to)
{
    const std::lock_guard<SpinLock> l (lock);
    if (from < 0 || from >= (int) list.size() || to < 0 || to >= (int) list.size() || from == to) return;
    auto s = std::move (list[(size_t) from]);
    list.erase (list.begin() + from);
    list.insert (list.begin() + to, std::move (s));
}

void EffectChain::setOn (int index, bool on)
{
    const std::lock_guard<SpinLock> l (lock);
    if (index >= 0 && index < (int) list.size()) list[(size_t) index].on = on;
}

bool EffectChain::retune (int index, const RoomTuning& t)
{
    std::shared_ptr<Effect> fx;
    {
        const std::lock_guard<SpinLock> l (lock);
        if (index < 0 || index >= (int) list.size()) return false;
        auto& st = list[(size_t) index];
        if (! tunedByRoomTone (*st.effect)) return false;
        if (st.untuned.empty())
        {
            for (int k = 0; k < (int) st.effect->params().size(); ++k) st.untuned.push_back (st.effect->get (k));
            st.untunedPreset = st.preset;
        }
        fx = st.effect;
    }
    std::vector<float> own;
    { const std::lock_guard<SpinLock> l (lock); own = list[(size_t) index].untuned; }
    for (int k = 0; k < (int) own.size(); ++k) fx->set (k, own[(size_t) k]);
    const bool changed = applyRoomTuning (*fx, t);
    const std::lock_guard<SpinLock> l (lock);
    list[(size_t) index].preset = changed ? std::string ("Tuned by Room Tone Analysis") : list[(size_t) index].untunedPreset;
    return changed;
}

void EffectChain::forgetTuning (int index)
{
    const std::lock_guard<SpinLock> l (lock);
    if (index >= 0 && index < (int) list.size()) { list[(size_t) index].untuned.clear(); list[(size_t) index].untunedPreset = {}; }
}

void EffectChain::setPresetLabel (int index, const std::string& p)
{
    const std::lock_guard<SpinLock> l (lock);
    if (index >= 0 && index < (int) list.size()) list[(size_t) index].preset = p;
}

void EffectChain::clear()
{
    std::vector<Step> old;
    {
        const std::lock_guard<SpinLock> l (lock);
        old.swap (list);
    }
}

bool EffectChain::hasRoomAnalysis() const
{
    for (const auto& s : steps()) if (s.on && s.effect->name() == "Room Tone Analysis") return true;
    return false;
}

void EffectChain::tuneFromRoomTone (int index, const Buffer& selection, double r)
{
    const auto all = steps();
    if (! (index >= 0 && index < (int) all.size()) || all[(size_t) index].effect->name() != "Room Tone Analysis") return;
    Buffer cur = selection;
    for (int i = 0; i < index; ++i)
        if (all[(size_t) i].on) cur = renderEffect (*all[(size_t) i].effect, cur, r, false);
    const auto tuning = analyseRoomTone (cur, r, roomToneOptionsOf (*all[(size_t) index].effect));
    setLastRoomTuning (*all[(size_t) index].effect, tuning);
    Buffer after = cur;
    bool any = false, filtersDone = false;
    const auto tunedHere = stepsTunedByRoomTone (all);
    for (size_t i = (size_t) index + 1; i < all.size(); ++i)
    {
        const auto& s = all[i];
        if (! s.on) continue;
        if (s.effect->name() == "Room Tone Analysis") break;
        if (tunedHere[i] && retune ((int) i, tuning)) any = true;   // the filters right after it, and (0.24.0) the noise reduction
        const bool filter = s.effect->name() == "High-pass" || s.effect->name() == "Parametric EQ";
        if (filter && ! filtersDone) after = renderEffect (*s.effect, after, r, false);
        else filtersDone = true;   // (what the filters did is measured; the steps after them are only set)
    }
    if (tuning.found)   // what those filters do to this selection, as on Apply
        setRoomInfluence (*all[(size_t) index].effect, measureRoomInfluence (cur, after, r, tuning));
    (void) any;
}

bool EffectChain::hasNormalize() const
{
    for (const auto& s : steps()) if (s.on && s.effect->name() == "Normalize") return true;
    return false;
}

void EffectChain::estimateForPreview (const Buffer& selection, double r, bool roomToo)
{
    if (! needsEstimate()) return;
    const auto all = steps();
    Buffer cur = copyRange (selection, 0, std::min<std::int64_t> (selection.numFrames(), (std::int64_t) (60.0 * r)));
    std::optional<RoomTuning> tuning;
    const auto tunedHere = stepsTunedByRoomTone (all);
    for (size_t i = 0; i < all.size(); ++i)
    {
        const auto& s = all[i];
        if (! s.on) continue;
        if (s.effect->name() == "Room Tone Analysis")
        {
            tuning.reset();
            if (roomToo)
            {
                tuning = analyseRoomTone (cur, r, roomToneOptionsOf (*s.effect));
                setLastRoomTuning (*s.effect, *tuning);
            }
            continue;
        }
        if (tuning && tunedHere[i]) retune ((int) i, *tuning);   // the steps themselves: the window shows the values
        if (auto* n = dynamic_cast<NormalizeStep*> (s.effect.get()))
        {
            const float db = n->gainDbFor (cur, r);
            n->previewGain = fx::dbToGain (db);
            applyGain (cur, -1, db);
        }
        else
            cur = renderEffect (*s.effect, cur, r, false);
    }
}

void EffectChain::prepare (double r, int ch, int max)
{
    const auto all = steps();
    for (const auto& s : all) s.effect->prepare (r, ch, max);
    rate = r; channels = ch; maxBlock = max; prepared = true;
}

void EffectChain::reset()
{
    for (const auto& s : steps()) s.effect->reset();
}

void EffectChain::process (fx::Buffer& b)
{
    std::unique_lock<SpinLock> l (lock, std::try_to_lock);
    if (! l.owns_lock() || bypassAll.load()) return;   // being edited this very moment: pass the sound through
    for (auto& s : list)
        if (s.on) s.effect->process (b);
}

double EffectChain::tailSeconds() const
{
    double t = 0.0;
    for (const auto& s : steps()) if (s.on) t += s.effect->tailSeconds();
    return t;
}

bool EffectChain::renderWhole (const fx::Buffer& fin, double r, fx::Buffer& fout, bool withTail) const
{
    if (twoMicResult) *twoMicResult = {};
    if (eqApplied) eqApplied->clear();
    if (eqShapes) { *eqShapes = {}; eqShapes->rate = r; }
    if (fin.numChannels() == 2 && hasRoomAnalysis())
    {
        const TwoMicFinding found = twoMics ? *twoMics : findTwoMics (fin, r);
        if (found.found) return renderTwoMics (fin, r, fout, withTail, found);
    }
    const auto all = steps();
    int stepCount = 0;
    for (const auto& s : all) if (s.on) ++stepCount;
    return renderSteps (fin, r, fout, withTail, all, {}, 0, stepCount, eqApplied.get(), eqShapes ? &eqShapes->sides[0] : nullptr);
}

bool isEqStep (const std::string& n)
{
    return n == "High-pass" || n == "Low-pass" || n == "Band-pass" || n == "Parametric EQ" || n == "Graphic EQ"
        || n == "Notch / Hum Remover" || n == voiceToneName || n == voicePresenceName;
}

std::vector<float> EqShapes::curve (int side, bool post, int points, double lo, double hi) const
{
    std::vector<float> out ((size_t) std::max (2, points), 0.0f);
    const auto& list = post ? sides[(size_t) std::clamp (side, 0, 1)].post : sides[(size_t) std::clamp (side, 0, 1)].pre;
    for (size_t i = 0; i < out.size(); ++i)
    {
        const double f = lo * std::pow (hi / lo, (double) i / (double) (out.size() - 1));
        double db = 0;
        for (const auto& e : list)
            if (const double m = e->magnitudeAt (f, rate); m > 0) db += 20.0 * std::log10 (m);
        out[i] = (float) db;
    }
    return out;
}

std::string eqBlock (const std::vector<std::string>& lines, const std::string& heading)
{
    std::string s = heading;
    for (const auto& l : lines) s += "\n  " + l;
    if (lines.empty()) s += "\n  none";
    return s;
}

// 1.2.0: each side alone through the steps (its own noise estimate, its own room analysis, levels from its own
// turns), then the spill turned down, the voices placed, and a limiter if placing them raised the peaks
bool EffectChain::renderTwoMics (const Buffer& in, double r, Buffer& out, bool withTail, const TwoMicFinding& found) const
{
    const auto all = steps();
    int stepCount = 0;
    for (const auto& s : all) if (s.on) ++stepCount;
    const bool place = twoMicSpread != TwoMicSpread::keep;
    const int total = 2 * stepCount + (place ? 1 : 0);
    std::array<Buffer, 2> sides;
    TwoMicResult result;
    result.finding = found;
    result.spread = twoMicSpread;
    for (int c = 0; c < 2; ++c)
    {
        Buffer mono (1, in.numFrames());
        mono.copyIn (0, 0, in, c, 0, in.numFrames());
        auto mine = all;
        for (auto& s : mine)   // an estimated noise profile: this side's own (a captured one stays)
            if (s.on && s.effect->name() == "Noise Reduction")
                if (auto p = noiseProfileOf (*s.effect); p == nullptr || p->automatic)
                {
                    std::shared_ptr<Effect> copy (cloneEffect (*s.effect));
                    setNoiseProfile (*copy, captureNoiseProfile (mono, r, -1, true));
                    s.effect = copy;
                }
        const ScopedVoiceSpans voice (&found.turns[(size_t) c]);
        renderSteps (mono, r, sides[(size_t) c], withTail, mine, c == 0 ? "Left microphone: " : "Right microphone: ",
                     c * stepCount, total, &result.eq[(size_t) c], eqShapes ? &eqShapes->sides[(size_t) c] : nullptr);
        for (const auto& s : mine)
            if (s.on && s.effect->name() == "Room Tone Analysis")
                result.roomReports[(size_t) c] = roomReportOf (*s.effect).text();
    }
    if (eqShapes) eqShapes->twoSides = true;
    const int n = std::max (sides[0].numFrames(), sides[1].numFrames());
    Buffer stereo (2, n);
    stereo.clear (0, 0, n);
    stereo.clear (1, 0, n);
    for (int c = 0; c < 2; ++c) stereo.copyIn (c, 0, sides[(size_t) c], 0, 0, sides[(size_t) c].numFrames());
    {   // how much each side's chain raised its person (on their turns): the one raised more gets its spill down further
        std::array<float, 2> raised {};
        for (int c = 0; c < 2; ++c)
        {
            const Buffer before = spanAudio (in, &found.turns[(size_t) c]);
            const Buffer after = spanAudio (sides[(size_t) c], &found.turns[(size_t) c]);
            raised[(size_t) c] = toDb (measure (after, 0, after.numFrames(), -1).rms) - toDb (measure (before, 0, before.numFrames(), 1 << c).rms);
        }
        std::array<float, 2> depth {};
        for (int c = 0; c < 2; ++c)
            depth[(size_t) c] = std::clamp (15.0f + std::max (0.0f, raised[(size_t) c] - raised[(size_t) (1 - c)]), 15.0f, 30.0f);
        reduceSpill (stereo, found, depth);
    }
    // where the sides' peaks ended up: the chain's own ceiling (narrowing must keep under it), never over -0.1 dBTP
    float ceiling = -200.0f;
    for (auto& s : sides) ceiling = std::max (ceiling, truePeakDb (s, 0, s.numFrames(), -1));
    result.ceilingDb = std::clamp (ceiling, -12.0f, -0.1f);
    if (place)   // (asked for beforehand: WuvLab, or a chain set up so; the window asks after the chain instead)
    {
        reportRenderStep (total, total, "Placing the voices");
        stereo = renderEffect (*createNarrowVoicesEffect (twoMicSpread, result.ceilingDb), stereo, r, false);
    }
    result.used = true;
    if (twoMicResult) *twoMicResult = result;
    out = std::move (stereo);
    return true;
}

bool EffectChain::renderSteps (const Buffer& fin, double r, Buffer& fout, bool withTail, const std::vector<Step>& all,
                               const std::string& label, int stepBase, int stepTotal, std::vector<std::string>* eq,
                               EqShapes::Side* shapes) const
{
    size_t firstCompressor = all.size();   // (the shapes: before it, after it)
    for (size_t i = 0; i < all.size(); ++i) if (all[i].on && all[i].effect->name() == "Compressor") { firstCompressor = i; break; }
    Buffer out = fin;
    std::optional<RoomTuning> tuning;
    const Effect* analysis = nullptr;
    Buffer beforeFilters;
    auto measure = [&]
    {
        if (analysis != nullptr && tuning && tuning->found)
            setRoomInfluence (*analysis, measureRoomInfluence (beforeFilters, out, r, *tuning));
        analysis = nullptr;
    };
    const auto tunedHere = stepsTunedByRoomTone (all);
    int stepNumber = stepBase;   // (1.0.2: for the progress window)
    for (size_t i = 0; i < all.size(); ++i)
    {
        const auto& s = all[i];
        if (! s.on) continue;
        reportRenderStep (++stepNumber, stepTotal, label + s.effect->displayName());
        const bool filter = s.effect->name() == "High-pass" || s.effect->name() == "Parametric EQ";
        if (s.effect->name() == "Room Tone Analysis")
        {
            measure();
            tuning = analyseRoomTone (out, r, roomToneOptionsOf (*s.effect));
            setLastRoomTuning (*s.effect, *tuning);
            analysis = s.effect.get();
            beforeFilters = out;
            continue;
        }
        if (! filter) measure();   // the filters it tunes are done: what did they do?
        std::shared_ptr<Effect> used = s.effect;
        bool changedByAnalysis = false;
        if (tuning && tunedHere[i])
        {
            used = std::shared_ptr<Effect> (cloneEffect (*s.effect));
            for (int k = 0; k < (int) s.untuned.size(); ++k) used->set (k, s.untuned[(size_t) k]);   // from its own values
            changedByAnalysis = applyRoomTuning (*used, *tuning);
        }
        out = renderEffect (*used, out, r, withTail);
        if (shapes != nullptr && isEqStep (used->name()))
            (i < firstCompressor ? shapes->pre : shapes->post).push_back (used == s.effect ? std::shared_ptr<Effect> (cloneEffect (*used)) : used);
        if (eq != nullptr)   // (1.2.2) the EQ and filters it ran, for the note
        {
            const auto n = used->name();
            const bool byAnalysis = tuning && tunedHere[i];
            if (n == voiceToneName)   // (1.2.3: the cuts before the compressor, the boosts after it)
                eq->push_back ("Boom / boxiness (Voice Tone, before the compressor): " + voiceToneParts (*used)[0]);
            else if (n == voicePresenceName)
                eq->push_back ("Presence / air (Voice Presence, after the compressor): " + voiceToneParts (*used)[1]);
            else if (n == "High-pass") eq->push_back ("High-pass (rumble" + std::string (changedByAnalysis ? ", raised by the analysis" : "") + "): " + used->summary());
            else if (n == "Low-pass") eq->push_back ("Low-pass: " + used->summary());
            else if (n == "Parametric EQ")
            {
                const auto sum = used->summary();
                const bool flat = sum.empty() || text::containsIgnoringCase (sum, "flat");
                if (byAnalysis) eq->push_back ("Room peaks (EQ, set by the analysis): " + (flat ? std::string ("none") : sum));
                else eq->push_back ("The chain's own EQ" + (s.preset.empty() ? std::string() : " \"" + s.preset + "\"") + ": " + (flat ? std::string ("flat") : sum));
            }
        }
    }
    measure();
    fout = std::move (out);
    return true;
}

bool needsNoiseProfile (const Effect& fx)
{
    if (auto* c = dynamic_cast<const EffectChain*> (&fx))
    {
        for (const auto& s : c->steps()) if (needsNoiseProfile (*s.effect)) return true;
        return false;
    }
    return fx.name() == "Noise Reduction" && noiseProfileOf (fx) == nullptr;
}

void fillMissingNoiseProfiles (Effect& fx, const Buffer& audio, double rate, int channelMask)
{
    if (! needsNoiseProfile (fx)) return;
    std::shared_ptr<const NoiseProfile> estimate;   // (one estimate for every step that needs it)
    auto fill = [&] (Effect& e)
    {
        if (e.name() != "Noise Reduction" || noiseProfileOf (e) != nullptr) return;
        if (estimate == nullptr) estimate = captureNoiseProfile (audio, rate, channelMask, true);
        setNoiseProfile (e, estimate);
    };
    if (auto* c = dynamic_cast<EffectChain*> (&fx)) { for (const auto& s : c->steps()) fill (*s.effect); }
    else fill (fx);
}

void EffectChain::copyStateFrom (const Effect& other)
{
    auto* o = dynamic_cast<const EffectChain*> (&other);
    if (o == nullptr) return;
    clear();
    for (const auto& s : o->steps())
    {
        add (std::shared_ptr<Effect> (cloneEffect (*s.effect)), s.preset);
        setOn ((int) steps().size() - 1, s.on);
        const std::lock_guard<SpinLock> l (lock);
        list.back().untuned = s.untuned;
        list.back().untunedPreset = s.untunedPreset;
    }
    chainName = o->chainName;
    twoMics = o->twoMics;
    twoMicSpread = o->twoMicSpread;
    twoMicResult = o->twoMicResult;
    eqApplied = o->eqApplied;
    eqShapes = o->eqShapes;
}

std::string EffectChain::displayName() const
{
    return chainName.empty() ? std::string ("Effect Chain") : "Chain: " + chainName;
}

// ---------------------------------------------------------------------------------------- recipes
// the steps a Room Tone Analysis before them sets (0.24.0: Noise Reduction too; 0.25.0: Compressor, De-esser)
bool tunedByRoomTone (const Effect& fx)
{
    const auto n = fx.name();
    return n == "High-pass" || n == "Parametric EQ" || n == "Noise Reduction" || n == "Compressor" || n == "De-esser" || n == voiceToneName || n == voicePresenceName;
}

// 0.32.0: which steps an analysis sets - the first step of each kind it tunes after it (a second Parametric EQ, such
// as the voice-over chain's clarity EQ, keeps its own settings)
std::vector<bool> stepsTunedByRoomTone (const std::vector<EffectChain::Step>& all)
{
    std::vector<bool> tuned (all.size(), false);
    std::vector<std::string> seen;
    bool after = false;
    for (size_t i = 0; i < all.size(); ++i)
    {
        if (! all[i].on) continue;
        const auto n = all[i].effect->name();
        if (n == "Room Tone Analysis") { after = true; seen.clear(); continue; }
        if (after && tunedByRoomTone (*all[i].effect) && std::find (seen.begin(), seen.end(), n) == seen.end()) { tuned[i] = true; seen.push_back (n); }
    }
    return tuned;
}

const std::vector<ChainPreset>& factoryChains()
{
    // 1.2.1 (the owner): every voice chain's Room Tone Analysis evens out the voice's tone - after the noise reduction
    // (which hears the recording as it is, and takes off what any boost adds to the background). 1.2.3 (the owner: cut
    // before the compressor, boost after it): Voice Tone (boom, boxiness) before the compressor, Voice Presence
    // (presence, air) after it, before the de-esser (which catches the s's a boost brings up)
    // 0.19.0 (the owner): every voice chain starts its clean-up with digital ticks AND mouth / tongue clicks
    static const std::vector<ChainPreset> chains {
        // 0.16.0 (the owner): the podcast chain, with the high-pass and two narrow cuts set from the room tone in the
        // pauses (0.24.0 / 0.25.0: the noise reduction, compressor and de-esser too); first in the list and the
        // toolbar's default since 0.20.0. 0.32.0 (the owner): the only podcast chain, no longer called "room-matched"
        // (the plain one and the mono one are gone; their names lead here). The podcast distributors' spec (the owner,
        // 2026-12-07): RMS -23 to -18 dB, peaks no higher than -3 dB, noise floor no higher than -60 dB, free of clicks.
        // RMS -20 sits in the middle; it lands near -16 LUFS too (Apple).
        { "Podcast (peaks -3)", "Voice", {
            plainStep ("Room Tone Analysis"), step ("High-pass", "Voice: remove rumble (80 Hz)"), plainStep ("Parametric EQ"),
            step ("Click Removal", "Voice: ticks and mouth clicks"), step ("Noise Reduction", "Voice: podcast (medium)"),
            plainStep (voiceToneName), step ("Compressor", "Podcast: even and present"), plainStep (voicePresenceName), step ("De-esser", "Voice: gentle"), normalizeTo (1, -20),
            step ("Brickwall", "Voice: peaks under -3 dB (ACX, podcasts)"), tpCeiling() } },
        // 0.32.0 (the owner): room-matched like the podcast chain, second in the list. The analysis sets the first EQ
        // (the room's cuts); the clarity EQ after the noise reduction keeps its own settings
        { "Voice-over, broadcast (-23 LUFS)", "Voice", {
            plainStep ("Room Tone Analysis"), step ("High-pass", "Voice: remove rumble (80 Hz)"), plainStep ("Parametric EQ"),
            step ("Click Removal", "Voice: ticks and mouth clicks"), step ("Noise Reduction", "Voice: podcast (medium)"),
            plainStep (voiceToneName), step ("Parametric EQ", "Voice: clarity (podcast)"), step ("Compressor", "Voice-over: punchy, broadcast"),
            plainStep (voicePresenceName), step ("De-esser", "Voice: gentle"), normalizeTo (0, -23), step ("Brickwall", "Mastering: streaming (-1 dBTP)"), tpCeiling() } },
        // 0.32.1 (the owner): room-matched too (the analysis sets the high-pass, an EQ for the room's peaks, the noise
        // reduction and the de-esser)
        { "Audiobook (ACX / Audible)", "Voice", {
            plainStep ("Room Tone Analysis"), step ("High-pass", "Voice: remove rumble (80 Hz)"), plainStep ("Parametric EQ"),
            step ("Click Removal", "Voice: ticks and mouth clicks"), step ("Noise Reduction", "Voice: light, natural"),
            plainStep ("Breath Reduction"),   // (1.0.9, the owner: after Noise Reduction - the cleaned room fills them)
            plainStep (voiceToneName), plainStep (voicePresenceName),   // (no compressor here: one after the other)
            step ("De-esser", "Voice: gentle"), normalizeTo (1, -20), step ("Brickwall", "Voice: peaks under -3 dB (ACX, podcasts)"), tpCeiling() } },
        // 1.0.15 (the owner): "Max" - as loud as it gets without distortion or clipping, sounding like a professional
        // newscaster / a commercial's voice-over (a radio station's compression and limiting). Room-matched clean-up
        // and Breath Reduction (its toolbar button: heavy compression lifts breaths) as the others; then broadcast EQ, two
        // compressors (levelling, then fast density at a set level), -12 LUFS and a look-ahead limiter (true peaks <= -1)
        { "Max", "Voice", {
            step ("Room Tone Analysis", "", V { { "Level after the chain", -11 } }),   // (loud: more noise reduction)
            step ("High-pass", "Voice: remove rumble (80 Hz)"), plainStep ("Parametric EQ"),
            step ("Click Removal", "Voice: ticks and mouth clicks"), step ("Noise Reduction", "Voice: podcast (medium)"),
            plainStep ("Breath Reduction"), plainStep (voiceToneName), step ("Parametric EQ", "Max: broadcast presence"),
            step ("Compressor", "Max: levelling (3:1)"), plainStep (voicePresenceName), step ("De-esser", "Voice: gentle"), normalizeTo (1, -20),
            step ("Compressor", "Max: broadcast density (2.5:1)"),
            step ("Low-pass", "", V { { "Frequency", 15000 }, { "Slope", 2 } }),   // (as FM radio: no edges to overshoot)
            normalizeTo (0, -11.0f),   // (1.0.16: Brickwall, Loud, takes ~0.5-1.5 LU back: ends at -11.2 .. -12.6)
            step ("Brickwall", "Max: loud voice (-1 dBTP)"),
            tpCeiling() } },   // (a rare overshoot between the samples: trimmed, so nothing clips after MP3)
        // 1.0.26 (the owner): "MiniMax" - Max's recipe at about two thirds of its push: the same clean-up, Breath Reduction
        // and broadcast EQ; gentler levelling and density (ratios and makeup ~2/3 of Max's), 2 dB less loud before the
        // limiter (-13 LUFS), and Brickwall's Transparent style instead of Loud
        { "MiniMax", "Voice", {
            step ("Room Tone Analysis", "", V { { "Level after the chain", -13 } }),
            step ("High-pass", "Voice: remove rumble (80 Hz)"), plainStep ("Parametric EQ"),
            step ("Click Removal", "Voice: ticks and mouth clicks"), step ("Noise Reduction", "Voice: podcast (medium)"),
            plainStep ("Breath Reduction"), plainStep (voiceToneName), step ("Parametric EQ", "Max: broadcast presence"),
            step ("Compressor", "MiniMax: levelling (2.3:1)"), plainStep (voicePresenceName), step ("De-esser", "Voice: gentle"), normalizeTo (1, -20),
            step ("Compressor", "MiniMax: density (2:1)"),
            step ("Low-pass", "", V { { "Frequency", 15000 }, { "Slope", 2 } }),
            normalizeTo (0, -13.0f),
            step ("Brickwall", "MiniMax: loud voice (-1 dBTP)"),
            tpCeiling() } },
        { "Vocal polish (pop, rock)", "Vocals", {
            step ("High-pass", "Vocal: in a mix (120 Hz)"), step ("Parametric EQ", "Vocal: air and presence"),
            step ("Compressor", "Vocal: firm (pop, rock)"), step ("De-esser", "Vocal: higher voice"),
            step ("Saturation", "Vocal: warmth"), step ("Reverb", "Vocal: small room"), tpCeiling() } },
        { "Vocal, natural (ballads, jazz)", "Vocals", {
            step ("High-pass", "Vocal: in a mix (120 Hz)"), step ("Compressor", "Vocal: gentle levelling (ballads, jazz)"),
            step ("De-esser", "Vocal: lower voice"), step ("Reverb", "Vocal: hall"), tpCeiling() } },
        { "Master for streaming (-14 LUFS)", "Mastering", {
            step ("High-pass", "Mastering: sub clean-up (30 Hz)"), step ("Parametric EQ", "Mastering: gentle smile"),
            step ("Compressor", "Mastering: glue (2:1, slow)"), normalizeTo (0, -14),
            step ("Brickwall", "Mastering: streaming (-1 dBTP)"), tpCeiling() } },
        { "Master, dynamic (-16 LUFS)", "Mastering", {
            step ("High-pass", "Mastering: sub clean-up (30 Hz)"), step ("Compressor", "Mastering: barely there (1.5:1)"),
            normalizeTo (0, -16), step ("Brickwall", "Mastering: streaming (-1 dBTP)"), tpCeiling() } },
        { "Vinyl transfer clean-up", "Restoration", {
            step ("High-pass", "Mastering: sub clean-up (30 Hz)"), step ("Click Removal", "Vinyl: crackle"),
            step ("Noise Reduction", "Music: tape hiss (gentle)"), tpCeiling() } } };
    return chains;
}

std::vector<std::string> buildChain (EffectChain& chain, const ChainPreset& c, const UserPresets* user)
{
    std::vector<std::string> missing;
    chain.clear();
    chain.chainName = c.name;
    for (const auto& st : c.steps)
    {
        auto fx = std::shared_ptr<Effect> (createEffect (st.effect));
        if (fx == nullptr) { missing.push_back (st.effect); continue; }   // (an Audio Unit: not installed, or skipped)
        if (! st.preset.empty())
        {
            bool found = false;
            const auto name = currentPresetName (st.preset);   // (a saved chain may use a preset's old name)
            for (const auto& p : factoryPresets (st.effect)) if (p.name == name) { applyPreset (*fx, p); found = true; break; }
            if (! found && user != nullptr)
                for (const auto& p : user->forEffect (st.effect)) if (p.name == st.preset) { applyPreset (*fx, p); found = true; break; }
            if (! found) missing.push_back (st.effect + ": " + st.preset);
        }
        setValues (*fx, st.values);
        if (! st.state.empty()) fx->setState (st.state);
        chain.add (fx, st.preset);
        chain.setOn ((int) chain.steps().size() - 1, st.on);
    }
    return missing;
}

ChainPreset chainToPreset (const EffectChain& chain, const std::string& name)
{
    ChainPreset c { name, "Yours", {} };
    for (const auto& s : chain.steps())
    {
        ChainStepSpec st { s.effect->name(), s.preset, {}, s.on, s.effect->getState() };
        for (size_t i = 0; i < s.effect->params().size(); ++i) st.values.emplace_back (s.effect->params()[i].name, s.effect->get ((int) i));
        c.steps.push_back (std::move (st));
    }
    return c;
}
} // namespace wuv
