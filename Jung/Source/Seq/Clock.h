// The sequencer clock: musical time (quarter notes = "ppq", bars, beats) for each audio block.
//
// Two sources:
//   host     : while the host transport plays, everything comes from the host's song position
//              (ppq, tempo, time signature, bar start). Nothing is accumulated between blocks,
//              so loops, jumps and tempo changes are followed exactly.
//   internal : while the host is stopped, a pattern key starts our own clock at the host's
//              tempo and meter. That key press is bar 1, beat 1 (ppq 0), at its exact sample.
//
// Stopping (user decision 7): when the host transport stops, the internal clock does not take
// over; patterns stop. The internal clock only runs after a pattern key while stopped, and it
// stops when the host transport starts (the host takes over) or when told to.
//
// Meter: any time signature. A "beat" is one denominator note (7/8 -> eighth notes = 0.5 ppq).
// Bar index: the host (AU) reports no bar number, so it is bar start / bar length. That is exact
// in a constant meter and always consistent between playback and offline bounce.
//
// No JUCE dependency, no allocation.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace jung
{
// What the processor reads from the host each block (fields not reported stay "has... = false").
struct HostInfo
{
    bool playing = false;
    double bpm = 120.0;
    int numerator = 4, denominator = 4;
    bool hasPpq = false;
    double ppq = 0.0;
    bool hasBarStart = false;
    double barStartPpq = 0.0;
    bool hasTimeInSamples = false;
    int64_t timeInSamples = 0;
};

// Musical time for one block. Valid only when `running`.
struct BlockTime
{
    bool running = false;          // host playing, or internal clock running
    bool fromHost = false;
    double ppqStart = 0.0;         // song position of sample 0 of the block
    double ppqPerSample = 0.0;
    double bpm = 120.0;
    int numerator = 4, denominator = 4;
    double barLengthPpq = 4.0;     // numerator * 4 / denominator
    double beatLengthPpq = 1.0;    // 4 / denominator
    double barStartPpq = 0.0;      // start of the bar containing ppqStart
    int64_t barIndex = 0;          // 0-based bar number of that bar

    double ppqAt (double sampleOffset) const { return ppqStart + sampleOffset * ppqPerSample; }
};

class Clock
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        internalRunning = false;
        wasPlaying = false;
        internalPpq = 0.0;
    }

    // Call once at the start of every block.
    BlockTime advance (const HostInfo& host, int numSamples)
    {
        transportStopped = wasPlaying && ! host.playing;
        transportStarted = ! wasPlaying && host.playing;
        wasPlaying = host.playing;
        blockSamples = numSamples;

        BlockTime t;
        t.bpm = host.bpm > 0.0 ? host.bpm : 120.0;
        t.numerator = std::max (1, host.numerator);
        t.denominator = std::max (1, host.denominator);
        t.beatLengthPpq = 4.0 / t.denominator;
        t.barLengthPpq = t.numerator * t.beatLengthPpq;
        t.ppqPerSample = t.bpm / (60.0 * sr);

        if (host.playing)
        {
            internalRunning = false;   // the host takes over
            t.running = true;
            t.fromHost = true;
            t.ppqStart = host.hasPpq ? host.ppq
                                     : (host.hasTimeInSamples ? (double) host.timeInSamples * t.ppqPerSample : 0.0);
            t.barStartPpq = host.hasBarStart ? host.barStartPpq
                                             : std::floor (t.ppqStart / t.barLengthPpq + 1.0e-9) * t.barLengthPpq;
        }
        else if (internalRunning)
        {
            t.running = true;
            t.ppqStart = internalPpq;
            t.barStartPpq = std::floor (internalPpq / t.barLengthPpq + 1.0e-9) * t.barLengthPpq;
        }

        // If the reported bar start is stale (some hosts at bar lines), move it forward.
        while (t.running && t.ppqStart >= t.barStartPpq + t.barLengthPpq - 1.0e-9)
            t.barStartPpq += t.barLengthPpq;
        t.barIndex = (int64_t) std::llround (t.barStartPpq / t.barLengthPpq);

        if (internalRunning)
            internalPpq += numSamples * t.ppqPerSample;
        current = t;
        return t;
    }

    // A pattern key while the host is stopped: start the internal clock so that sample
    // `offset` of the current block is ppq 0 (bar 1, beat 1). Returns the updated block time.
    BlockTime startInternal (int offset)
    {
        if (current.fromHost)
            return current;
        BlockTime t = current;
        t.running = true;
        t.ppqStart = -offset * t.ppqPerSample;
        t.barStartPpq = 0.0;   // the block starts in the "bar before"; bar 0 begins at `offset`
        t.barIndex = 0;
        if (offset > 0)
        {
            t.barStartPpq = -t.barLengthPpq;
            t.barIndex = -1;
        }
        internalRunning = true;
        internalPpq = t.ppqStart + blockSamples * t.ppqPerSample;
        current = t;
        return t;
    }

    void stopInternal() { internalRunning = false; }

    bool isInternalRunning() const { return internalRunning; }
    bool didTransportStop() const { return transportStopped; }    // during the last advance()
    bool didTransportStart() const { return transportStarted; }
    const BlockTime& getBlockTime() const { return current; }

private:
    double sr = 48000.0;
    bool internalRunning = false, wasPlaying = false, transportStopped = false, transportStarted = false;
    double internalPpq = 0.0;
    int blockSamples = 0;
    BlockTime current;
};
} // namespace jung
