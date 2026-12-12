// Chop's MIDI keyboard on SamplePlay's bass instrument (0.15.0): Jung's bass voice, played from keys.
//
// Jung plays its bass from its sequencer with notes that have a length; a keyboard doesn't know a note's length when
// the key goes down, so: a key starts a note that lasts until the key is let go (then the amp envelope's release).
// Mono like Jung's bass: a new key restarts the note (the old one fades in 3 ms). The window's Play menu chooses as
// Jung's Groove would: long / vibrato = a SUSTAINED note (held takes), short = a short note, fall / rise / slide /
// harmonic / chord = that special kind asked for. Octave as the general instrument. Jung's default bass settings (amp
// envelope 2 ms attack, 400 ms decay to 0.8, 60 ms release, velocity sensitivity 0.4); no processing.
//
// 0.30.0 (the owner: "when playing a bass-instrument on the keyboard, have artificial vibrato on aftertouch. Use the
// same artificial vibrato logic as in general mode. Make sure this doesn't change how Jung behaves"): the held key's
// pressure (poly aftertouch, or channel pressure) drives the general instrument's played vibrato - the same curve
// (GeneralInstrument::playedVibratoDepth, as for a key with no vibrato take: +-50 c from 10 %, widening above 60 % to
// +-100 c), 5.5 Hz, the pressure smoothed ~15 ms, the depth gliding ~150 ms from the note's own pitch. It is played
// through the bass instrument's pitch-bend input, set every 16 frames: SamplePlay's bass (Jung's voice) is untouched,
// and with no pressure the bass renders exactly as before.
//
// Threads: setSample / settings from the message thread; render on the audio thread; a new sample handed over through
// a try-lock and stops the note; the old one freed by releaseRetired (message thread).

#pragma once

#include <SamplePlay/SamplePlay.h>
#include <SamplePlay/FromSampleCore.h>
#include <array>
#include <atomic>
#include <memory>

namespace sc
{
class BassKeyboard
{
public:
    BassKeyboard() { bass.setSettings (settings); }
    void prepare (double hostRate);
    void setSample (std::shared_ptr<const sampleplay::PreparedBass>);
    void releaseRetired();
    bool hasZones() const { return ready.load(); }
    // adds the bass into every channel of out (a mono voice); events as the general instrument's
    void render (float* const* out, int numOut, int numFrames, const sampleplay::NoteEvent* events, int numEvents);

    std::atomic<int> kind { 0 };       // the Play menu's kind (allKinds' index)
    std::atomic<bool> loop { false };  // 0.32.0: Single / Loop (SamplePlay 1.12.0's bass loop), read at each key
    std::atomic<int> octave { -12 };
    int playingNote() const { return playing.load(); }   // the analysis note of the zone sounding, -1 none
    int playingZone() const { return playingZoneIndex.load(); }
    float pressureNow() const { return shownPressure.load(); }   // the held key's smoothed pressure (0..1)
    // 0.31.0: the sounding note for the aftertouch display, as a general-instrument key (0 or 1 of them)
    int keyViews (sampleplay::GeneralInstrument::KeyView* out, int max) const;

private:
    struct Lock
    {
        std::atomic_flag flag = ATOMIC_FLAG_INIT;
        bool tryLock() { return ! flag.test_and_set (std::memory_order_acquire); }
        void lock() { while (flag.test_and_set (std::memory_order_acquire)) {} }
        void unlock() { flag.clear (std::memory_order_release); }
    };
    void renderBass (float* const* out, int numOut, int from, int numFrames);
    void noteOn (int key, float velocity);

    sampleplay::BassInstrument bass;
    sampleplay::BassPlaySettings settings;
    std::shared_ptr<const sampleplay::PreparedBass> sample, pending, retired;
    Lock lock;
    std::atomic<bool> hasPending { false }, ready { false };
    std::atomic<double> hostRate { 48000.0 };
    double preparedRate = 0.0;
    std::atomic<int> playing { -1 }, playingZoneIndex { -1 };
    int heldKey = -1;
    int64_t song = 0;                     // frames played: the bass's song position (its LFO / vibrato clock)
    // the played vibrato (0.30.0)
    void renderChunk (float* const* out, int numOut, int from, int n);
    float pressure = 0.0f, target = 0.0f, sharedPressure = 0.0f;
    double wheel = 0.0, wheelTarget = 0.0;   // 0.33.0: the pitch wheel (semitones; +-2, smoothed ~5 ms)
    double vibDepth = 0.0, vibPhase = 0.0;
    std::atomic<float> shownPressure { 0.0f }, shownVibrato { 0.0f };
    std::atomic<int> shownKey { -1 }, shownTag { -1 };
    std::atomic<bool> shownHeld { false };
    int soundingKey = -1;
    float releasedPressure = 0.0f;   // the key of the note sounding (held or releasing)
    std::array<float, 1024> mono {};
};
} // namespace sc
