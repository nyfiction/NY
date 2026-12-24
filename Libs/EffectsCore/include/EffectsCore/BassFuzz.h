// Bass Fuzz (EffectsCore 1.16.0, 2026-12-19; made for DeepFuzz, the owner's plug-in): a bass guitar (one note at a time) in, a tight synth-like fuzz bass out, playable live.
//
//   input -> LEVELER (each note judged at its pluck, its own fade kept; the gate and the note finding listen before it)
//         -+-> CLEAN   compressor (punch: its attack) -> warmth -> low-pass: the weight under the sound, the bass itself
//          +-> SYNTH   two oscillators (saw, pulse of any width, or triangle) and an optional sub -> 24 dB ladder, following the string
//          +-> FUZZ    bass and / or synth -> low cut -> (octave up) -> two clipping stages at 4x (biased) -> body / top / mids
//          sum -> (FILTER: an envelope low-pass, on the fuzz alone or on the sum) -> glue compressor -> output -> limiter (no delay)
//
// No look-ahead anywhere: a low note's pitch takes about two of its periods to know (E1: 50 ms), which nobody can wait
// for while playing. So at each pluck the synth layer starts from the string's own waveform, squared off, and the
// oscillators fade in over it once the note is known, locked in phase to the string (so they never beat with it, and
// no reference tuning is needed: they play what the string plays).
// Nothing allocates or locks in process().
#pragma once

#include "EffectsCore/Dsp.h"
#include "EffectsCore/Effect.h"
#include "EffectsCore/Filters.h"
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace fx::bassfuzz
{
struct Settings
{
    float input = 0;            // dB
    float leveler = 0;          // %: soft and hard notes brought together before everything else
    float release = 150;        // ms: how long the gate takes to close (the clean layer; synth and fuzz take half of it)
    float cleanLevel = 0;       // dB (-60 = off)
    float cleanTop = 200;       // Hz: the clean layer's low-pass, 12 dB an octave (DeepFuzz's knob: 70 - 800 until 1.19.0, then up to 3000)
    float cleanLow = 30;        // Hz: and its low cut, 24 dB an octave
    float cleanEven = 50;       // %: compression
    float warmth = 0;           // %: a gentle saturation before its low-pass: harmonics a lean bass does not have
    float synthLevel = -12;     // dB
    float detune = 7;           // cents
    float sub = -60;            // dB, an octave under (-60 = off)
    float cutoff = 900;         // Hz
    float resonance = 30;       // %
    float sweep = 0;            // octaves: how far the filter moves at each note
    float sweepRise = 2;        // ms
    float sweepFall = 150;      // ms
    float follow = 50;          // %: the synth's loudness follows the string's
    float fuzzLevel = -12;      // dB
    float fuzzSource = 50;      // %: 0 = the bass, 100 = the synth
    float fuzzLowCut = 120;     // Hz, before the clipping
    float sustain = 70;         // %: the clipping's gain
    float tone = 25;            // %: 25 = gritty mids, 75 = a thin fizz (toneShape)
    float swell = 0;            // %: the fuzz grows into each note by this much
    float swellTime = 80;       // ms
    float glue = 40;            // %
    float output = 0;           // dB
    float gateDb = -50;         // dBFS: under this everything closes (the clean layer more slowly, so a note's end is not chopped)
    float wave = 0;             // the oscillators' waveform (1.17.0): 0 saw (as before), 1 pulse, 2 triangle
    float width = 50;           // %: the pulse's width (1.17.0): 50 = a square, 5 = a thin buzz
    float mids = 0;             // dB (1.17.0): the fuzz's 1 kHz, up or down from what TONE gives it (-12 .. +12)
    float bias = 0;             // % (1.17.0): the fuzz clips one side harder: warmer, then sputtering, choked
    float octave = 0;           // % (1.17.0): the fuzz fed by the string rectified, an octave up (an octave-fuzz pedal's trick)
    float punch = 0;            // % (1.17.0): the clean layer's compressor (Even) waits before it holds a note down: the pluck gets through
    // the envelope filter (1.19.0): a 24 dB low-pass that each note opens and lets close again, on the fuzz alone or on everything
    float filterOn = 0;         // 0 off (the sound as before, bit for bit), 1 on
    float filterAll = 0;        // 0 the fuzz layer only, 1 the whole sound (before glue)
    float filterCutoff = 200;   // Hz: where it rests, between notes
    float filterDepth = 3;      // octaves: how far over the cutoff each note opens it
    float filterEmphasis = 30;  // %: the peak at the cutoff (the ladder's feedback)
    float filterAttack = 5;     // ms: to fully open
    float filterDecay = 200;    // ms: down to the sustain
    float filterSustain = 40;   // %: of the depth, held while the note sounds
    float filterRelease = 250;  // ms: closing again once the note has ended (the gate shut)
    float filterTouch = 0;      // %: how much the playing scales the opening (0 every note the same, 100 the depth follows how hard
                                //    and how loud: a soft note opens it a little, a dying note closes it)
};
enum Wave { sawWave, pulseWave, triangleWave, waveCount };
const std::vector<std::string>& waveNames();   // "Saw", "Pulse", "Triangle"
const std::vector<std::pair<std::string, float Settings::*>>& settingNames();

// What TONE does after the clipping: the sound under body and over top is cut, and 1 kHz lifted by mids (dB). The points at
// 25 % and 75 % are the two measured sounds; between and beyond them it moves evenly.
// air: how much passes over top all the same (the fizz is not shut off there; grit is)
struct ToneShape { float body, top, mids, air; };
ToneShape toneShape (float tone);

// The newest moments of every layer, for the panel's screens: the audio thread writes, the panel reads (no lock; a
// reading keeps well away from where the writing is)
enum Layer { string, clean, synth, fuzz, mix, layerCount };
class LayerTap
{
public:
    using Frame = std::array<float, layerCount>;
    void prepare (int frames) { ring.assign ((size_t) frames, Frame {}); written = 0; }
    void push (const Frame& f) noexcept { const auto w = written.load (std::memory_order_relaxed); ring[(size_t) (w % ring.size())] = f; written.store (w + 1, std::memory_order_release); }
    // the newest frames, oldest first; how many there were
    int readLatest (std::vector<Frame>& out, int count) const;
private:
    std::vector<Frame> ring;
    std::atomic<unsigned long long> written { 0 };
};

// The note of a bass string as it plays, 28-420 Hz. Compares the newest stretch of sound with the one just before it,
// each as long as the period in question, so a high note is known sooner than a low one (after about two periods).
class NoteFollower
{
public:
    void prepare (double rate);
    void reset();
    void pluck() { since = 0; agreed = 0; sure = false; }   // what was heard before this no longer counts
    bool push (float x);                        // true: a new reading (every 2.5 ms)
    double hz() const { return note; }          // the last known note
    bool known() const { return sure; }         // ... and it is the one sounding now
    bool takeBreak() { const bool b = broke; broke = false; return b; }      // the string suddenly stopped repeating itself: plucked anew
    bool takeChange() { const bool b = changed; changed = false; return b; }   // a different note from the last one known
private:
    fx::Biquad design[3];
    double s[3][2] {};
    std::vector<float> ring, line;
    std::vector<double> like;
    double low = 4400, note = 0, waiting = 0;
    int factor = 10, phase = 0, at = 0, hop = 11, sinceRead = 0, longest = 160, shortest = 10, since = 0, agreed = 0, lost = 0, strange = 0;
    bool sure = false, changed = false, broke = false;
    void read();
    double alike (int lag, int shortestStretch) const;
};

// New plucks: a burst over everything the string did in the last 45 ms. That is longer than the lowest string's period, so
// the string's own cycles, each a small burst too, do not count. Heard in two bands (over 250 Hz and over 900 Hz).
class PluckFinder
{
public:
    void prepare (double rate);
    void reset();
    bool push (float x, float quiet);           // true: a pluck begins here; quiet: bursts under this are nothing
private:
    static constexpr int slots = 45;            // of 1 ms
    struct Band { fx::filters::HighPass12 cut; float g = 0, now = 0, past[slots] {}; } band[2];
    int slotLength = 44, inSlot = 0, at = 0, sinceLast = 0;
};

class Engine
{
public:
    Engine();
    void prepare (double rate, int maxBlock);
    void reset();
    void set (const Settings& s) { wanted = s; }
    void process (float* samples, int count);      // one channel, in place; any count
    // for the panel (any thread)
    float shownHz() const { return hzNow.load (std::memory_order_relaxed); }        // the note now, 0: not known
    bool shownLocked() const { return lockedNow.load (std::memory_order_relaxed); }  // the oscillators are playing
    float shownStringDb() const { return stringNow.load (std::memory_order_relaxed); }   // how loud the string is, as the gate sees it
    bool shownOpen() const { return openNow.load (std::memory_order_relaxed); }          // the gate
    long shownPlucks() const { return plucksNow.load (std::memory_order_relaxed); }      // note starts heard so far
    float shownLiftDb() const { return liftNow.load (std::memory_order_relaxed); }   // what the leveler does now
    // the envelope filter now: its envelope 0..1 (TOUCH's scaling in it), its stage (0 resting, 1 attack, 2 decay, 3 sustain, 4 release) and how long it has been in it (s)
    float shownFilterEnvelope() const { return envNow.load (std::memory_order_relaxed); }
    // the envelope as A D S R alone shape it (without TOUCH's scaling)
    float shownFilterShape() const { return shapeNow.load (std::memory_order_relaxed); }
    // and the highest it reached since the last call (a display drawing its course must not miss a short opening)
    float takeFilterEnvelopeHigh() { return envHighNow.exchange (0.0f, std::memory_order_relaxed); }
    int shownFilterStage() const { return stageNow.load (std::memory_order_relaxed); }
    float shownFilterStageTime() const { return stageTimeNow.load (std::memory_order_relaxed); }
    float takeLowestLimiterGain() { return limiter->takeLowestGain(); }
    LayerTap layers;
    // for tests and displays
    double noteHz() const { return follower.known() ? follower.hz() : 0; }
    float oscillatorsIn() const { return oscIn; }  // 0: the string's own waveform, 1: the oscillators
    double oscillatorHz() const { return playedHz; }   // what they play now, the lock to the string included
    long plucks() const { return pluckCount; }
    struct Layers { bool clean = true, synth = true, fuzz = true; } hear;   // the layers heard (a panel's mute and solo; tools: one layer alone): a change fades over 10 ms

private:
    static constexpr int most = 64;                // a block: longer ones are done in pieces, so glides do not depend on the host
    void block (float* samples, int count);
    std::atomic<float> hzNow { 0.0f }, liftNow { 0.0f }, stringNow { -100.0f };
    std::atomic<bool> openNow { false };
    std::atomic<long> plucksNow { 0 };
    std::atomic<bool> lockedNow { false };
    std::atomic<float> envNow { 0.0f }, shapeNow { 0.0f }, envHighNow { 0.0f }, stageTimeNow { 0.0f };
    std::atomic<int> stageNow { 0 };
    struct Smooth { float now = 0, pole = 0; float to (float t) { return now = t + pole * (now - t); } };
    // 2x up and down with two chains of all-pass sections (as EffectsCore's Console Drive): almost no delay
    struct Chain { double c[6] {}, x[6] {}, y[6] {}; int n = 0; double run (double v); void clear(); };
    struct Twice
    {
        Chain upA, upB, downA, downB;
        double held = 0;
        Twice();
        void clear();
        void up (double v, double& a, double& b);
        double down (double a, double b);
    };
    // tanh averaged between two samples (the exact mean of the curve between them): far less aliasing than tanh itself
    struct Clip { double last = 0, sum = 0; double run (double v); };

    Settings wanted;
    double rate = 44100;
    NoteFollower follower;
    std::unique_ptr<fx::Effect> limiter;

    // what the string is doing
    float peak = 0, sinceOnset = 1, gate = 0;
    bool open = false;
    float noteSize = 0, brief = 0, lift = 1, levelerNow = 0, cleanGate = 0, gateSize = 0;   // the leveler: this note's size, the string's just now, the gain
    long pluckCount = 0;
    PluckFinder plucked;
    // clean
    float cleanGain = 0;
    fx::BiquadFilter cleanLow;
    fx::BiquadFilter cleanCut[2];
    // synth
    int waveNow = sawWave, waveWas = sawWave;   // the chosen waveform, and the one it is fading from
    float waveFade = 1, widthNow = 0.5f, heard[3] { 1, 1, 1 }, biasNow = 0, octaveNow = 0;
    double octaveDc = 0;
    double turn = 0, turn2 = 0, turnSub = 0, re[2] {}, im[2] {}, oscHz = 55, playedHz = 0;
    float oscIn = 0, cutNow = 900;
    fx::filters::Ladder24 ladder;
    fx::BiquadFilter stringLow;
    float stringDc = 0;
    // fuzz
    fx::filters::HighPass12 preCut, postCut[2];
    Twice outer, inner[2];
    Clip first, second, edges, warm;
    double between = 0;
    fx::BiquadFilter postTop[2], postMid, airTop;
    float glueGain = 0;
    std::array<Smooth, 9> knobs;
    // the envelope filter
    enum Stage { resting, attack, decay, sustaining, releasing };
    Stage stage = resting;
    float swellNow = 1;   // SWELL's gain on the fuzz now (it falls to a new note's start over a few ms, not in one sample)
    float env = 0, stageTime = 0, touchLevel = 0, touchRef = 0, filterTouchNow = 0, envOpened = 0, envHigh = 0, filterOnNow = 0, filterAllNow = 0, filterHzNow = 200, filterKNow = 0;
    fx::filters::Ladder24 fuzzFilter, allFilter;
    float topNow = 0, midNow = 0, bodyNow = 0, airNow = 0, warmNow = 0, preNow = 0, follow = 0, even = 0, glue = 0, swell = 0, sweep = 0, cleanTopNow = 0, cleanLowNow = 0;
    bool fresh = true;
};
} // namespace fx::bassfuzz

namespace fx
{
std::unique_ptr<Effect> createBassFuzz();    // the same as an Effect ("Bass Fuzz": its settings by name); listed by bassEffects()
}
