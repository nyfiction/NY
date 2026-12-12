// Chop's MIDI keyboard for CHORD takes (0.37.0, the owner's Chords instrument).
//
// The takes: the recording read as chords (SampleCore's chordAnalysis): each one chord, with its root, quality
// (maj, min, 7, maj7...), bass, position and inversion.
//
// Playing (the owner): "when a single note is played, play the closest major chord. When a chord is played, play the
// closest chord in the closest pitch (regardless of inversions)":
//   - the keys held are read as a chord (SampleCore identifyChord: one key = its major chord; C E G = C; A C E G = Am7);
//   - the take played: the one whose quality is closest (the fewest tones different: maj7 for a maj7, else maj or 7...),
//     then whose root is nearest the keys' root (their root at or below the lowest key; the octave setting applies, as
//     elsewhere: keys an octave above the takes); equal ones take turns;
//   - it is moved (pitch-shifted) by the difference of the roots, so it sounds at the chord played - 0.39.0: never more
//     than 4 semitones down or 4 up (0.40.0; was 5 / 8; a take within that range is preferred); with none in range, the chord sounds in
//     the octave nearest the take (C1 asked, only an E4 take: C4). The take's own inversion and the keys' are ignored.
// Keys pressed together (within 25 ms of the first) are one chord; a key added later while others are held plays the
// new chord the keys now make; letting go of every key releases it (a key let go while others are held changes nothing).
// One chord sounds at a time (a new one takes over with a 5 ms crossfade).
//
// The sound: SamplePlay's general instrument with one voice: Single / Loop, the Envelope and the pitch wheel work as in
// General (the caller sets them on instrument()). No processing. 0.45.0: always at SPEED (resampled), never Keep
// length: Keep length's grains follow one pitch, and a chord has several - measured on the owner's 32 guitar chords
// looping (ChopTool loopcheck), its spectrum churned at the loop's seams twice as much (1.18 vs 0.54 dB per 20 ms,
// the 98th percentile 1.29 vs 0.73); the owner heard "bumps". A chord moves at most +-6 semitones (its length by 26 %
// at most), and with Loop it sustains anyway. Matching the grains by the waveform (WSOLA) helped 18 of 32 chords and
// made 9 much worse: not used.
//
// 0.44.0 (the owner: "react to aftertouch (on any key) by creating vibrato, as you did with General mode"): the
// strongest pressure of the keys held (poly aftertouch on any of them, or channel pressure) plays General's played
// vibrato (GeneralInstrument::playedVibratoDepth as for a key with no vibrato take: +-50 c from 10 %, widening above
// 60 % to +-100 c; 5.5 Hz; pressure smoothed ~15 ms, the depth gliding ~150 ms; a new chord starts from its own pitch)
// on the instrument's pitch-bend input, with the wheel (+-2) added (bendRange 3.5). keyViews: one column (the chord's
// key, its pressure, "C~" while the vibrato sounds) for Keys & Aftertouch.
// The takes loop with chordLoops(): later, longer loops and long crossfades (a strum fades fast; see SamplePlay's
// LoopOptions).
//
// Threads: setChords from a non-audio thread; render on the audio thread; picking is lock-free (the table is handed over
// with a try-lock, like the instruments' zones).

#pragma once

#include "../Core.h"
#include <SamplePlay/SamplePlay.h>
#include <SamplePlay/FromSampleCore.h>
#include <array>
#include <atomic>
#include <memory>

namespace sc
{
struct PreparedChords
{
    std::shared_ptr<const sampleplay::PreparedZones> zones;   // the chord takes; tags = the zone's own index
    std::vector<ChordInfo> chords;                            // per zone
    std::vector<int> noteIndex;                               // per zone: the analysis note
};
// The chord takes of an analysis (the included notes with a chord), tuned and levelled as every take. Not on the audio
// thread (it renders and scans the audio).
std::shared_ptr<const PreparedChords> chordSampleOf (const Audio&, const Analysis&, const std::function<void (float)>& progress = {});

class ChordKeyboard
{
public:
    static constexpr double gatherSeconds = 0.025;   // keys this close together are one chord
    static constexpr double bendSemitones = 3.5;     // 0.44.0: the instrument's bend range (wheel +-2, vibrato +-1)
    // 2.19.0: the sustain pedal reaches this keyboard as an `off` event with one of these keys (the engine's own
    // events; MIDI keys are 0-127). Key-ups still count here (a new chord is the keys pressed now, not the old ones
    // too); only the chord's release waits for the pedal to lift.
    static constexpr int pedalDownKey = -2, pedalUpKey = -3;

    void prepare (double hostRate);
    void setChords (std::shared_ptr<const PreparedChords>);
    void releaseRetired();
    bool hasZones() const { return ready.load() && sound.hasZones(); }
    void render (float* const* out, int numOut, int numFrames, const sampleplay::NoteEvent* events, int numEvents);
    sampleplay::GeneralInstrument& instrument() { return sound; }   // Pitch, Loop, the Envelope, the wheel's range
    const sampleplay::GeneralInstrument& instrument() const { return sound; }

    std::atomic<int> octave { -12 };   // added to the keys' chord (-12: keys an octave above the takes)
    int playingNote() const { return playing.load(); }
    // the chord asked for by the keys now (root * 32 + quality; -1 none) and its root note (for a display)
    int askedChord() const { return asked.load(); }
    int shift() const { return moved.load(); }   // semitones the take playing is moved

    // The take for a chord (rootNote already moved by the octave setting): the closest quality, then the nearest root;
    // equal ones in turn. -1 = none. `transpose` = semitones it is moved.
    static int pick (const PreparedChords&, const ChordInfo& wanted, int64_t turn, int& transpose);
    // 0.39.0 (the owner): a take is never moved more than 5 semitones down or 8 up (0.40.0: 4 either way); past that,
    // the chord is played in the octave nearest the take (C1 asked of an E4 take: C4, 4 down)
    static constexpr int maxShiftDown = 4, maxShiftUp = 4;
    static int shiftFor (int exact);
    // 0.44.0: how chord takes loop: from 1 s past the strum, over up to 15 dB of decay, crossfades of 1 s / 0.6 / 0.3
    // (up to half the loop); the level held up to +15 dB. Measured (ChopTool loopcheck): seam steps 25-40 % smaller.
    // 0.45.0: not through the wide-vibrato rule (SamplePlay 1.16.0), which had cut their fades to 150 ms
    static sampleplay::LoopOptions chordLoops()
    {
        sampleplay::LoopOptions o;
        o.startAfter = 1.0;
        o.rangeDb = 15.0;
        o.fades[0] = 1.0;
        o.fades[1] = 0.6;
        o.fades[2] = 0.3;
        o.fadeShare = 0.5;
        o.maxGainDb = 15.0;
        o.vibratoLoops = false;   // 0.45.0: a chord's tangled pitch reading isn't a vibrato (the long fades stand)
        return o;
    }
    int keyViews (sampleplay::GeneralInstrument::KeyView* out, int max) const;   // 0.44.0
    float pressureNow() const { return shownPressure.load(); }   // the shift used for an exact one (itself, or folded to -5..+6)

private:
    struct Lock
    {
        std::atomic_flag flag = ATOMIC_FLAG_INIT;
        bool tryLock() { return ! flag.test_and_set (std::memory_order_acquire); }
        void lock() { while (flag.test_and_set (std::memory_order_acquire)) {} }
        void unlock() { flag.clear (std::memory_order_release); }
    };
    void renderSound (float* const* out, int numOut, int from, int numFrames);
    void renderWithVibrato (float* const* out, int numOut, int from, int numFrames);   // 0.44.0
    void trigger();

    sampleplay::GeneralInstrument sound;
    std::shared_ptr<const PreparedChords> table, pending, retired;
    Lock lock;
    std::atomic<bool> hasPending { false }, ready { false };
    std::atomic<double> hostRate { 48000.0 };
    std::array<bool, 128> held {}, gathered {};
    int heldCount = 0;
    bool pedal = false;               // 2.19.0: the sustain pedal is down
    int waiting = -1;                 // frames until the gathered keys play (-1: nothing waiting)
    float velocity = 1.0f;
    int sounding = -1;                // the key sent to the instrument (-1 none)
    int64_t turns = 0;
    std::array<sampleplay::NoteEvent, 64> queue {};
    int queued = 0;
    std::atomic<int> playing { -1 }, asked { -1 }, moved { 0 };
    // 0.44.0: the played vibrato and the wheel
    std::array<float, 128> keyPressure {};
    float sharedPressure = 0.0f, pressure = 0.0f;
    double vibDepth = 0.0, vibPhase = 0.0, wheel = 0.0;
    int soundingKey = -1;   // for the display (the key sent, or the last one)
    std::atomic<float> shownPressure { 0.0f }, shownVibrato { 0.0f };
    std::atomic<int> shownKey { -1 };
    std::atomic<bool> shownHeld { false };
    float target() const;
};
} // namespace sc
