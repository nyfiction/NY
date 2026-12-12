// Plays one hit of a sample for SAMPLE mode.
//
//   region   : the whole sample or one slice (see SampleData::region), from Start (0..1 of it)
//   pitch    : variable speed = file rate / host rate x 2^(tune/12), 4-point Hermite interpolation
//   envelope : attack (linear) -> hold -> decay (exponential, to -60 dB). Hold at maximum = play
//              to the end of the region.
//   region end: a 2 ms fade, so slices never end with a click
//
// Real-time safe: no allocation. It increments SampleData::playingHits while it plays and
// decrements it exactly once when it stops, so the owner knows when the data can be freed.

#pragma once

#include "DSP.h"
#include "SampleData.h"
#include "VoiceSettings.h"

namespace jung
{
class SamplePlayer
{
public:
    ~SamplePlayer() { stop(); }

    void prepare (float hostSampleRate)
    {
        stop();
        sr = hostSampleRate;
    }

    void trigger (const SampleData* sample, const VoiceSettings& s, int sliceOverride)
    {
        stop();
        if (sample == nullptr || sample->numFrames <= 0 || sample->numChannels <= 0)
            return;

        int start = 0, end = 0;
        sample->region (s.sliceCount, sliceOverride >= 0 ? sliceOverride : s.slice, start, end);
        if (end - start < 2)
            return;

        data = sample;
        data->playingHits.fetch_add (1, std::memory_order_acq_rel);

        regionEnd = end;
        pos = start + (double) std::clamp (s.sampleStart, 0.0f, 1.0f) * (end - start - 1);
        inc = sample->sampleRate / sr * std::exp2 ((s.tuneSemis + s.samplePitchSemis) / 12.0f);
        fadeFrames = std::max (1.0, 0.002 * sample->sampleRate);

        attackSamples = std::max (1, (int) (s.sampleAttackMs * 0.001f * sr));
        holdSamples = s.sampleHoldMs >= sampleHoldInfinite ? -1 : (int) (s.sampleHoldMs * 0.001f * sr);
        decayCoeff = dsp::decayCoeff60 (s.sampleDecayMs, sr);
        age = 0;
        env = 1.0f;
    }

    bool isActive() const { return data != nullptr; }

    // Releases the sample (also called when the hit is faded out or replaced).
    void stop()
    {
        if (data != nullptr)
        {
            data->playingHits.fetch_sub (1, std::memory_order_acq_rel);
            data = nullptr;
        }
    }

    // pitchMul: pitch modulation from the mod matrix (1 = none).
    void process (float& left, float& right, float pitchMul = 1.0f)
    {
        left = right = 0.0f;
        if (data == nullptr)
            return;

        if (pos >= regionEnd - 1)
        {
            stop();
            return;
        }

        const int i = (int) pos;
        const float frac = (float) (pos - i);
        left = interpolate (data->channel (0), i, frac);
        right = data->numChannels > 1 ? interpolate (data->channel (1), i, frac) : left;

        // Envelope: attack ramp, hold, then exponential decay.
        float gain = 1.0f;
        if (age < attackSamples)
            gain = (float) (age + 1) / (float) attackSamples;
        else if (holdSamples >= 0 && age >= attackSamples + holdSamples)
        {
            env *= decayCoeff;
            gain = env;
        }
        ++age;

        const double framesLeft = regionEnd - 1 - pos;
        if (framesLeft < fadeFrames)
            gain *= (float) (framesLeft / fadeFrames);

        left *= gain;
        right *= gain;
        pos += inc * pitchMul;

        if (env < 1.0e-4f)
            stop();
    }

private:
    // 4-point, 3rd-order Hermite interpolation between frames i and i+1.
    float interpolate (const float* x, int i, float t) const
    {
        const int last = data->numFrames - 1;
        const float xm1 = x[std::max (i - 1, 0)];
        const float x0  = x[i];
        const float x1  = x[std::min (i + 1, last)];
        const float x2  = x[std::min (i + 2, last)];
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    float sr = 48000.0f;
    const SampleData* data = nullptr;
    double pos = 0.0, inc = 1.0, fadeFrames = 96.0;
    int regionEnd = 0;
    int attackSamples = 1, holdSamples = -1, age = 0;
    float env = 1.0f, decayCoeff = 1.0f;
};
} // namespace jung
