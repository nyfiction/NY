// The 8 voices plus choke groups. The processor (and later the sequencer) calls trigger();
// the kit knows nothing about MIDI, buses or files.

#pragma once

#include "DrumVoice.h"

#include <memory>

namespace jung
{
class DrumKit
{
public:
    void prepare (double sampleRate)
    {
        for (int v = 0; v < numVoices; ++v)
            voices[(size_t) v].prepare ((float) sampleRate, 0x9E3779B9u * (uint32_t) (v + 1), v);
        for (int v = 0; v < numVoices; ++v)
            for (int k = 0; k < extraRings; ++k)
                extra (v, k).prepare ((float) sampleRate, 0x9E3779B9u * (uint32_t) (v + 1), v);   // (the same noise: every hit of a synth drum sounds alike)
        nextRing.fill (0);
        settings = {};
        for (int v = 0; v < numVoices; ++v)
            forEach (v, [&] (DrumVoice& d) { d.setSettings (settings[(size_t) v]); });
    }

    // Copies this block's settings (the voices keep pointers into our copy).
    void setSettings (const KitSettings& s)
    {
        settings = s;
        for (int v = 0; v < numVoices; ++v)
            forEach (v, [&] (DrumVoice& d) { d.setSettings (settings[(size_t) v]); });
    }

    const KitSettings& getSettings() const { return settings; }

    // The sample a voice plays in SAMPLE mode (nullptr = none). Call once per block.
    void setSample (int voice, const SampleData* sample) { forEach (voice, [&] (DrumVoice& d) { d.setSample (sample); }); }

    // Starts a hit. Every other voice in the same choke group is cut (e.g. closed hat
    // silences the open hat). sliceOverride >= 0 picks the slice for this hit only. `when` is
    // the song position of the hit (random-per-hit and envelopes are derived from it).
    // ring (1.11.0, NOTES mode): the hits before it on this voice ring on under it, as on a real cymbal, tom or snare; a groove's
    // hit replaces the one before it.
    void trigger (int voice, float velocity, int sliceOverride, const Timeline& when, float keyTune = 0.0f, float keyDecayMs = 0.0f, bool ring = false)
    {
        if (voice < 0 || voice >= numVoices)
            return;
        if (const int group = settings[(size_t) voice].chokeGroup; group > 0)
            for (int o = 0; o < numVoices; ++o)
                if (o != voice && settings[(size_t) o].chokeGroup == group)
                    choke (o);
        auto& next = nextRing[(size_t) voice];
        next = ring ? (next + 1) % (extraRings + 1) : 0;   // the oldest one gives way
        auto& d = next == 0 ? voices[(size_t) voice] : extra (voice, next - 1);
        d.setKey (keyTune, keyDecayMs);   // 1.11.0: a NOTES key's own tuning and length
        d.trigger (velocity, sliceOverride, when);
    }

    void choke (int voice)   // 1.11.0: a crash stopped by hand, the hi-hat closed by the foot
    {
        if (voice >= 0 && voice < numVoices)
            forEach (voice, [] (DrumVoice& d) { d.choke(); });
    }

    // `tl` = song position of left[0].
    void renderVoice (int voice, float* left, float* right, int numSamples, const Timeline& tl)
    {
        forEach (voice, [&] (DrumVoice& d) { d.render (left, right, numSamples, tl); });
    }

    // Aftertouch, 0..1: channel pressure reaches every voice, poly pressure one voice.
    void setPitchBend (float semitones)
    {
        for (int v = 0; v < numVoices; ++v)
            forEach (v, [&] (DrumVoice& d) { d.setPitchBend (semitones); });
    }

    void setChannelPressure (float p)
    {
        for (int v = 0; v < numVoices; ++v)
            forEach (v, [&] (DrumVoice& d) { d.setChannelPressure (p); });
    }
    void setPolyPressure (int voice, float p) { forEach (voice, [&] (DrumVoice& d) { d.setPolyPressure (p); }); }

    bool isVoiceActive (int voice) const
    {
        if (voices[(size_t) voice].isActive())
            return true;
        for (int k = 0; k < extraRings; ++k)
            if ((*rings)[(size_t) (voice * extraRings + k)].isActive())
                return true;
        return false;
    }

private:
    static constexpr int extraRings = 7;   // so 8 hits of one drum at once: 8ths at 130 bpm for almost two seconds

    DrumVoice& extra (int voice, int k) { return (*rings)[(size_t) (voice * extraRings + k)]; }
    template <typename F> void forEach (int voice, F&& f)
    {
        f (voices[(size_t) voice]);
        for (int k = 0; k < extraRings; ++k)
            f (extra (voice, k));
    }

    std::array<DrumVoice, numVoices> voices;
    std::unique_ptr<std::array<DrumVoice, (size_t) (numVoices * extraRings)>> rings = std::make_unique<std::array<DrumVoice, (size_t) (numVoices * extraRings)>>();
    std::array<int, numVoices> nextRing {};
    KitSettings settings {};
};
} // namespace jung
