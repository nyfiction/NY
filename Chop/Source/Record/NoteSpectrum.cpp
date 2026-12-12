#include "NoteSpectrum.h"
#include <SampleCore/Pitch.h>
#include <algorithm>
#include <cmath>

namespace sc
{
namespace
{
    constexpr double quietNeedMs = 150.0, aboveNeedMs = 10.0, subMs = 2.5;
    // 2.18.1: levels are 10 ms RMS (read every 2.5 ms), the same measure as the noise; the start level follows the
    // noise down to -66 dBFS (a microphone without the browser's gain sits low: -45 had kept it from ever starting)
    constexpr float minStartDb = -66.0f, overNoiseDb = 12.0f, quietUnderDb = 6.0f;
    constexpr int noiseLevels = 600, noiseKnownAfter = 20;   // 600 x 10 ms = 6 s; arm only once 0.2 s is measured

    float dbOf (double amplitude) { return (float) (20.0 * std::log10 (std::max (amplitude, 1e-9))); }
}

float NoteSpectrum::positionOf (float hz)
{
    return (float) (std::log ((double) hz / lowHz) / std::log ((double) highHz / lowHz));
}

float NoteSpectrum::pointHz (int point, int points)
{
    const double pos = ((double) point + 0.5) / std::max (1, points);
    return (float) (lowHz * std::pow ((double) highHz / lowHz, pos));
}

void NoteSpectrum::reset (double r, int points)
{
    rate = r > 0.0 ? r : 48000.0;
    points = std::max (2, points);
    fftSize = 2048;
    while (fftSize < rate * 0.17 && fftSize < 32768)
        fftSize *= 2;
    hop = std::max (1, (int) std::lround (rate * 0.01));
    sub = std::max (1, (int) std::lround (rate * subMs / 1000.0));
    history.assign ((size_t) fftSize, 0.0f);
    fftIn.assign ((size_t) fftSize, 0.0f);
    written = 0;
    subFill = hopFill = hops = 0;
    subSquares = hopSquares = 0.0;
    subEnergy = {};
    subCount = 0;
    subPeak = 0.0f;
    st = State::waiting;
    armed = false;   // until 0.5 s of the background is measured and it has been quiet
    quietMs = aboveMs = 0.0;
    noise = -120.0f;
    levels.clear();
    now.assign ((size_t) points, floorDb);
    mean.assign ((size_t) points, floorDb);
    top.assign ((size_t) points, floorDb);
    powerSum.assign ((size_t) points, 0.0);
    measured = 0;
    noteStart = noteEnd = 0;
    noteSamples.clear();
    hz = 0.0f;
    ++changes;

    binAt.assign ((size_t) points, 0.0);
    binLo.assign ((size_t) points, 0);
    binHi.assign ((size_t) points, 0);
    const double perBin = rate / (2 * fftSize), ratio = (double) highHz / lowHz;
    for (int p = 0; p < points; ++p)
    {
        binAt[(size_t) p] = pointHz (p, points) / perBin;
        binLo[(size_t) p] = std::max (1, (int) std::floor (lowHz * std::pow (ratio, (double) p / points) / perBin));
        binHi[(size_t) p] = std::min (fftSize, (int) std::ceil (lowHz * std::pow (ratio, (double) (p + 1) / points) / perBin));
    }
}

float NoteSpectrum::startLevelDb() const { return std::max (minStartDb, noise + overNoiseDb); }

double NoteSpectrum::noteSeconds() const
{
    if (st == State::waiting)
        return 0.0;
    return (double) std::max<std::int64_t> (0, (st == State::live ? written : noteEnd) - noteStart) / rate;
}

void NoteSpectrum::feed (const float* x, int count)
{
    if (now.empty())
        reset (rate, 600);
    const auto keepNote = (size_t) (rate * 1.0);
    for (int i = 0; i < count; ++i)
    {
        const float s = x[i];
        history[(size_t) (written % fftSize)] = s;
        ++written;
        if (st == State::live && noteSamples.size() < keepNote)
        {
            noteSamples.push_back (s);
            if (noteSamples.size() == (size_t) (rate * 0.4))
                readPitch();   // the pitch shown while it still sounds
        }
        subSquares += (double) s * s;
        subPeak = std::max (subPeak, std::abs (s));
        hopSquares += (double) s * s;

        if (++subFill >= sub)
        {
            subEnergy[(size_t) (subCount++ % 4)] = subSquares / sub;
            subSquares = 0.0;
            subFill = 0;
            const float db = dbOf (std::sqrt ((subEnergy[0] + subEnergy[1] + subEnergy[2] + subEnergy[3]) / 4.0));   // the last 10 ms
            const float peakDb = dbOf (subPeak);   // this 2.5 ms: a start needs four in a row over the start level
            subPeak = 0.0f;
            const bool noiseKnown = (int) levels.size() >= noiseKnownAfter;
            const float start = startLevelDb(), quiet = start - quietUnderDb;
            quietMs = db < quiet ? quietMs + subMs : 0.0;
            if (st == State::live)
            {
                if (quietMs >= quietNeedMs)
                {
                    st = State::holding;
                    armed = true;
                    noteEnd = written - (std::int64_t) (rate * quietMs / 1000.0);
                    readPitch();
                    ++changes;
                }
            }
            else
            {
                if (quietMs >= quietNeedMs && noiseKnown)
                    armed = true;
                aboveMs = peakDb >= start ? aboveMs + subMs : 0.0;
                if (armed && aboveMs >= aboveNeedMs)
                {
                    st = State::live;
                    armed = false;
                    quietMs = aboveMs = 0.0;
                    std::fill (mean.begin(), mean.end(), floorDb);
                    std::fill (top.begin(), top.end(), floorDb);
                    std::fill (powerSum.begin(), powerSum.end(), 0.0);
                    measured = 0;
                    noteStart = written - (std::int64_t) (rate * aboveNeedMs / 1000.0);
                    noteSamples.clear();   // the note's samples from its start (still in the history)
                    for (std::int64_t k = noteStart; k < written; ++k)
                        noteSamples.push_back (history[(size_t) (k % fftSize)]);
                    hz = 0.0f;
                    ++changes;
                }
            }
        }
        if (++hopFill >= hop)
        {
            {   // the background noise: the quietest tenth of the last 6 s (a note longer than that raises it: it ends)
                levels.push_back (dbOf (std::sqrt (hopSquares / hopFill)));
                while ((int) levels.size() > noiseLevels)
                    levels.pop_front();
                if ((int) levels.size() >= noiseKnownAfter || levels.size() % 10 == 0)
                {
                    sorted.assign (levels.begin(), levels.end());
                    const auto k = sorted.begin() + (std::ptrdiff_t) (sorted.size() / 10);
                    std::nth_element (sorted.begin(), k, sorted.end());
                    noise = *k;
                }
            }
            hopFill = 0;
            hopSquares = 0.0;
            if (st != State::holding && ++hops % 2 == 0)   // every 20 ms (waiting: only `now`, shown dimmed)
                measure();
        }
    }
}

void NoteSpectrum::measure()
{
    for (int k = 0; k < fftSize; ++k)
        fftIn[(size_t) k] = history[(size_t) ((written + k) % fftSize)];   // oldest first
    // zero-padded to twice the length: the spectrum read every 2.9 Hz (48 kHz), so a low partial's top is placed well
    const auto power = samplecore::pitch::powerSpectrum (fftIn.data(), fftSize, 2 * fftSize);
    const double ref = 20.0 * std::log10 (fftSize / 4.0);   // a full-scale sine under the Hann window peaks at (N / 4)^2
    const bool note = st == State::live;
    measured += note;
    for (size_t p = 0; p < now.size(); ++p)
    {
        double v = 0.0;
        if (binHi[p] - binLo[p] >= 2)   // a point wider than a bin (high up): the loudest of its bins
            for (int b = binLo[p]; b <= binHi[p] && b < (int) power.size(); ++b)
                v = std::max (v, power[(size_t) b]);
        else                            // narrower (low down): read between the bins
        {
            const double at = binAt[p];
            const int b = std::clamp ((int) at, 0, (int) power.size() - 2);
            const double t = at - b;
            v = power[(size_t) b] * (1.0 - t) + power[(size_t) b + 1] * t;
        }
        const float db = std::max (floorDb, (float) (10.0 * std::log10 (std::max (v, 1e-30)) - ref));
        now[p] = db;
        if (! note)
            continue;
        top[p] = std::max (top[p], db);
        powerSum[p] += v;
        mean[p] = std::max (floorDb, (float) (10.0 * std::log10 (std::max (powerSum[p] / measured, 1e-30)) - ref));
    }
    ++changes;
}

void NoteSpectrum::readPitch()
{
    const int n = (int) noteSamples.size();
    if (n < (int) (rate * 0.1))
        return;
    const double note = samplecore::pitch::medianNoteOrShort (noteSamples.data(), 0, n, rate, 28.0, 2000.0);
    if (note > 0.0)
        hz = (float) samplecore::pitch::midiToHz (note);
    ++changes;
}
} // namespace sc
