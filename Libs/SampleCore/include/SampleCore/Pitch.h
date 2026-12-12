// Fundamental-frequency estimates (YIN, de Cheveigne & Kawahara 2002), adapted from Jung's Source/Engine/PitchDetect.h.
//
// How YIN works, in short: a periodic signal looks like itself shifted by one period. For every candidate shift
// ("lag") it sums the squared difference between the window and its shifted copy; that difference dips to ~0 at the
// period. The dips are normalised (so short lags don't win by default), the first dip under a threshold is taken,
// and a parabola through it gives a fractional lag. Pitch = rate / lag; clarity = 1 - the dip's depth.
//
// The difference here is computed with an FFT (the squared difference expands into two energies and a correlation,
// and a correlation is a product of spectra). Same result as Jung's direct double loop, ~100x faster on bass
// windows, which matters for a 10 ms track over a 150 s file. No JUCE dependency.

#pragma once

#include <vector>

namespace samplecore::pitch
{
struct Estimate
{
    double hz = 0.0;        // 0 = no estimate
    double clarity = 0.0;   // 1 - YIN's dip: 1 = perfectly periodic
};

// Pitch of x[0 .. length) at `rate`, between minHz and maxHz. The window must hold two periods of minHz.
// subOctaveCheck: if the dip at twice the lag is much deeper than the chosen one, take it (a weak fundamental under
// a strong 2nd harmonic reads an octave up otherwise).
Estimate yin (const float* x, int length, double rate, double minHz, double maxHz, bool subOctaveCheck = false);

double hzToMidi (double hz);
double midiToHz (double note);

// The median pitch (fractional MIDI note) of the clearly pitched (> 0.85) 100 ms windows (50 ms apart) of x[from, to),
// or 0 if fewer than 3 are clear. Of an even number of readings, the upper middle one (never a mean: always a pitch
// some window read). Equal to Jung's medianNote (PitchDetect.h, direct YIN) to ~1e-14 (1.2.0).
double medianNote (const float* x, int from, int to, double rate, double minHz, double maxHz);

// medianNote from 80 ms in; else, for a ~0.3 s note that fades first, 60 ms windows (20 ms apart, clarity > 0.8)
// from 30 ms in, up to 0.6 s, with a 35 Hz floor so the lag fits the window. 0 = no clear pitch.
// (Jung's medianNoteOrShort.)
double medianNoteOrShort (const float* x, int from, int to, double rate, double minHz, double maxHz);

// The usual median (the mean of the two middle values of an even number); 0 for none. For pitch tracks and swings,
// not for medianNote / medianNoteOrShort.
double median (std::vector<double> values);

// |FFT|^2 of x[0, length) under a Hann window, zero-padded to fftSize (a power of 2); bins 0 .. fftSize / 2.
std::vector<double> powerSpectrum (const float* x, int length, int fftSize);
} // namespace samplecore::pitch
