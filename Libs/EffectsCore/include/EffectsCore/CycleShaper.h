// Cycle Shaper (1.19.0): every cycle of a single voice or instrument redrawn in another shape, live. An engine a plug-in
// drives itself; not in any app's effects menu.
//
//   input -> listening low-pass -> where each cycle starts -> the shape, afresh for every cycle -> FILTER -+-> mix -> output
//        \-> what has no cycles (consonants, breath, the first moment of a note) as it is ------------------/
//
// How long the cycles are: at every cycle the newest stretch of the sound is laid over what came just before it, and the
// shift at which it repeats itself is the length of the next one. Where they begin: the low-passed input rising through
// zero. That point wanders inside the cycle whenever a vowel changes, so it only leads the drawn cycles gently and never
// sets their length (taken by itself it made a held note warble). No look-ahead.
// Every jump (a new cycle, a pulse's edge, a removed cycle) is a band-limited step placed between the samples.
// Nothing allocates or locks in process(). Stereo: the cycles are found and drawn in the two channels' average; the dry
// part of the mix and what has no cycles stay stereo. No latency.
#pragma once

#include "EffectsCore/Filters.h"
#include <algorithm>
#include <atomic>
#include <vector>

namespace fx::cycleshaper
{
enum Shape { voice, sine, triangle, saw, pulse, shapeCount };
enum Listen { low, mid, high };
enum LfoShape { lfoSine, lfoSaw /* falls */, lfoSawUp, lfoPulse, lfoShapeCount };
enum Every { keep, octaveDown };   // what happens to every 2nd cycle

struct Settings
{
    int listen = mid;
    float gate = -52;         // dBFS: under this there is silence
    int shape = saw;
    float width = 50;         // %: where the middle of the cycle falls (a pulse's width; bends the other shapes)
    float dynamics = 100;     // %: 100 each cycle as loud as it was, 0 all alike (-18 dBFS)
    float consonants = 0;     // dB (-60 = off): what has no cycles
    int every = keep;
    float stretch = 100;      // %, an octave down: 0 every 2nd cycle is removed, 100 one shape is stretched over two; between: both, mixed
    float howMuch = 100;      // %: how far the 2nd cycle is removed, and the stretched shape replaces the plain one
    float cutoff = 20000;     // Hz (from 18 kHz up the filter fades out)
    float emphasis = 0;       // %
    float follow = 0;         // %: the cutoff moves with the cycles' length (100: an octave for an octave, from 220 Hz)
    float open = 0;           // octaves: how far a note opens the filter, over the cutoff
    // how it opens: an envelope each note starts, scaled by loudness. As they stand here, by loudness alone
    float attack = 0.5f;      // ms: to fully open
    float decay = 250;        // ms: from there most of the way to sustain
    float sustain = 100;      // %: how open it stays while the note sounds
    float release = 250;      // ms: closing once the note has ended (the gate shut)
    float touch = 50;         // %: how much loudness counts. 0: every note opens it the same; 50: from -48 to -12 dBFS; 100: 14 dB under the
                              // loudest of late opens nothing (an envelope follower)
    // a second shape beside the first, drawn from the same cycles: its own shape, width and every 2nd cycle
    int shape2 = pulse;
    float width2 = 50;
    float phase = 0;          // degrees, -90 to 90: how much later (+) or earlier its cycles begin (of the sound's own cycle, an octave down too)
    int every2 = keep;
    float stretch2 = 100, howMuch2 = 100;
    float balance = 0;        // %: 0 only the first, 50 both alike, 100 only the second
    // a slow wave that moves the widths and the phase about where they are set. Every note starts it afresh (the gate, or a new attack)
    int lfoShape = lfoSine;
    float lfoRate = 2;        // Hz
    float lfoDelay = 0;       // ms from the note's start until it goes at its full rate: from standstill, along an S curve. 0: at once
    float lfoAmount = 0;      // %: 100 moves a width by 45 points and the phase by 90 degrees, to both sides (never past their ends). 0: off
    int lfoWidth1 = 1, lfoWidth2 = 0, lfoPhase2 = 0;   // what it moves
    float mix = 100;          // %
    float output = 0;         // dB
};

constexpr float lfoWidthSwing = 45, lfoPhaseSwing = 90;     // at 100 %
inline bool lfoWorks (const Settings& s) { return s.lfoAmount > 0 && (s.lfoWidth1 != 0 || s.lfoWidth2 != 0 || s.lfoPhase2 != 0); }
float lfoAt (int shape, double phase);                      // -1..1; phase: 0..1

// A step with nothing over the top of the band, as early as it can be (minimum phase): what it differs by from a plain step
class Steps
{
public:
    static constexpr int length = 48, fine = 64;
    Steps();
    void reset() { std::fill (std::begin (ring), std::end (ring), 0.0f); at = 0; }
    void add (float ago, float height);          // a jump by height, `ago` samples (0..1) before this one
    float next() { const float v = ring[at]; ring[at] = 0; at = (at + 1) % length; return v; }
private:
    const float* table;
    float ring[length] {};
    int at = 0;
};

class Engine
{
public:
    void prepare (double sampleRate);
    void reset();
    void set (const Settings& s) { wanted = s; }
    void process (float* const* channels, int numChannels, int count);   // one or two channels, in place
    void process (float* samples, int count) { process (&samples, 1, count); }
    long long time() const { return now; }        // samples since reset(): the clock onCycle's times are on (audio thread)

    // for a display: the next process() also writes each shape by itself here (before the balance and the filter; `count` samples each)
    void showShapes (float* one, float* two) { shown1 = one; shown2 = two; }

    float shownCycle() const { return cycleNow.load (std::memory_order_relaxed); }   // samples; 0: none found

    // the filter's envelope, for a display: attack, decay, sustain, release alone (0..1), the stage it is in and since when (s)
    enum Stage { resting, attacking, decaying, sustaining, releasing };
    float shownEnvelope() const { return envNow.load (std::memory_order_relaxed); }
    int shownStage() const { return stageNow.load (std::memory_order_relaxed); }
    float shownStageTime() const { return stageTimeNow.load (std::memory_order_relaxed); }
    float takeOpened() { return openedNow.exchange (0, std::memory_order_relaxed); }   // how far it really opened (0..1): the highest since last asked

    float shownLfo() const { return lfoShown.load (std::memory_order_relaxed); }   // where the slow wave is, -1..1 (0 before it begins and between notes)

    // called at every cycle start, on the audio thread, for a display: the sample time, whether it was taken as a cycle,
    // whether it is a 2nd one (what an octave down removes or stretches over)
    void (*onCycle) (void*, double, bool, bool) = nullptr;
    void* onCycleData = nullptr;

private:
    // late: how far back the voice's own sound is taken from (samples)
    struct Drawn { double start = 0, length = 1; float gain = 0, w = 0.5f, rms = 1; int shape = saw; double late = 0; bool edged = false; };
    struct Look { int shape; float width; int every; float stretch, howMuch; };
    // a sine and a triangle have no highs to hide a corner in: a new loudness comes in over 3 ms (longer is heard as a late note), and the shape takes the
    // sound's place without one
    struct Rise { double start = 0, length = 1; float from = 1; };         // from: the last loudness against the new one
    // one shape as it is being drawn
    struct Layer
    {
        Drawn plain, wide;
        float blendGain = 1, blendSide = 1;   // keep REMOVE and STRETCH together as loud as each alone; -1: one upside down, or their low notes cancel
        Rise rise;
        float loudDrawn = 0;
        float seam = 0;                       // the voice's own pieces: what the last one ended on, let go smoothly
        int seamLeft = 0, seamLength = 1;
        Steps steps;
    };
    float valueAt (const Drawn& d, double t, bool half) const;
    void evenBlend (Layer& a, const Look& look, const Drawn& d, double t, float removed, float stretched);
    void draw (Layer& a, const Look& look, double t, float ago, double cycle, int second, bool first, double late);
    float next (Layer& a, double t, bool retimed);
    void secondStarts (double t, float ago, bool first);
    void secondGoesOn();
    void setBalance();
    float moved (float set, int on, float swing, float least, float most) const { return on == 0 || ! lfoOn ? set : std::clamp (set + swing * wanted.lfoAmount / 100 * lfoNow, least, most); }
    void moveLfo (float seconds);
    void lfoNoteStarts() { lfoPhase = lfoTime = 0; }
    Look look1() const { return { wanted.shape, moved (wanted.width, wanted.lfoWidth1, lfoWidthSwing, 5, 95), wanted.every, wanted.stretch, wanted.howMuch }; }
    Look look2() const { return { wanted.shape2, moved (wanted.width2, wanted.lfoWidth2, lfoWidthSwing, 5, 95), wanted.every2, wanted.stretch2, wanted.howMuch2 }; }
    float inputAt (double t) const;
    struct Repeat { double lag = 0; float same = 0, near = 0; double nearLag = 0; };   // near: the best close to a given length
    Repeat findRepeat (double close);
    void lose (double t);
    void cycleStarts (double t, float ago);
    void listenLow();
    bool noteStarts() const;
    bool pluckedAgain() const;
    void noteFollows();
    void startNote();
    void comeBack (float rises, float falls, float held, float dt);
    double edge (const Drawn& d) const { return d.start + d.length * d.w; }

    Settings wanted;
    filters::Ladder24 ladder;
    double rate = 48000;
    long long now = 0;
    std::vector<float> past;                       // the input, for the stretched voice
    int mask = 0;

    // listening
    float lowCut = 0, s1 = 0, s2 = 0, listenHz = 180, before = 0, wave = 0, dip = 0, topLevel = 0, lowLevel = 0, loud = 0;
    bool armed = false, gateOpen = false;
    double lastStart = -1e9, length = 0, period = 0, openedAt = -1e9;
    double energy = 0, counted = 0;
    float body1 = 0, body2 = 0, body3 = 0, bodyLevel = 0;
    float trust = 0, level = 0;
    // how the sound repeats: the input under 1.5 kHz, at about 8 kHz
    std::vector<float> soft, line;
    std::vector<double> sums;
    int every8 = 6, softAt = 0, softCount = 0, sinceLook = 0;
    bool locked = false, ready = false;      // cycles are being drawn; their length is known and the first may begin
    double candidate = 0, readyAt = 0, crossing = -1e9, gap = 0;
    int seen = 0, age = 0;            // how often a new length was seen running; cycles since the first
    // LISTEN FOR LOW only: a bass note's cycle is so long that waiting for a few of them is heard as a late note
    static constexpr int forever = 80000;
    int heard = 0;                    // how much of the sound (at 8 kHz) belongs to this note: what came before its attack doesn't count
    int sinceAttack = 0, sinceLost = 0;
    // drawing
    Layer one, two;
    int turn = 0;
    // the second shape. Its cycle for the sound's cycle m begins `phaseNow` (-0.25..0.25) of a cycle after m does, or before: then while m - 1 runs
    bool twoLives = false, waiting = false;
    int lead = 0;                             // the cycle it is in, less the sound's: 0 or -1 (1 for a moment)
    int nextSecond = 0;
    double phaseNow = 0, nextAt = 0;
    float balanceNow = 0, gain1 = 1, gain2 = 0;
    float* shown1 = nullptr;
    float* shown2 = nullptr;
    static float riseAt (const Rise& rise, double t);
    float shapedSoft = 0, passedSoft = 0;
    // what is heard before the cycles are found: as dull as the shape that follows, or every attack clicks
    float soft1[2] {}, soft2[2] {}, soft3[2] {}, dull = 1, filterHz = 20000;
    bool hiss = false;
    float brightMean = 0, brightPeak = 0;     // the sound over 1.5 kHz: an s goes on, a tick of the mouth is over at once
    double lastPeriod = 0, lostAt = -1e9;
    // glides
    float shaped = 0, passed = 0, gateGain = 0, cut = 14 /* octaves over 1 Hz */, k = 0, wet = 1, out = 1, loudness = 0, pitchOct = 0, dcIn = 0, dcOut = 0;
    std::atomic<float> cycleNow { 0 };
    // the filter's envelope
    int stage = resting, sinceNote = 0, sinceLfo = 0;
    // a note that follows another without a break: its pitch settles somewhere else, or the loudness dips and comes back
    struct Joined
    {
        bool known = false;                                // the pitch of the note that sounds: `pitch` (octaves), following it slowly
        double pitch = 0;
        bool byPitch = false, movedOn = false;             // this note was found by its pitch, which had settled then (not by an attack); the pitch has just left it
        struct Flat { double lowest = 0, highest = 0, since = 0; };
        Flat calm, near;                                   // for how long (s) the drawn pitch has stayed within 0.1 and 0.6 of a semitone
        Flat still;                                        // and the cycles' own within 0.4
        double heldFor = 0, awayFor = 0;                   // s: the longest that this note's own pitch was held; since when the cycles' own has been another
        float loud = -100, dip = 0, usual = -100;          // dB: now, its lowest of late (it rises slowly), and as it has been for the last 0.1 s
    } joined;
    bool follows = false;
    double ownLag = 0;                                     // the newest cycle's length as measured (samples; 0: unknown), before `period` glides there
    float ownClear = 0;                                    // how much alike the sound was there (0..1)
    // a start that may be the first fret of a slide, and where the envelope would be without it
    struct Slide
    {
        bool watched = false, going = false, goingBack = false;
        double way = 0, from = 0, since = 0;               // up or down; the pitch (semitones) of the last fret, and since when (s)
        float envelope = 0;
        int stage = resting;
    } slid;
    int touched = 0;                                       // ms since a burst of highs: a new pluck, unless the string is only being stopped
    float touchedAt = 0;                                   // how loud (dB) the string was then
    bool shutting = false;                                 // a new note shuts the filter first, in 4 ms: its attack always starts from nothing
    std::vector<float> highs;                              // the sound over 1.5 kHz, its size at 8 kHz (beside `soft`)
    float highest8 = 0;
    float envelope = 0, stageTime = 0, byLoudness = 1 /* 1: loudness alone opens it */, touchNow = 0.5f, playedDb = -100, loudestDb = -100;
    bool loudnessAlone() const { return wanted.attack < 0.51f && wanted.sustain > 99.99f && std::abs (wanted.touch - 50) < 0.01f; }
    std::atomic<float> envNow { 0 }, stageTimeNow { 0 }, openedNow { 0 };
    std::atomic<int> stageNow { 0 };
    // the slow wave: moved at 8 kHz, taken by each cycle as it begins
    bool lfoOn = false;
    double lfoPhase = 0, lfoTime = 0;
    float lfoNow = 0;
    std::atomic<float> lfoShown { 0 };
};
} // namespace fx::cycleshaper
