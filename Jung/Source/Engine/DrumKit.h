// The 8 voices plus choke groups. The processor (and later the sequencer) calls trigger();
// the kit knows nothing about MIDI, buses or files.

#pragma once

#include "DrumVoice.h"

namespace jung
{
class DrumKit
{
public:
    void prepare (double sampleRate)
    {
        for (int v = 0; v < numVoices; ++v)
            voices[(size_t) v].prepare ((float) sampleRate, 0x9E3779B9u * (uint32_t) (v + 1), v);
        settings = {};
        for (int v = 0; v < numVoices; ++v)
            voices[(size_t) v].setSettings (settings[(size_t) v]);
    }

    // Copies this block's settings (the voices keep pointers into our copy).
    void setSettings (const KitSettings& s)
    {
        settings = s;
        for (int v = 0; v < numVoices; ++v)
            voices[(size_t) v].setSettings (settings[(size_t) v]);
    }

    const KitSettings& getSettings() const { return settings; }

    // The sample a voice plays in SAMPLE mode (nullptr = none). Call once per block.
    void setSample (int voice, const SampleData* sample) { voices[(size_t) voice].setSample (sample); }

    // Starts a hit. Every other voice in the same choke group is cut (e.g. closed hat
    // silences the open hat). sliceOverride >= 0 picks the slice for this hit only. `when` is
    // the song position of the hit (random-per-hit and envelopes are derived from it).
    void trigger (int voice, float velocity, int sliceOverride, const Timeline& when)
    {
        if (voice < 0 || voice >= numVoices)
            return;
        if (const int group = settings[(size_t) voice].chokeGroup; group > 0)
            for (int o = 0; o < numVoices; ++o)
                if (o != voice && settings[(size_t) o].chokeGroup == group)
                    voices[(size_t) o].choke();
        voices[(size_t) voice].trigger (velocity, sliceOverride, when);
    }

    // `tl` = song position of left[0].
    void renderVoice (int voice, float* left, float* right, int numSamples, const Timeline& tl)
    {
        voices[(size_t) voice].render (left, right, numSamples, tl);
    }

    // Aftertouch, 0..1: channel pressure reaches every voice, poly pressure one voice.
    void setPitchBend (float semitones)
    {
        for (auto& v : voices)
            v.setPitchBend (semitones);
    }

    void setChannelPressure (float p)
    {
        for (auto& v : voices)
            v.setChannelPressure (p);
    }
    void setPolyPressure (int voice, float p) { voices[(size_t) voice].setPolyPressure (p); }

    bool isVoiceActive (int voice) const { return voices[(size_t) voice].isActive(); }

private:
    std::array<DrumVoice, numVoices> voices;
    KitSettings settings {};
};
} // namespace jung
