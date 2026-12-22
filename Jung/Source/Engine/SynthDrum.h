// Drum synthesis for SYNTH mode. One hit = a tone part + a band-passed noise part + a click,
// each with its own exponential decay.
//
//   Kick : sine with a pitch envelope (starts pitchEnv semitones high, falls to freq)
//   Snare: two sines (freq and 1.62 x freq, the drum head's main modes) + bright noise
//   Hat  : six square waves at a classic analog drum machine's inharmonic ratios, band-passed ("metal") + noise
//
// The synthesis parameters are captured when the hit starts, like most drum machines; the
// voice's filter, level and pan react live. The noise generator is reseeded on every hit,
// so identical hits are bit-identical (needed for deterministic offline bounces).

#pragma once

#include "DSP.h"
#include "VoiceSettings.h"

namespace jung
{
class SynthDrum
{
public:
    void prepare (float sampleRate, uint32_t noiseSeed)
    {
        sr = sampleRate;
        seed = noiseSeed;
        toneEnv = noiseEnv = clickEnv = 0.0f;
    }

    void trigger (const VoiceSettings& s)
    {
        model = s.model;
        const float tune = std::exp2 (s.tuneSemis / 12.0f);
        baseInc = std::clamp (s.freqHz * tune / sr, 0.0f, 0.45f);
        pitchSemis = s.pitchEnvSemis;
        pitchEnv = 1.0f;
        pitchCoeff = dsp::decayCoeffTau (s.pitchDecayMs, sr);

        const float noise = std::clamp (s.noiseMix, 0.0f, 1.0f);
        toneGain = 1.0f - noise;
        noiseGain = noise;
        clickGain = std::clamp (s.click, 0.0f, 1.0f);

        toneEnv = noiseEnv = clickEnv = 1.0f;
        toneCoeff = dsp::decayCoeff60 (s.decayMs, sr);
        noiseCoeff = dsp::decayCoeff60 (s.noiseDecayMs, sr);
        clickCoeff = dsp::decayCoeff60 (4.0f, sr);

        for (auto& p : phase) p = 0.0;
        rng.seed (seed);
        noiseFilter.reset();
        metalFilter.reset();
        noiseFilter.setCoeffs (s.noiseToneHz * tune, 0.35f, sr);
        metalFilter.setCoeffs (s.noiseToneHz * tune, 0.55f, sr);
    }

    bool isActive() const
    {
        return toneEnv * toneGain > 1.0e-4f || noiseEnv * noiseGain > 1.0e-4f || clickEnv * clickGain > 1.0e-4f;
    }

    // pitchMul: pitch modulation from the mod matrix (1 = none).
    float process (float pitchMul = 1.0f)
    {
        const float inc = baseInc * pitchMul * (pitchSemis > 0.0f ? std::exp2 (pitchSemis * pitchEnv / 12.0f) : 1.0f);
        pitchEnv *= pitchCoeff;

        float tone = 0.0f;
        switch (model)
        {
            case SynthModel::kick:
                tone = std::sin (dsp::twoPi * (float) advance (0, inc));
                break;
            case SynthModel::snare:
                tone = 0.65f * std::sin (dsp::twoPi * (float) advance (0, inc))
                     + 0.35f * std::sin (dsp::twoPi * (float) advance (1, inc * 1.62f));
                break;
            case SynthModel::hat:
            {
                static constexpr float ratios[6] { 1.0f, 1.483f, 1.800f, 2.546f, 2.630f, 3.897f };
                float metal = 0.0f;
                for (int i = 0; i < 6; ++i)
                    metal += advance (i, std::min (inc * ratios[i], 0.49f)) < 0.5 ? 1.0f : -1.0f;
                tone = 0.6f * metalFilter.process (metal * (1.0f / 6.0f)).band * 3.0f;
                break;
            }
        }

        const float white = rng.next();
        const float noise = noiseFilter.process (white).band * 2.2f;

        const float out = tone * toneEnv * toneGain
                        + noise * noiseEnv * noiseGain
                        + white * clickEnv * clickGain * 0.6f;

        toneEnv *= toneCoeff;
        noiseEnv *= noiseCoeff;
        clickEnv *= clickCoeff;
        return out;
    }

private:
    double advance (int i, float inc)   // returns the phase before advancing, in [0, 1)
    {
        const double p = phase[i];
        phase[i] += inc;
        if (phase[i] >= 1.0) phase[i] -= 1.0;
        return p;
    }

    float sr = 48000.0f;
    uint32_t seed = 1;
    SynthModel model = SynthModel::kick;
    float baseInc = 0.0f, pitchSemis = 0.0f, pitchEnv = 0.0f, pitchCoeff = 0.0f;
    float toneGain = 0.0f, noiseGain = 0.0f, clickGain = 0.0f;
    float toneEnv = 0.0f, noiseEnv = 0.0f, clickEnv = 0.0f;
    float toneCoeff = 0.0f, noiseCoeff = 0.0f, clickCoeff = 0.0f;
    double phase[6] {};
    dsp::Rng rng;
    dsp::Svf noiseFilter, metalFilter;
};
} // namespace jung
