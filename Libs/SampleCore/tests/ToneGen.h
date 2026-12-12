// Generated test notes with known answers: plucked-string-like tones (harmonics 1..12, the higher ones dying faster),
// with a tuning offset, a vibrato, a bend (a fall or a slide), a pure sine (a harmonic), an inharmonic clang (no
// pitch to read), or a weak fundamental under a strong 2nd harmonic (reads an octave up unless folded).

#pragma once

#include <SampleCore/Audio.h>
#include <cmath>
#include <cstdint>

namespace sctest
{
enum class Kind { pluck, weakFundamental, sine, inharmonic };

struct Tone
{
    double start = 0.0, dur = 0.3, midi = 40.0, cents = 0.0;
    Kind kind = Kind::pluck;
    double vibratoCents = 0.0, vibratoHz = 0.0;   // depth (half the swing) from 0.1 s in
    double bendAt = -1.0, bendSemitones = 0.0;    // a 60 ms glide starting at bendAt (seconds into the note)
};

inline void render (samplecore::Audio& a, const Tone& t)
{
    const double rate = a.rate;
    const int s0 = (int) std::lround (t.start * rate), n = (int) std::lround (t.dur * rate);
    const double tau = t.kind == Kind::sine ? 2.0 : t.dur >= 0.6 ? 0.9 : 0.25;
    static const double clang[] { 1.0, 1.37, 2.21, 2.93, 3.71, 4.53, 5.19 };
    double phase = 0.0;
    for (int i = 0; i < n && s0 + i < a.frames(); ++i)
    {
        const double tt = i / rate;
        double semis = t.midi + t.cents / 100.0;
        if (t.vibratoCents > 0.0 && tt > 0.1)
            semis += t.vibratoCents / 100.0 * std::sin (2.0 * M_PI * t.vibratoHz * (tt - 0.1));
        if (t.bendAt >= 0.0 && tt > t.bendAt)
            semis += t.bendSemitones * std::min (1.0, (tt - t.bendAt) / 0.06);
        phase += 2.0 * M_PI * 440.0 * std::exp2 ((semis - 69.0) / 12.0) / rate;
        const double env = std::min (1.0, tt / 0.003) * std::exp (-tt / tau) * std::min (1.0, (t.dur - tt) / 0.02);
        double v = 0.0;
        switch (t.kind)
        {
            case Kind::pluck:
                for (int k = 1; k <= 12; ++k)
                    v += std::sin (k * phase) / k * std::exp (-tt * k * 0.4);
                break;
            case Kind::weakFundamental:
                v = 0.08 * std::sin (phase) + std::sin (2 * phase) + 0.5 * std::sin (3 * phase) + 0.3 * std::sin (4 * phase)
                  + 0.2 * std::sin (5 * phase);
                break;
            case Kind::sine:
                v = 1.2 * std::sin (phase);
                break;
            case Kind::inharmonic:
                for (size_t k = 0; k < std::size (clang); ++k)
                    v += 0.45 * std::sin (clang[k] * phase + 0.7 * (double) k);
                break;
        }
        a.channels[0][(size_t) (s0 + i)] += (float) (0.4 * env * v);
        if (a.numChannels() > 1)
            a.channels[1][(size_t) (s0 + i)] += (float) (0.36 * env * v);
    }
}

// A silent stereo file (a -100 dB noise floor) of `seconds` at `rate`.
inline samplecore::Audio silence (double seconds, double rate = 48000.0, int channels = 2)
{
    samplecore::Audio a;
    a.rate = rate;
    a.bits = 24;
    a.channels.assign ((size_t) channels, std::vector<float> ((size_t) (seconds * rate), 0.0f));
    uint32_t seed = 12345;
    for (auto& c : a.channels)
        for (auto& v : c)
        {
            seed = seed * 1664525u + 1013904223u;
            v = 1.0e-5f * ((float) (seed >> 8) / 8388608.0f - 1.0f);
        }
    return a;
}
} // namespace sctest
