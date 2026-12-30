// Caches a pointer to every parameter's real value once, so the audio thread reads plain atomics each block: no
// lookups, strings or allocation. Plain C++ since 1.0.2 (it reads through ParamPort, was JUCE's parameter tree).

#pragma once

#include "ParamIds.h"
#include "ParamPort.h"
#include "BassVoice.h"
#include <algorithm>
#include <cmath>

namespace jung
{
// Caches every parameter's atomic value pointer at construction (message thread), so the
// audio thread reads plain atomics: no string building, lookups or allocation.
class ParameterReader
{
    static const std::atomic<float>* raw (const ParamPort& s, const std::string& id)
    {
        return s.realValue (params::indexOf (id));
    }

public:
    explicit ParameterReader (const ParamPort& s)
    {
        master = raw (s, id::masterVolume);
        keyMode = raw (s, id::keyMode);
        patternKeyLow = raw (s, id::patternKeyLow);
        varAmount = raw (s, id::varAmount);
        varFills = raw (s, id::varFills);
        varMode = raw (s, id::varMode);
        varCycle = raw (s, id::varCycle);
        patPressure = raw (s, id::patPressure);
        patThreshold = raw (s, id::patThreshold);
        patPolyThreshold = raw (s, id::patPolyThreshold);
        pbRange = raw (s, id::pitchBendRange);
        mwMode = raw (s, id::modWheelMode);
        swingParam = raw (s, id::swing);
        outMode = raw (s, id::outputMode);
        presetKeysParam = raw (s, id::presetKeys);
        endOnOneParam = raw (s, id::endOnOne);
        playModeParam = raw (s, id::playMode);   // 1.11.0
        noteHatParam = raw (s, id::noteHat);
        noteShankParam = raw (s, id::noteShank);
        jbOverlap = raw (s, id::jungbass::overlap);
        jbOctave = raw (s, id::jungbass::octave);
        jbTakes = raw (s, id::jungbass::takes);
        jbPress = { raw (s, id::jungbass::pressVib), raw (s, id::jungbass::pressBright), raw (s, id::jungbass::pressLoud) };
        jbWheel = raw (s, id::jungbass::wheel);
        jbBend = raw (s, id::jungbass::bend);
        jbDuckKey = raw (s, id::jungbass::duckKey);
        masterPushParam = raw (s, id::masterPush);
        masterPushByParam = raw (s, id::masterPushBy);
        pressTripletsParam = raw (s, id::pressTriplets);
        pressVelocityParam = raw (s, id::pressVelocity);
        pressIntensityParam = raw (s, id::pressIntensity);
        bassPitchWheelParam = raw (s, id::bass::pitchWheel);
        for (const char* pid : { id::bass::mode, id::bass::keys, id::bass::level, id::bass::pan, id::bass::tune,
                                 id::bass::glide, id::bass::velSens, id::bass::wave, id::bass::detune, id::bass::sub,
                                 id::bass::drive, id::bass::filterType, id::bass::cutoff, id::bass::resonance,
                                 id::bass::filterEnv, id::bass::filterDecay, id::bass::attack, id::bass::decay,
                                 id::bass::sustain, id::bass::release, id::bass::lfoShape, id::bass::lfoRate,
                                 id::bass::lfoSync, id::bass::lfoCutoff, id::bass::lfoPitch,
                                 id::bass::compThreshold, id::bass::duck, id::bass::vibrato,
                                 id::bass::midGain, id::bass::midFreq,
                                 id::bass::lowGain, id::bass::lowFreq, id::bass::lowShape,
                                 id::bass::hiMidGain, id::bass::hiMidFreq, id::bass::velPush })
            bassParams[(size_t) numBass++] = raw (s, pid);
        for (int v = 0; v < numVoices; ++v)
        {
            auto get = [&] (const char* suffix) { return raw (s, voiceParamKey (v, suffix)); };
            auto& p = voices[(size_t) v];
            p = { get (id::mode), get (id::output), get (id::level), get (id::pan), get (id::tune),
                  get (id::decay), get (id::velSens), get (id::choke), get (id::filterType), get (id::cutoff),
                  get (id::resonance), get (id::drive), get (id::model), get (id::freq), get (id::pitchEnv),
                  get (id::pitchDecay), get (id::noiseMix), get (id::noiseDecay), get (id::noiseTone),
                  get (id::click), get (id::sampleStart), get (id::sampleAttack), get (id::sampleHold),
                  get (id::sampleDecay), get (id::slices), get (id::slice), get (id::samplePitch),
                  get (id::sampleLp), get (id::sampleLpRes), get (id::velPush) };
            auto& m = mods[(size_t) v];
            m.lfoRate = get (id::lfoRate);
            m.lfoShape = get (id::lfoShape);
            m.lfoSync = get (id::lfoSync);
            m.lfoRetrig = get (id::lfoRetrig);
            m.envAttack = get (id::modEnvAttack);
            m.envDecay = get (id::modEnvDecay);
            for (int k = 0; k < numModSlots; ++k)
            {
                m.source[k] = raw (s, modParamKey (v, k, id::modSource));
                m.dest[k]   = raw (s, modParamKey (v, k, id::modDest));
                m.amount[k] = raw (s, modParamKey (v, k, id::modAmount));
            }
        }
    }

    float masterDb() const { return master->load (std::memory_order_relaxed); }
    int lowestPatternKey() const { return (int) std::lround (patternKeyLow->load (std::memory_order_relaxed)); }
    float variationAmount() const { return varAmount->load (std::memory_order_relaxed); }
    float variationFills() const { return varFills->load (std::memory_order_relaxed); }
    bool variationPatternOnly() const { return varMode->load (std::memory_order_relaxed) > 0.5f; }
    int variationCycleBars() const { return 4 << std::clamp ((int) std::lround (varCycle->load (std::memory_order_relaxed)), 0, 2); }
    int patternPressureSource() const { return (int) std::lround (patPressure->load (std::memory_order_relaxed)); }
    float patternPressureThreshold() const { return patThreshold->load (std::memory_order_relaxed); }
    float patternPolyThreshold() const { return patPolyThreshold->load (std::memory_order_relaxed); }
    float pitchBendSemitones() const { return pitchBendRangeValue (std::clamp ((int) std::lround (pbRange->load (std::memory_order_relaxed)), 0, 7)); }
    float swing() const { return swingParam->load (std::memory_order_relaxed); }
    bool multiOutput() const { return outMode->load (std::memory_order_relaxed) > 0.5f; }
    bool presetKeysOn() const { return presetKeysParam->load (std::memory_order_relaxed) > 0.5f; }
    bool endOnOne() const { return endOnOneParam->load (std::memory_order_relaxed) > 0.5f; }
    bool notesMode() const { return playModeParam->load (std::memory_order_relaxed) > 0.5f; }   // 1.11.0
    int hatOpenedBy() const { return std::clamp ((int) std::lround (noteHatParam->load (std::memory_order_relaxed)), 0, 2); }
    bool shankKey() const { return noteShankParam->load (std::memory_order_relaxed) > 0.5f; }
    // JungBass (1.11.0)
    bool overlapSlides() const { return jbOverlap->load (std::memory_order_relaxed) < 0.5f; }
    int octave() const { return (int) std::lround (jbOctave->load (std::memory_order_relaxed)); }
    int bassPitch (int key) const { return std::clamp (key + id::jungbass::keyToPitch + 12 * octave(), 0, 127); }   // what a key of JungBass plays
    bool heldTakes() const { return jbTakes->load (std::memory_order_relaxed) < 0.5f; }
    bool pressureAdds (int which) const { return jbPress[(size_t) which]->load (std::memory_order_relaxed) > 0.5f; }   // 0 vibrato, 1 brightness, 2 loudness
    int wheelAdds() const { return (int) std::lround (jbWheel->load (std::memory_order_relaxed)) - 1; }                 // the same, -1 = nothing
    float bassBendSemitones() const { return pitchBendRangeValue (std::clamp ((int) std::lround (jbBend->load (std::memory_order_relaxed)), 0, 7)); }
    bool duckByKick() const { return jbDuckKey->load (std::memory_order_relaxed) < 0.5f; }
    float masterPush() const { return masterPushParam->load (std::memory_order_relaxed); }   // 1.9.0
    bool pressureTriplets() const { return pressTripletsParam->load (std::memory_order_relaxed) > 0.5f; }   // 1.10.0
    bool pressureVelocity() const { return pressVelocityParam->load (std::memory_order_relaxed) > 0.5f; }
    bool pressureIntensity() const { return pressIntensityParam->load (std::memory_order_relaxed) > 0.5f; }
    int masterPushBy() const { return std::clamp ((int) std::lround (masterPushByParam->load (std::memory_order_relaxed)), 0, 2); }
    int modWheelMode() const { return std::clamp ((int) std::lround (mwMode->load (std::memory_order_relaxed)), 0, 2); }
    bool bassHoldMode() const { return bassParams[1]->load (std::memory_order_relaxed) > 0.5f; }
    bool bassPitchWheel() const { return bassPitchWheelParam->load (std::memory_order_relaxed) > 0.5f; }

    void read (BassSettings& b) const
    {
        auto f = [this] (int k) { return bassParams[(size_t) k]->load (std::memory_order_relaxed); };
        auto i = [&] (int k) { return (int) std::lround (f (k)); };
        b.mode = (VoiceMode) i (0);
        b.levelDb = f (2);
        b.pan = f (3);
        b.tuneSemis = f (4);
        b.glideMs = f (5);
        b.velSens = f (6);
        b.wave = (BassWave) std::clamp (i (7), 0, 3);
        b.detuneCents = f (8);
        b.subLevel = f (9);
        b.drive = f (10);
        b.filterType = (FilterType) std::clamp (i (11), 0, 2);
        b.cutoffHz = f (12);
        b.resonance = f (13);
        b.filterEnvOct = f (14);
        b.filterDecayMs = f (15);
        b.attackMs = f (16);
        b.decayMs = f (17);
        b.sustain = f (18);
        b.releaseMs = f (19);
        b.lfoShape = (LfoShape) std::clamp (i (20), 0, 4);
        b.lfoRateHz = f (21);
        b.lfoSyncBeats = lfoSyncBeats (i (22));
        b.lfoToCutoff = f (23);
        b.lfoToPitch = f (24);
        b.compThresholdDb = f (25) > -0.1f ? 0.0f : f (25);   // 0.34.0
        b.duckAmount = f (26) < 0.005f ? 0.0f : f (26);
        b.vibratoCents = f (27) < 0.5f ? 0.0f : f (27);   // 0.64.0
        b.midGainDb = std::abs (f (28)) < 0.05f ? 0.0f : f (28);   // 0.70.0
        b.midFreqHz = f (29);
        b.lowGainDb = std::abs (f (30)) < 0.05f ? 0.0f : f (30);   // 0.99.0
        b.lowFreqHz = f (31);
        b.lowBell = i (32) == 1;
        b.hiMidGainDb = std::abs (f (33)) < 0.05f ? 0.0f : f (33);   // 0.114.0
        b.hiMidFreqHz = f (34);
        b.velPush = f (35);   // 1.8.0
    }

    void read (KitSettings& kit) const
    {
        for (int v = 0; v < numVoices; ++v)
        {
            const auto& p = voices[(size_t) v];
            auto f = [] (const std::atomic<float>* a) { return a->load (std::memory_order_relaxed); };
            auto i = [&] (const std::atomic<float>* a) { return (int) std::lround (f (a)); };
            auto& s = kit[(size_t) v];
            s.mode          = (VoiceMode) i (p.mode);
            s.outputBus     = i (p.output);
            s.levelDb       = f (p.level);
            s.pan           = f (p.pan);
            s.tuneSemis     = f (p.tune);
            s.decayMs       = f (p.decay);
            s.velSens       = f (p.velSens);
            s.velPush       = f (p.velPush);
            s.chokeGroup    = i (p.choke);
            s.filterType    = (FilterType) i (p.filterType);
            s.cutoffHz      = f (p.cutoff);
            s.resonance     = f (p.resonance);
            s.drive         = f (p.drive);
            s.model         = (SynthModel) i (p.model);
            s.freqHz        = f (p.freq);
            s.pitchEnvSemis = f (p.pitchEnv);
            s.pitchDecayMs  = f (p.pitchDecay);
            s.noiseMix      = f (p.noiseMix);
            s.noiseDecayMs  = f (p.noiseDecay);
            s.noiseToneHz   = f (p.noiseTone);
            s.click         = f (p.click);
            s.sampleStart    = f (p.sampleStart);
            s.sampleAttackMs = f (p.sampleAttack);
            s.sampleHoldMs   = f (p.sampleHold);
            s.sampleDecayMs  = f (p.sampleDecay);
            s.sliceCount     = sliceCountFromChoice (i (p.slices));
            s.slice          = i (p.slice) - 1;
            s.samplePitchSemis = f (p.samplePitch);
            s.sampleLpHz     = f (p.sampleLp);
            s.sampleLpRes    = f (p.sampleLpRes);

            const auto& m = mods[(size_t) v];
            s.lfoRateHz      = f (m.lfoRate);
            s.lfoShape       = (LfoShape) i (m.lfoShape);
            s.lfoSyncBeats   = lfoSyncBeats (i (m.lfoSync));
            s.lfoRetrigger   = i (m.lfoRetrig) == 1;
            s.modEnvAttackMs = f (m.envAttack);
            s.modEnvDecayMs  = f (m.envDecay);
            for (int k = 0; k < numModSlots; ++k)
                s.mods[(size_t) k] = { (ModSource) i (m.source[k]), (ModDest) i (m.dest[k]), f (m.amount[k]) };
        }
    }

private:
    struct VoicePointers
    {
        const std::atomic<float> *mode, *output, *level, *pan, *tune, *decay, *velSens, *choke, *filterType,
                           *cutoff, *resonance, *drive, *model, *freq, *pitchEnv, *pitchDecay, *noiseMix,
                           *noiseDecay, *noiseTone, *click, *sampleStart, *sampleAttack, *sampleHold,
                           *sampleDecay, *slices, *slice, *samplePitch, *sampleLp, *sampleLpRes, *velPush;
    };
    const std::atomic<float>* master = nullptr;
    const std::atomic<float>* keyMode = nullptr;
    const std::atomic<float>* patternKeyLow = nullptr;
    const std::atomic<float>* varAmount = nullptr;
    const std::atomic<float>* varFills = nullptr;
    const std::atomic<float>* varMode = nullptr;
    const std::atomic<float>* varCycle = nullptr;
    const std::atomic<float>* patPressure = nullptr;
    const std::atomic<float>* patThreshold = nullptr;
    const std::atomic<float>* patPolyThreshold = nullptr;
    const std::atomic<float>* pbRange = nullptr;
    const std::atomic<float>* mwMode = nullptr;
    const std::atomic<float>* swingParam = nullptr;
    const std::atomic<float>* outMode = nullptr;
    const std::atomic<float>* presetKeysParam = nullptr;
    const std::atomic<float>* endOnOneParam = nullptr;
    const std::atomic<float>* playModeParam = nullptr;
    const std::atomic<float>* noteHatParam = nullptr;
    const std::atomic<float>* noteShankParam = nullptr;
    const std::atomic<float>*jbOverlap = nullptr, *jbOctave = nullptr, *jbTakes = nullptr, *jbWheel = nullptr, *jbBend = nullptr, *jbDuckKey = nullptr;
    std::array<const std::atomic<float>*, 3> jbPress {};
    const std::atomic<float>* masterPushParam = nullptr;
    const std::atomic<float>* masterPushByParam = nullptr;
    const std::atomic<float>* pressTripletsParam = nullptr;
    const std::atomic<float>* pressVelocityParam = nullptr;
    const std::atomic<float>* pressIntensityParam = nullptr;
    const std::atomic<float>* bassPitchWheelParam = nullptr;
    std::array<const std::atomic<float>*, 36> bassParams {};   // 0.99.0: + the low band (30 before); 0.114.0: + the high mid band
    int numBass = 0;
    struct ModPointers
    {
        const std::atomic<float> *lfoRate, *lfoShape, *lfoSync, *lfoRetrig, *envAttack, *envDecay;
        const std::atomic<float> *source[numModSlots], *dest[numModSlots], *amount[numModSlots];
    };
    std::array<VoicePointers, numVoices> voices {};
    std::array<ModPointers, numVoices> mods {};
};
} // namespace jung
