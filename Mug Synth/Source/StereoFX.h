// Effects on the summed stereo output (after all voices), in this order:
//   Width (mid/side)  ->  Chorus (vintage-style, modes I / II)  ->  Ping-pong delay  ->  Hall reverb
// (since 0.17.1 Width also scales the reverb's own mid/side)
// plus a lock-free buffer that hands recent samples to the GUI's vectorscope.

#pragma once

#include "DSP.h"
#include <EffectsCore/StereoBlocks.h>

#include <array>
#include <atomic>
#include <vector>

namespace mug
{
// The pieces live in EffectsCore's StereoBlocks.h (fx::stereo, since Mug Synth 1.1.2): ChorusSweep, PingPong,
// HallNetwork, widen. Until 1.1.1 Mug had its own copies here (DelayLine, AllPass, HallReverb); the library's are the
// same code, bit for bit (checked: every factory preset's render identical). The order and the couplings stay Mug's:
// Width also scales the hall's own mid / side, the chorus splits only in Low Mono, the hall is skipped while its mix is 0.
class StereoFX
{
public:
    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        chorus.prepare (sampleRate);
        echo.prepare (sampleRate);
        echo.jumpTo ((float) (0.375 * sampleRate));
        hall.prepare (sampleRate);
        reverbMix = 0;
        reverbIdle = true;
    }

    void reset() { chorus.clear(); echo.clear(); hall.clear(); }

    void process (float* left, float* right, int numSamples, const Settings& s)
    {
        // vintage-style chorus: a short delay swept by a triangle LFO, with the right side's
        // sweep inverted. Mode I is slow, mode II faster and deeper.
        const bool chorusOn = s.chorus > 0;
        if (chorusOn) chorus.setMode (s.chorus == 2);
        // LOW MONO (0.22.1): the chorus leaves everything below 250 Hz dry, so the bass note and
        // its body stay centred and only the top shimmers. (The chorus's 3-6 ms delay, added to
        // the dry signal, notches ~80-170 Hz and lifts the sub.) No preset with chorus used Low
        // Mono before, so nothing older changes.
        const bool chorusSplit = chorusOn && s.voiceMode == 3;
        const float splitG = filters::HighPass12::coefficient (250.0f, sampleRate);

        const float targetDelay = s.dlyTimeMs * 0.001f * (float) sampleRate;
        const bool delayOn = s.dlyMix > 0.0001f;

        // Reverb: skipped entirely while its mix is (and has faded to) zero, so presets without
        // reverb are bit-identical to before 0.17.0. The mix glides (~20 ms) to avoid clicks.
        const bool reverbWanted = s.revMix > 0.0001f;
        if (reverbWanted)
        {
            if (reverbIdle) { hall.clear(); reverbIdle = false; }
            hall.setTime (s.revTime);
        }

        for (int n = 0; n < numSamples; ++n)
        {
            float l = left[n], r = right[n];

            fx::stereo::widen (l, r, s.width);   // mid / side: scaling the side widens

            if (chorusOn)
                chorus.process (l, r, chorusSplit, splitG);

            // Ping-pong delay: input enters the left line only; each line feeds the other,
            // so repeats bounce L, R, L, R... A gentle low-pass in the loop darkens each repeat.
            if (delayOn) echo.process (l, r, targetDelay, s.dlyFeedback, s.dlyMix);
            else         echo.idle (targetDelay);

            if (! reverbIdle)
            {
                reverbMix += ((reverbWanted ? s.revMix : 0.0f) - reverbMix) * 0.002f;
                float wetL, wetR;
                hall.process (l, r, wetL, wetR);
                // WIDTH also sets the hall's width (0.17.1): its own mid/side, like the dry sound's.
                // At 100% this is skipped, so the sound is exactly as in 0.17.0.
                if (s.width != 1.0f)
                    fx::stereo::widen (wetL, wetR, s.width);
                l += wetL * reverbMix;
                r += wetR * reverbMix;
                if (! reverbWanted && reverbMix < 1.0e-5f) { reverbMix = 0; reverbIdle = true; }
            }

            left[n] = l;
            right[n] = r;
        }
    }

private:
    double sampleRate = 48000;
    fx::stereo::ChorusSweep chorus;   // incl. the chorus split in LOW MONO (0.22.1)
    fx::stereo::PingPong echo;
    fx::stereo::HallNetwork hall;
    float reverbMix = 0;
    bool reverbIdle = true;
};

// Hands recent stereo samples from the audio thread (one writer) to the panel's scope (one reader) without locks:
// a ring of slots with a write index and a read index (1.3.0; before it JUCE's AbstractFifo). The writer never waits:
// when the reader is behind (or the window is closed), new samples are dropped.
class ScopeBuffer
{
public:
    static constexpr int capacity = 8192;

    void push (const float* l, const float* r, int numSamples)
    {
        int w = writeAt.load (std::memory_order_relaxed);
        const int r0 = readAt.load (std::memory_order_acquire);
        // Keep every 2nd sample: plenty for a display, half the traffic.
        for (int n = 0; n < numSamples; n += 2)
        {
            const int next = (w + 1) % capacity;
            if (next == r0)
                break;                          // full: the reader is behind
            dataL[(size_t) w] = l[n];
            dataR[(size_t) w] = r[n];
            w = next;
        }
        writeAt.store (w, std::memory_order_release);
    }

    // Copies what has arrived into the given vectors (the most recent maxOut of it); returns how many.
    int pull (std::vector<float>& outL, std::vector<float>& outR, int maxOut)
    {
        outL.clear(); outR.clear();
        int r = readAt.load (std::memory_order_relaxed);
        const int w = writeAt.load (std::memory_order_acquire);
        for (; r != w; r = (r + 1) % capacity)
        {
            outL.push_back (dataL[(size_t) r]);
            outR.push_back (dataR[(size_t) r]);
        }
        readAt.store (r, std::memory_order_release);
        if ((int) outL.size() > maxOut)   // keep only the most recent
        {
            outL.erase (outL.begin(), outL.end() - maxOut);
            outR.erase (outR.begin(), outR.end() - maxOut);
        }
        return (int) outL.size();
    }

private:
    std::array<float, capacity> dataL {}, dataR {};
    std::atomic<int> writeAt { 0 }, readAt { 0 };
};

} // namespace mug
