// Cycle Shaper (1.20.0): every cycle of a single voice or instrument redrawn in another shape, live. An engine a plug-in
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
#include <atomic>
#include <vector>

namespace fx::cycleshaper
{
enum Shape { voice, sine, triangle, saw, pulse, shapeCount };
enum Listen { low, mid, high };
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
    float open = 0;           // octaves: opened by loudness
    float mix = 100;          // %
    float output = 0;         // dB
};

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

    float shownCycle() const { return cycleNow.load (std::memory_order_relaxed); }   // samples; 0: none found

    // called at every cycle start, on the audio thread, for a display: the sample time, whether it was taken as a cycle,
    // whether it is a 2nd one (what an octave down removes or stretches over)
    void (*onCycle) (void*, double, bool, bool) = nullptr;
    void* onCycleData = nullptr;

private:
    struct Drawn { double start = 0, length = 1; float gain = 0, w = 0.5f, rms = 1; int shape = saw; };
    float valueAt (const Drawn& d, double t, bool half) const;
    void evenBlend (const Drawn& d, double t, float removed, float stretched);
    float inputAt (double t) const;
    struct Repeat { double lag = 0; float same = 0, near = 0; double nearLag = 0; };   // near: the best close to a given length
    Repeat findRepeat (double close);
    void lose (double t);
    void cycleStarts (double t, float ago);
    double edge (const Drawn& d) const { return d.start + d.length * d.w; }

    Settings wanted;
    Steps steps;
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
    // drawing
    Drawn plain, wide;
    int turn = 0;
    float blendGain = 1, blendSide = 1;       // keep REMOVE and STRETCH together as loud as each alone; -1: one upside down, or their low notes cancel
    // a sine and a triangle have no highs to hide a corner in: a new loudness comes in over 3 ms (longer is heard as a late note), and the shape takes the
    // sound's place without one
    struct Rise { double start = 0, length = 1; float from = 1; } rise;    // from: the last loudness against the new one
    float riseAt (double t) const;
    float loudDrawn = 0, shapedSoft = 0, passedSoft = 0;
    float seam = 0;             // the voice's own pieces: what the last one ended on, let go smoothly
    int seamLeft = 0, seamLength = 1;
    // what is heard before the cycles are found: as dull as the shape that follows, or every attack clicks
    float soft1[2] {}, soft2[2] {}, soft3[2] {}, dull = 1, filterHz = 20000;
    bool hiss = false;
    float brightMean = 0, brightPeak = 0;     // the sound over 1.5 kHz: an s goes on, a tick of the mouth is over at once
    double lastPeriod = 0, lostAt = -1e9;
    // glides
    float shaped = 0, passed = 0, gateGain = 0, cut = 14 /* octaves over 1 Hz */, k = 0, wet = 1, out = 1, loudness = 0, pitchOct = 0, dcIn = 0, dcOut = 0;
    std::atomic<float> cycleNow { 0 };
};
} // namespace fx::cycleshaper
