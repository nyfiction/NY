// The drum instrument (SamplePlay 1.3.0): ONE of Jung's drum voices (Engine/DrumVoice.h + SamplePlayer.h, Jung
// 0.100.0, unchanged up to 0.101.0) in SAMPLE mode, without its processing (the owner's rule: the library only plays;
// drive, the sample's own low-pass, the filter, level and pan are the caller's, on this instrument's output). Synth
// drums stay in Jung. Everything else is Jung's code, unchanged:
//
//   - monophonic: a new hit replaces the previous one, which fades out over 3 ms (two hit slots); choke = every
//     sounding hit fades out over 5 ms; a 0.3 ms ramp at each hit's start; velocity gain 1 - sens x (1 - v^2)
//   - the hit (Jung's SamplePlayer): the whole sample, its markers or N equal slices (a step may ask for a slice),
//     from START (0..1 of the slice), pitch = file rate / host rate x 2^((tune + sample pitch) / 12) x the modulation,
//     band-limited (Sinc.h, 1.21.0) or, bandLimited off, 4-point Hermite (neighbours clamped to the SAMPLE's end), attack (linear) / hold / decay (to -60 dB; hold at
//     maximum = to the slice's end), a 2 ms fade at the slice's end; stereo (a mono sample on both sides)
//   - modulation (Modulation.h): pitch (the matrix x 24 semitones + the pitch wheel) every 32 samples of SONG POSITION;
//     decay (x 2^(3 m), +-3 octaves) and start (+ m) when a hit starts; the sources follow the newest hit (velocity,
//     random, the envelope, a retriggered LFO) and aftertouch (max of channel and poly, smoothed over ~15 ms)
//   - the caller's processing gets each control tick's modulation (cutoff, level, pan) through TickListener, at the
//     same ticks as Jung's voice computed them, and whether the gains jump there (an idle voice's first hit) or ramp
//
// render adds the hits into left / right (stereo), before any processing, and returns the frames it rendered (fewer
// when the voice fell silent inside the block: Jung's voice stopped there too). No JUCE, no allocation.

#pragma once

#include "BassSample.h"
#include "Modulation.h"

namespace sampleplay
{
// The sample a drum voice plays: the same view as the bass's (Jung's SampleData has one: bassView).
using DrumSample = BassSample;

// A drum voice's settings that play a sample hit (Jung's VoiceSettings minus synth mode and processing).
struct DrumPlaySettings
{
    float tuneSemis = 0.0f;         // shifts every pitch of the voice
    float velSens = 0.7f;           // 0 = velocity ignored, 1 = fully dynamic
    float sampleStart = 0.0f;       // 0..1 of the slice (or whole sample)
    float sampleAttackMs = 0.0f;
    float sampleHoldMs = 10000.0f;  // >= sampleHoldInfinite: play to the end of the slice
    float sampleDecayMs = 200.0f;   // after the hold, to -60 dB
    int sliceCount = 0;             // 0 = the whole sample, -1 = the sample's markers, else 2..32 equal slices
    int slice = 0;                  // 0-based; wraps around the slice count
    float samplePitchSemis = 0.0f;  // adds to tuneSemis for the sample
    // 1.21.0 (Chop's owner, for Chop and Jung: no aliasing): band-limited reading (Sinc.h) within the slice; false =
    // Jung's 4-point Hermite (neighbours clamped to the sample's end), sample for sample
    bool bandLimited = true;
    LfoShape lfoShape = LfoShape::sine;
    float lfoRateHz = 2.0f;         // used when lfoSyncBeats == 0
    float lfoSyncBeats = 0.0f;      // > 0: one LFO cycle lasts this many quarter notes
    bool lfoRetrigger = false;      // true: restarts on every hit; false: follows the song position
    float modEnvAttackMs = 0.0f;
    float modEnvDecayMs = 200.0f;
    std::array<ModSlot, numModSlots> mods { ModSlot { ModSource::off, ModDest::pitch, 0.0f },
                                            ModSlot { ModSource::off, ModDest::cutoff, 0.0f },
                                            ModSlot { ModSource::off, ModDest::level, 0.0f },
                                            ModSlot { ModSource::off, ModDest::pan, 0.0f } };
};

class DrumInstrument
{
public:
    // What the caller's processing needs at each control tick (`offset` = the frame in the current render call): the
    // modulation (cutoff, level, pan are its to use) and `snap`: the gains jump to their targets here (the first tick
    // after an idle voice's hit), else they ramp to reach them on the frame before the next tick (Jung's voice).
    struct TickListener
    {
        virtual ~TickListener() = default;
        virtual void controlTick (int offset, const mod::Values&, bool snap) = 0;
    };

    ~DrumInstrument() { for (auto& h : hits) h.player.stop(); }

    void prepare (float sampleRate, int voiceIndex);   // voiceIndex: the voice's number (its LFO / random hashes)
    void setSettings (const DrumPlaySettings& s) { settings = &s; }   // the caller keeps it (read every block)
    void setSample (const DrumSample* s) { sample = s; }               // nullptr = nothing loaded: silent
    void setTickListener (TickListener* l) { listener = l; }
    void setChannelPressure (float p) { channelPressure = p; }   // 0..1
    void setPolyPressure (float p) { polyPressure = p; }
    void setPitchBend (float semitones) { bendSemis = semitones; }

    // A hit at song position `when` (sliceOverride >= 0: that slice instead of the setting). False if nothing plays.
    bool trigger (float velocity, int sliceOverride, const Timeline& when);
    void choke();
    // 1.4.0: the newest hit fades out over 3 ms, as a new hit would do to it (Jung: a voice switched to synth mode
    // starts a synth hit while a sample hit sounds; its old voice faded that hit exactly so).
    void fadeOut() { if (hits[current].active) hits[current].startFade (retriggerFade); }
    bool isActive() const { return hits[0].active || hits[1].active; }

    int render (float* left, float* right, int numSamples, const Timeline& tl);

private:
    // Jung's SamplePlayer: one hit of a sample.
    class HitPlayer
    {
    public:
        void prepare (float hostSampleRate) { stop(); sr = hostSampleRate; }
        void trigger (const DrumSample*, const DrumPlaySettings&, int sliceOverride);
        bool isActive() const { return data != nullptr; }
        void stop();
        void process (float& left, float& right, float pitchMultiplier);

    private:
        float interpolate (const float* x, int i, float t) const;
        float sr = 48000.0f;
        const DrumSample* data = nullptr;
        double pos = 0.0, inc = 1.0, fadeFrames = 96.0;
        int regionEnd = 0;
        int regionStart = 0;       // 1.21.0
        bool bandLimited = true;   // 1.21.0
        int attackSamples = 1, holdSamples = -1, age = 0;
        float env = 1.0f, decayCoeff = 1.0f;
    };

    struct Hit
    {
        HitPlayer player;
        bool active = false;
        float velocityGain = 1.0f;
        int age = 0, fadeLeft = -1, fadeLength = 1;
        void startFade (int samples) { fadeLength = std::max (1, samples); fadeLeft = fadeLength; }
        void process (int attackLength, float pitchMultiplier, float& outL, float& outR);
        void finish() { active = false; player.stop(); }
    };

    mod::Sources sources (const Timeline& tl, int offset) const;
    void tick (const Timeline& tl, int offset);

    float sr = 48000.0f;
    float bendSemis = 0.0f;
    int voiceIndex = 0;
    const DrumPlaySettings* settings = nullptr;
    const DrumSample* sample = nullptr;
    TickListener* listener = nullptr;
    Hit hits[2];
    int current = 0;
    int retriggerFade = 144, chokeFade = 240, attackSamples = 14;
    bool hasHit = false, needTick = true, snapNextTick = true;
    int64_t hitStart = 0, lastTick = 0;
    float hitVelocity = 0.0f, hitRandom = 0.0f;
    float channelPressure = 0.0f, polyPressure = 0.0f, pressure = 0.0f;
    float pitchMul = 1.0f;
};
} // namespace sampleplay
