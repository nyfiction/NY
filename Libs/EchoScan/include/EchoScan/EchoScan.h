// EchoScan: finds the delay (echo) effects in a finished stereo mix and measures them: each side's delay time, how
// loud its echoes are against the sound they repeat, its repeats (feedback), whether it bounces side to side, and the
// note value each time is at a given tempo. Pure analysis in plain C++20: no threads, no files, no JUCE.
//
// How: an echo is a sample-exact copy of a sound that is already in the mix, so each side is cross-correlated with the
// mid (L + R) / 2 over 20 ms - 2 s of lag, whitened (every frequency weighs alike) so the copies show as needle-sharp
// peaks; musical repetition (a riff played again, a held chord) is never sample-exact and only makes broad humps, which
// are taken away. The strongest needle on each side is its delay; needles at twice and three times it are the repeats,
// and one at the sum of both sides' times means ping-pong. Levels come from short-time spectra at the moments the
// repeated sound clearly leads the mid (strong, the same on both sides: a mono source), echo against source.
#pragma once

#include <string>
#include <vector>

namespace ny::echoscan
{
struct Settings
{
    double minLagMs = 20.0, maxLagMs = 2000.0;   // delay times looked for
    double lowHz = 250.0, highHz = 8000.0;       // band compared (below: bass and kick hide echoes; above: little)
    double from = 0.0, to = -1.0;                // seconds analysed (to < 0: the end); earlier sound is used as history
    double bpm = 0.0;                            // > 0: note values are named
    double minZ = 12.0;                          // how far above the noise floor a needle must be to count
};

struct Repeat
{
    double ms = 0.0;        // when, after the dry sound
    double levelDb = 0.0;   // against the dry sound (its level in the mid)
    double z = 0.0;         // how clearly it stands out (needle height / noise floor)
};

struct Line   // one side's echoes
{
    int side = 0;                 // 0 left, 1 right
    double ms = 0.0;              // delay time (sub-sample)
    double z = 0.0;
    std::vector<Repeat> repeats;  // first, second, third (a repeat that isn't there has z < minZ)
    double feedbackDb = 0.0;      // second repeat against the first
    std::string note;             // the nearest, e.g. "1/4", "1/8 dotted", "1/8 triplet"; "" without a tempo
    double noteErrorMs = 0.0;     // measured minus the note value
};

struct Result
{
    bool found = false;           // false: no echo stands out on either side
    Line left, right;
    bool pingPong = false;        // a needle at left + right time: each side's repeat feeds the other
    struct Other { int side; double ms, z; };
    std::vector<Other> others;    // needles that are neither delay, repeat nor the two sides' difference
    double seconds = 0.0;         // how much sound was analysed
};

// left / right: the whole file (n samples each), so sound before `from` serves as history.
Result scan (const float* left, const float* right, size_t n, double rate, const Settings& settings = {});

// The nearest note value to ms at bpm (straight, dotted and triplet, 1/1 to 1/32, and the tied 5/16, 5/8, 7/16);
// error in ms (measured - note). More than 0.5 % off: the time was set in ms (or the delay's tempo differs).
std::string noteName (double ms, double bpm, double* errorMs = nullptr);

// A text report of a result (what the command-line tool prints).
std::string report (const Result& r, const Settings& settings);
}
