// The Record panel's spectrum (2.18.0, the owner: "a spectrogram analysis live visualization ... after playing a note
// it doesn't clear, so that I can see what happened with the last note I played. It'll start live-analyzing again
// only after a certain amplitude threshold was reached after a quiet time, and remained for 10ms or more"; then:
// "the frequencies on the x axis, so I have good separation between different frequencies ... it needs to be very
// clear which freqs are where").
//
// Fed the input (mono) on the message thread, every 20 ms it measures the spectrum (an 8192-point Hann window at
// 48 kHz: ~0.17 s, zero-padded to 16384: read every 2.9 Hz) at `points` frequencies spread on a musical (log) scale from 30 Hz to 16 kHz, in
// dBFS (a sine at full scale = 0 dB). For the note being shown it keeps:
//   now      the latest spectrum (while live)
//   average  the note's average (power) spectrum, over its whole length
//   peak     the loudest each frequency got during the note
//
//   waiting  no note yet (the panel just opened): only `now` moves (2.18.1: the window shows it dimmed)
//   live     a note is sounding: now, average and peak move
//   holding  the note went quiet (150 ms under the quiet level): average and peak stay as they were
//
// A new note starts (everything cleared) when the level has been quiet for 150 ms or more and then stays at or over
// the start level for 10 ms. Start level = the louder of -66 dBFS and 12 dB over the background noise (the quietest
// tenth of the 10 ms levels in the last 6 s; nothing starts before 0.2 s of it is measured); quiet = 6 dB under the
// start level. Every 2.5 ms: quiet = the RMS of the last 10 ms under it; a start = the 2.5 ms peak over the start
// level four times in a row (so a 5 ms click doesn't). 2.18.1: the noise was the RMS but quiet was read by peaks (room
// noise's peaks never counted as quiet), and the start level was at least -45 dBFS (a quiet microphone never got there). Core only (no window): tested by ChopTests; the panel's Spectrum view draws it.

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <vector>

namespace sc
{
class NoteSpectrum
{
public:
    enum class State { waiting, live, holding };

    void reset (double rate, int points);   // clears everything
    void feed (const float* mono, int count);

    State state() const { return st; }
    int points() const { return (int) now.size(); }
    const std::vector<float>& current() const { return now; }     // dBFS per point (the latest 10 ms)
    const std::vector<float>& average() const { return mean; }    // dBFS per point, the note's average
    const std::vector<float>& peak() const { return top; }        // dBFS per point, the note's loudest
    std::uint64_t version() const { return changes; }             // moves whenever something shown changes

    float startLevelDb() const;                                   // where a new note starts (dBFS)
    float noiseDb() const { return noise; }
    double noteSeconds() const;                                   // the note shown: how long it sounded
    float noteHz() const { return hz; }                           // its pitch (0 = not read yet / none)

    static float pointHz (int point, int points);                 // the frequency a point shows
    static float positionOf (float hz);                           // 0..1 across the scale
    static constexpr float lowHz = 30.0f, highHz = 16000.0f, floorDb = -100.0f;

private:
    void measure();
    void readPitch();

    double rate = 48000.0;
    int fftSize = 8192, hop = 480, sub = 120;
    std::vector<float> history;      // the last fftSize samples (a ring)
    std::int64_t written = 0;
    int subFill = 0, hopFill = 0, hops = 0;
    double subSquares = 0.0, hopSquares = 0.0;
    float subPeak = 0.0f;
    std::array<double, 4> subEnergy {};   // the last four 2.5 ms (mean squares): the 10 ms level
    std::int64_t subCount = 0;

    State st = State::waiting;
    bool armed = false;              // quiet long enough: the next loud 10 ms starts a note
    double quietMs = 0.0, aboveMs = 0.0;
    float noise = -120.0f;
    std::deque<float> levels;        // 10 ms RMS levels (the last 6 s), for the noise
    std::vector<float> sorted;

    std::vector<float> now, mean, top;
    std::vector<double> powerSum;    // the note's summed power per point (mean = it / measured)
    int measured = 0;
    std::int64_t noteStart = 0, noteEnd = 0;   // samples
    std::vector<float> noteSamples;  // the note's first second (for its pitch)
    float hz = 0.0f;
    std::uint64_t changes = 0;
    std::vector<float> fftIn;
    std::vector<double> binAt;       // each point's position in FFT bins
    std::vector<int> binLo, binHi;   // each point's bins (wide at the top: the loudest of them)
};
} // namespace sc
