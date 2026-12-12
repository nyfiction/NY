// Measuring a sound's tone: how its energy spreads over the spectrum, in third-octave bands, and its loudness.
//
// Bands: 28 third-octaves, centres 1000 * 2^((k - 17) / 3) Hz (k = 0: 19.7 Hz ... k = 17: 1 kHz ... k = 27: 10 kHz), each
// from centre / 2^(1/6) to centre * 2^(1/6). A band's level is relative to the whole sound (20 Hz - 20 kHz), in dB, so a
// profile says the sound's SHAPE, whatever its level. Spectrum: Welch's method (Hann windows of 16384 samples at 48 kHz,
// scaled to the rate, half overlapping), so silence between notes changes nothing.
//
// Regions (Targets.h) are groups of bands: sub, bass, mud, low mid, presence, twang, top.

#pragma once

#include <array>
#include <vector>

namespace tonecore
{
inline constexpr int numBands = 28;
double bandCentre (int k);
int bandNearest (double hz);   // the band whose centre is nearest (log scale)

struct NoteClarity
{
    int root = -1;          // MIDI
    double clarityDb = 0.0; // harmonics 2..6 against the fundamental: + = the harmonics carry the pitch
};

struct Profile
{
    double rate = 0.0;
    std::array<double, numBands> bandDb {};   // relative to the whole sound; -120 = nothing there
    double centroidHz = 0.0;
    double rmsDb = -120.0;                    // of the whole buffer (dBFS)
    double loudnessLufs = -120.0;             // BS.1770 (K-weighted, gated)
    std::vector<NoteClarity> notes;           // when notes were given
    double clarityDb = 0.0;                   // their median (0 when none)
    bool hasClarity = false;

    // A region's level (the bands whose centre is in [lowHz, highHz)), relative to the whole sound, dB.
    double regionDb (double lowHz, double highHz) const;
    bool empty() const { return rmsDb <= -119.0; }
};

// The profile of `channels` (one or two, equal length) at `rate`. Notes (root MIDI, start frame, end frame) are optional:
// with them, each note's pitch clarity is measured too.
struct NoteSpan { int root = -1; int start = 0, end = 0; };
Profile measure (const std::vector<std::vector<float>>& channels, double rate, const std::vector<NoteSpan>& notes = {});

// BS.1770-4 integrated loudness (K-weighting, 400 ms blocks, absolute -70 / relative -10 LU gates), LUFS.
double loudness (const std::vector<std::vector<float>>& channels, double rate);

// The profile after a change of response: each band's level + deltaDb[k], made relative to the new whole again.
Profile reshape (const Profile&, const std::array<double, numBands>& deltaDb);
} // namespace tonecore
