// The bass instrument (SamplePlay 1.1.0): Jung's bass voice (Engine/BassVoice.h, Jung 0.100.0) in SAMPLE mode,
// without any processing (the owner, 2026-12-02: the library only plays notes; drive, filter and its envelope, EQ,
// compressor, kick duck, level and pan are Jung's / Sample Cutter's, on this instrument's output). Synth mode stays in
// Jung. Everything else is Jung's code, unchanged:
//
//   - one monophonic voice; notes with a length (released after it: the amp envelope's release); a note with glide
//     while the previous one still sounds is legato (the pitch slides there, time constant GLIDE, without restarting
//     the envelope or the sample: a fretless slide); any other new note restarts and the previous one fades out over
//     3 ms (two note slots); takeOver: a late-caught key takes over the ringing note (new pitch and length, no attack)
//   - the zone a note plays: pick::jungBass (held / short by `sustained`, a reach; special kinds and chord intervals)
//   - reading: band-limited (Sinc.h, 1.21.0; bandLimited off = as Jung: 4-point Hermite), neighbours clamped to the zone, a stereo sample folded to mono (channel 0 interpolated,
//     channel 1 not: Jung's, kept for identical sound), a 2 ms fade at the zone's end; the ratio recomputed every sample
//     (file rate / host rate x 2^((pitch - root) / 12)) so glide, bend, LFO and the vibrato move it
//   - amp envelope (attack, decay to sustain, release) x velocity (1 - sens x (1 - v^2)); a 16-sample ramp at the start
//   - pitch: TUNE, pitch bend, LFO to pitch (sine / triangle / saw / square / S&H, free or synced to beats), the
//     modelled finger vibrato (on notes of a beat or more, not on vibrato takes: from 150 ms, fading in over 200 ms,
//     ~4.5 Hz +-12 % per note)
//   - determinism: the envelopes and glide advance per sample from the note's start; the LFO and the vibrato update
//     every 32 samples of SONG POSITION (Timeline), so playback and an offline bounce are identical
//
// 1.12.0: an optional loop (BassPlaySettings::loop + BassSample::loops), off by default (Jung's sound unchanged).
//
// render adds the bass into ONE channel (mono, as Jung's bass sums its slots before its processing and pan).
// No JUCE, no allocation.

#pragma once

#include "BassSample.h"
#include "Pick.h"

namespace sampleplay
{
// The bass voice's settings that play notes (BassSettings minus its processing and synth mode); Jung's defaults.
struct BassPlaySettings
{
    float tuneSemis = 0.0f;
    float glideMs = 60.0f;          // slide time constant for legato (glide) notes
    float velSens = 0.4f;
    float attackMs = 2.0f;          // amp envelope
    float decayMs = 400.0f;         // to the sustain level
    float sustain = 0.8f;           // 0..1
    float releaseMs = 60.0f;
    LfoShape lfoShape = LfoShape::sine;
    float lfoRateHz = 2.0f;
    float lfoSyncBeats = 0.0f;      // > 0: one cycle per this many quarter notes
    float lfoToPitch = 0.0f;        // semitones, 0..2
    float vibratoCents = 0.0f;      // the modelled finger vibrato (0 = off)
    // 1.12.0 (Sample Cutter 0.32.0, the owner: single / loop for the bass too, "but make it an option" for Jung): a note
    // plays its zone's attack once, then loops the body (BassSample::loops; the general instrument's seam: the
    // crossfade by fadeGains, the level held by the gain curve) until its envelope ends it. Off (the default) or a
    // sample without loops: unchanged, sample for sample.
    bool loop = false;
    // 1.21.0 (Chop's owner, for Chop and Jung: no aliasing): band-limited reading (Sinc.h), both channels of a stereo
    // sample read so before the fold; false = Jung's 4-point Hermite (channel 1 not interpolated), sample for sample
    bool bandLimited = true;
};

class BassInstrument
{
public:
    static constexpr int lfoVoiceIndex = 8;   // the S&H hash of the bass LFO (Jung's drum voices are 0..7)

    ~BassInstrument() { for (auto& s : slots) s.releaseSample(); }

    void prepare (float sampleRate);
    void setSettings (const BassPlaySettings& s) { settings = &s; }   // the caller keeps it (read every block)
    void setSample (const BassSample* s) { sample = s; }               // the caller keeps it alive while it plays
    void setPitchBend (float semitones) { bendSemis = semitones; }

    bool isActive() const { return slots[0].active || slots[1].active; }
    bool isCurrentActive() const { return slots[current].active; }   // 1.2.0: the newest note (not one fading out) sounds
    float currentPitch() const { return slots[current].active ? slots[current].pitch : lastPitch; }
    int currentZone() const { return slots[current].active ? slots[current].zone : -1; }   // (Sample Cutter's display)

    // A note: `note` a MIDI note number before TUNE; `length` in samples; glide = legato if a note sounds; sustained = a
    // long note (prefers held takes, gets the modelled vibrato); forcedZone >= 0: play that zone whatever the note;
    // kind / chordInterval: a special kind asked for (zonekind), -1 = an ordinary note.
    // 1.2.0: true when a new note started (its envelope restarts: Jung restarts its filter envelope then); false for a
    // legato note (the sounding one slides) or when nothing could play.
    bool noteOn (float note, float velocity, int length, bool glide, const Timeline& when, bool sustained = false,
                 int forcedZone = -1, int kind = -1, int chordInterval = 0);
    bool takeOver (float note, float velocity, int length);   // false if nothing is ringing
    void release();                                           // the sounding note's release, now
    void stopNow();                                           // a 3 ms fade
    // Adds the bass into `out` (one channel); `tl` = the song position of out[0].
    // 1.2.0: returns how many frames it rendered: numSamples, or fewer when the bass fell silent inside the block (it
    // stops right after that frame, as Jung's voice did; the caller's processing stops there too), 0 if it was silent.
    int render (float* out, int numSamples, const Timeline& tl);

private:
    void tick (const Timeline& tl, int offset);
    float gainForVelocity (float v) const { return 1.0f - settings->velSens * (1.0f - v * v); }

    struct Slot
    {
        enum class Stage { attack, decay, release };

        bool active = false, releasing = false;
        Stage stage = Stage::attack;
        float pitch = 0.0f, target = 0.0f;
        float level = 0.0f, attackLevel = 0.0f, velocityGain = 1.0f;
        int remaining = 0, age = 0, fadeLeft = -1, fadeLength = 1;
        int64_t hitSample = 0;
        bool longNote = false;
        float vibSemis = 0.0f;
        bool recordedVibrato = false;   // the zone is a vibrato take: no modelled vibrato on top
        const BassSample* data = nullptr;
        double pos = 0.0, rate = 1.0, fadeFrames = 96.0;
        int zoneEnd = 0, zone = -1;
        int zoneStart = 0;                      // 1.12.0
        bool loopWanted = false;                // 1.12.0: set before startSample
        bool bandLimited = true;                // 1.21.0: set before startSample
        double loopStep = 1.0;                  // 1.21.0: the looped read's speed (its filter)
        const LoopPoints* loop = nullptr;       // 1.12.0: the zone's loop while it loops
        float readLooped();
        float zoneRoot = 36.0f;

        void reset();
        void startFade (int samples);
        void beginRelease() { releasing = true; stage = Stage::release; }
        void finish() { active = false; releaseSample(); }
        void releaseSample();
        bool startSample (const BassSample*, float note, float hostRate, int64_t when, bool sustained, int forcedZone, int kind, int chordInterval);
        float nextSample (float semis);
    };

    float sr = 48000.0f;
    static constexpr double vibDelay = 0.15, vibFadeIn = 0.2, vibRateHz = 4.5;
    const BassPlaySettings* settings = nullptr;
    const BassSample* sample = nullptr;
    Slot slots[2];
    int current = 0;
    int retriggerFade = 144;
    float bendSemis = 0.0f, lfoPitch = 0.0f, lastPitch = -1.0f;
    bool needTick = true;
};
} // namespace sampleplay
