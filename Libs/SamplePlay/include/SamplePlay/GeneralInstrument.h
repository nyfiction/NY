// The general instrument (SamplePlay 1.0.0; Sample Cutter's keyboard player since its 0.7.0, moved here).
//
// - Zones: a prepared zone set (Zones.h), each zone tagged by its KIND (Sample Cutter: allKinds' index: long, short,
//   vibrato, fall, rise, slide, harmonic, chord).
// - `kind`: one kind at a time. A key plays the zone of that kind nearest its pitch, pitch-shifted (equal ones take
//   turns); it stays SILENT and reports the note as missing only when the nearest of this kind is two octaves or more
//   away, or there is none (pick::byKind). Chords are a kind of their own, so chord and single-note zones never mix.
// - `octave`: added to the key (-12 = the key sounds an octave above the take, as Jung's audition; 0 = its own pitch).
// - `pitchMode`: SPEED (read faster / slower: a higher key is also shorter) or KEEP LENGTH (pitch-synchronous grains:
//   two Hann grains overlapping 50 %, 2 periods long (15-100 ms each half), read at the pitch ratio while the zone's
//   timeline runs at normal speed; each new grain starts a whole number of the zone's periods from where the newest
//   one is reading, nearest the timeline, so they join in phase).
// - `loop`: single (play the zone once) or loop (the attack once, then the zone's body loops while the key is held:
//   LoopPoints, a correlation-aware crossfade, the level held by a gain curve).
// - `voices`: 1 = mono (a new key takes over with a 5 ms crossfade; a missing key silences what was playing), up to
//   maxVoices = polyphony (each key its own voice; past the count, the oldest sounding note fades out in 5 ms; the
//   same key again restarts it with a 5 ms crossfade).
// - Releasing a key fades its voice out in 60 ms; a zone that ends stops; all notes off: 10 ms.
// - DYNAMIC (1.5.0, the owner: `kind` = dynamicKind): each key's pressure (poly aftertouch, or channel pressure for
//   every held key: NoteEvent::pressure, smoothed over ~15 ms per voice) chooses the take: under 10 % the long take
//   (`dynamicLong`), from 10 % the vibrato take (`dynamicVibrato`; back under 8 %: a little hysteresis); a change
//   crossfades to the other take at the same point in time (no new attack). 1.6.0, smoother: 150 ms (1.8.0: 400 ms on an S-curve); the new take
//   joins in phase (the offset within a period where it best matches what is sounding), at the old one's level (the
//   ratio of the two takes' levels there, held for the rest of the note, within +-6 dB), and the crossfade (cos / sin)
//   is corrected block by block (~5 ms) by how the two add up there, measured when it starts: the sum stays at the
//   takes' level even when a vibrato drifts in and out of step with the other take. From 60 % a played vibrato is added on top,
//   its depth following the pressure (0 at 60 %, 35 cents at 100 %, 5.5 Hz; 1.6.0: the depth glides, ~150 ms, and a
//   vibrato starts from the note's own pitch): the only "processing" here, and it is pitch. A key with no vibrato take within reach stays on its long take and gets the
//   played vibrato from 10 %. A key starts on the take its pressure asks for at the press (the last channel pressure).
// - ENVELOPE (1.9.0, the owner: General with Loop): off = as before. On: a key starts its take at the point where the
//   sound has settled (LoopPoints::steady: past the attack, the natural attack skipped) and an ADSR shapes it: attack
//   (linear from 0, envAttack s), decay (towards envSustain, ~envDecay s), sustain while the key is held, release after
//   it (~envRelease s, then the voice stops). A change of take (Dynamic) keeps the envelope going. Read at each key
//   press (release at key up). Like the bass instrument's own envelope it is part of how a note plays, per voice;
//   nothing else is processed.
// - Velocity: gain 0.35 + 0.65 x velocity. No other processing: no envelope, filter or pan (the owner: the library
//   never processes; Jung / Sample Cutter do that on the output).
// - Rates: renders at the HOST rate (prepare); a zone is read at its own rate x the pitch ratio (band-limited, Sinc.h; 4-point Hermite before 1.21.0 / bandLimited off).
// - Channels: renders into whatever channels it is given, adding: output channel c reads the zone's channel c (the
//   last one repeated: a mono take on both sides at full level); a single output channel gets a stereo take folded to
//   (L + R) / 2.
//
// Threads: setZones / settings from any non-audio thread; render on the audio thread. A new zone set is handed over
// through a try-lock (the audio thread never waits) and stops the notes; the old one is released by releaseRetired on
// a non-audio thread, so no memory is freed while audio runs. No allocation, no JUCE in render. Deterministic: equal
// takes alternate by a count of key presses, not by time.

#pragma once

#include "Pick.h"
#include <algorithm>
#include "Zones.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace sampleplay
{
// A note event at a frame within the block being rendered.
struct NoteEvent
{
    enum Type { on, off, allOff, pressure, bend };   // pressure (1.5.0): `velocity` = 0..1; key -1 = every held key
                                                     // bend (1.13.0): the pitch wheel, `velocity` = -1..1 (0 = centre)
    int offset = 0;
    Type type = on;
    int key = 0;              // MIDI note number
    float velocity = 1.0f;    // 0..1
};

class GeneralInstrument
{
public:
    static constexpr int maxVoices = 16;
    enum PitchMode { speed = 0, keepLength = 1 };
    static constexpr int dynamicKind = -1;        // `kind`: the take follows each key's pressure (1.5.0)

    // The host's sample rate (before rendering; again whenever it changes). Default 48 kHz.
    void prepare (double hostRate);
    void setZones (std::shared_ptr<const PreparedZones>);
    void releaseRetired();
    bool hasZones() const { return zoneCount.load() > 0; }

    // Adds `numFrames` frames into out[0 .. numOut) (each from its start), the events applied at their offsets
    // (sorted by offset). Audio thread.
    void render (float* const* out, int numOut, int numFrames, const NoteEvent* events, int numEvents);

    std::atomic<int> kind { 0 };                  // the zones' tag played
    std::atomic<int> octave { -12 };
    std::atomic<int> pitchMode { speed };         // read at each key press
    std::atomic<bool> loop { false };             // read at each key press
    std::atomic<int> voices { 1 };                // 1..maxVoices, read at each key press
    std::atomic<int> dynamicLong { 0 }, dynamicVibrato { 2 };
    // 1.11.0 (the owner, General + Polyphonic): pressure never swaps the take for a vibrato take recorded more than this
    // many semitones from it (their roots); without one that near, the long take stays and gets the played vibrato
    // (from 10 %). -1 = no limit (as before).
    std::atomic<int> vibratoReach { -1 };
    // 1.18.0 (Chop 0.51.1, the owner: "make sure that aftertouch is enabled at all times"): every voice follows its key's
    // pressure and plays the played vibrato (playedVibratoDepth, as for a key with no vibrato take: from 10 %), whatever
    // `kind` is - not only in dynamicKind. A key with no pressure plays exactly as before. Off (default): as before.
    // (And dynamicKind with neither a long nor a vibrato take near the key plays the nearest take of any kind, with
    // the played vibrato; before it was silent - a recording of short notes only had no Dynamic at all.)
    std::atomic<bool> pressureVibrato { false };
    // 1.21.0: band-limited reading (Sinc.h: no aliasing when a take plays above its pitch); off = 4-point Hermite as
    // before 1.21.0, sample for sample
    std::atomic<bool> bandLimited { true };
    // 1.13.0 (Sample Cutter 0.33.0, the owner: "make the pitch-shift wheel work on all samples"): the pitch wheel
    // (NoteEvent::bend) bends every sounding voice, and a new one starts bent, by up to this many semitones each way;
    // smoothed over ~5 ms per voice (no zipper steps). Centred: every voice plays exactly as before.
    std::atomic<float> bendRange { 2.0f };
    std::atomic<bool> envelope { false };                       // 1.9.0
    std::atomic<float> envAttack { 0.08f }, envDecay { 0.3f }, envSustain { 0.85f }, envRelease { 0.4f };   // s, 0..1, s
    // the newest sounding key's envelope (a display): stage 0 attack, 1 decay, 2 sustain, 3 release, -1 none; level 0..1
    int envelopeStage() const { return envStageNow.load(); }
    float envelopeLevel() const { return envLevelNow.load(); }   // dynamic: the tags of the long and the vibrato takes
    static constexpr float vibratoFrom = 0.10f, vibratoBelow = 0.08f, playedVibratoFrom = 0.60f;
    // 1.8.0 (the owner: the long / vibrato change "smoother (longer? curved?)"): both. 400 ms, and an S-curve (the
    // crossfade's angle follows smoothstep: it eases in and out, no sudden start or stop), still loudness-corrected
    static constexpr double takeChangeSeconds = 0.4;
    static double xfadeShape (double x) { x = x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x); return x * x * (3.0 - 2.0 * x); }
    // 1.10.0 (the owner: "half a tone up and half a tone down no matter the requested pitch ... When aftertouch is above
    // 60%, increase that interval"): the played vibrato swings by a musical interval, the same on every key and equally
    // up and down (a sine in cents: +-50 c is a semitone from top to bottom), widening above 60 % to +-100 c (a
    // semitone each way) at full pressure. A key with a vibrato take gets it from 60 % (over the take's own swing),
    // one without from 10 %. It glides in (~150 ms) from the note's own pitch.
    static constexpr float playedVibratoCents = 50.0f, playedVibratoWideCents = 100.0f, playedVibratoHz = 5.5f;
    static double playedVibratoDepth (float pressure, bool hasVibratoTake)   // cents (half the swing) for a pressure
    {
        if (pressure <= (hasVibratoTake ? playedVibratoFrom : vibratoFrom))
            return 0.0;
        const float wider = pressure > playedVibratoFrom ? std::min (1.0f, (pressure - playedVibratoFrom) / (1.0f - playedVibratoFrom)) : 0.0f;
        return playedVibratoCents + (playedVibratoWideCents - playedVibratoCents) * wider;
    }
    float pressureNow() const { return newestPressure.load(); }   // the newest sounding key's smoothed pressure (0..1)
    // 1.6.0: every sounding key, for a display (any thread; refreshed after each render, a moment's mix is harmless):
    // the key, its smoothed pressure, held or releasing, the take's tag and the played vibrato's depth (cents)
    // 1.14.0: and the zone it plays, that zone's root and its noteIndex (-1 if none): how far the key moves the take
    struct KeyView { int key = -1; float pressure = 0.0f; bool held = false; int tag = -1; float vibratoCents = 0.0f;
                     int zone = -1, root = -1, note = -1; };
    int keyViews (KeyView* out, int max) const;
    // the last missing request: its note (MIDI, -1 none) and kind; `missingCount` grows with every one
    std::atomic<int> missingNote { -1 }, missingKind { -1 }, missingCount { 0 };
    int playingNote() const { return playing.load(); }      // the noteIndex of the newest sounding note, -1 none
    int playingZone() const { return playingZoneIndex.load(); }
    void allNotesOff() { stopAll = true; }

private:
    struct Grain
    {
        bool active = false;
        double src = 0.0;          // the read position at age 0 (zone frames; may run past a loop's end)
        int age = 0;
        double bend = 0.0;         // dynamic: what the played vibrato moved it (zone frames; 0 without one)
    };
    struct Voice
    {
        bool active = false;
        int zone = -1, key = -1;
        int64_t order = 0;                   // when it started (key presses), for stealing the oldest
        double pos = 0.0, step = 1.0;        // speed: the read position (zone frames); both: frames read per output frame
        double advance = 1.0;                // zone frames per output frame at normal speed (zone rate / host rate)
        float gain = 1.0f;
        int fadeLeft = -1, fadeLength = 1;   // >= 0: fading out
        bool keep = false, looping = false;
        double t = 0.0, period = 1.0;        // keep length: the timeline (zone frames) and the zone's period
        int grainLength = 2, sinceGrain = 0, newest = 0;
        double wheel = 0.0;                  // 1.13.0: the pitch wheel's bend on this voice (semitones, smoothed)
        Grain grains[2];
        // dynamic (1.5.0)
        bool dynamic = false, onVibrato = false, hasVibrato = false, powerFade = false;
        float note = 0.0f, velocity = 1.0f, pressure = 0.0f, target = 0.0f;
        int64_t elapsed = 0;                 // output frames since the key was pressed
        double vibPhase = 0.0;               // the played vibrato's phase (radians)
        int fadeInLeft = -1, fadeInLength = 1;
        // a take change: the crossfade's loudness correction per block (both voices share it): how the two takes add
        // up there (in phase, or drifting apart) was measured when it began, so the sum stays at the takes' level
        std::array<float, 65> xnorm {};
        int xnormBlock = 1;
        double vibDepth = 0.0;               // the played vibrato's depth now (cents; glides to the pressure's)
        // the envelope (1.9.0)
        bool env = false, releasing = false;
        int envStage = 0;                    // 0 attack, 1 decay, 2 sustain, 3 release
        float envLevel = 0.0f, envSustain = 1.0f, envAttackStep = 1.0f;
        float envDecayCoeff = 0.0f, envReleaseCoeff = 0.0f;
        bool held() const { return active && fadeLeft < 0 && ! releasing; }
    };
    // a tiny try-lock (the audio thread never waits on it)
    struct Lock
    {
        std::atomic_flag flag = ATOMIC_FLAG_INIT;
        bool tryLock() { return ! flag.test_and_set (std::memory_order_acquire); }
        void lock() { while (flag.test_and_set (std::memory_order_acquire)) {} }
        void unlock() { flag.clear (std::memory_order_release); }
    };

    void noteOn (int key, float velocity);
    void start (int slot, int zone, int key, float note, float velocity, int64_t elapsed, bool fromSteady = false);
    void startEnvelope (Voice&) const;
    void pressureFor (int key, float value);
    void switchTakes();                  // dynamic voices whose pressure crossed a threshold: crossfade to the other take
    int freeSlot() const;
    float levelAt (int zone, double pos, bool looping) const;   // a take's level there (its envelope, loop gain)
    void align (const Voice& from, Voice& to, int fadeFrames);   // shifts `to` to join `from` in phase; the correction
    void noteOff (int key);
    void fadeOut (Voice&, double seconds);
    void renderVoices (float* const* out, int numOut, int from, int numFrames);
    void renderVoice (Voice&, float* const* out, int numOut, int from, int numFrames) const;   // adds one voice
    void showNewest();                   // what is playing: the newest sounding voice
    // a zone's frame at pos, reading `step` frames per output frame (the band-limited filter's cutoff; Hermite: unused),
    // through the loop if looping
    float read (int zone, double pos, int channel, bool looping, double step) const;

    std::shared_ptr<const PreparedZones> set, pending, retired;
    const ZoneSetView* zones = nullptr;   // &set->view (the audio thread's)
    Lock lock;
    std::atomic<double> hostRate { 48000.0 };
    std::atomic<int> zoneCount { 0 }, playing { -1 }, playingZoneIndex { -1 };
    std::atomic<bool> stopAll { false };
    std::array<Voice, 2 * maxVoices> pool;   // sounding voices + those fading out
    int current = 0;                         // the newest voice's slot
    int64_t turns = 0;
    float sharedPressure = 0.0f;
    float wheelSemis = 0.0f;                 // 1.13.0: where the pitch wheel is (semitones)             // the last channel pressure (a new key starts with it)
    std::atomic<float> newestPressure { 0.0f };
    std::atomic<int> envStageNow { -1 };
    std::atomic<float> envLevelNow { 0.0f };
    struct KeyMonitor { std::atomic<int> key { -1 }, tag { -1 }, zone { -1 }, root { -1 }, note { -1 }; std::atomic<float> pressure { 0.0f }, vibrato { 0.0f }; std::atomic<bool> held { false }; };
    std::array<KeyMonitor, maxVoices> monitor;
    void publishKeys();
    std::array<float, 2048> scratch {};      // align's (no allocation on the audio thread)
    std::array<float, 40000> simFrom {}, simTo {};   // 400 ms at up to 96 kHz   // a take change's two voices rendered ahead (the crossfade's correction)
};
} // namespace sampleplay
