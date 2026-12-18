// Low-level sound generators. Header-only, no JUCE.
//
//   Oscillator    band-limited (PolyBLEP) saw / square / pulses + triangle
//   Lfo           stateless-per-read LFO so one LFO can be read at two phase offsets (L / R)
//   Noise         pink-ish noise
//   Contour       the filter / loudness contour: attack, decay, sustain, release in straight lines (1.3.0)
//
// The filters and random sources live in the shared library EffectsCore (DEV/Libs/EffectsCore,
// include/EffectsCore/Filters.h, namespace fx::filters; 1.2.0) since Mug Synth 1.1.1:
//   Ladder24          the "24 dB" ladder              VintageLadder24  "24 dB Vintage" (2x, imperfections)
//   SynthLowPass12    the "12 dB" filter              HighPass12       HI-PASS and the Low Mono split
//   Crossover24       the chorus split (StereoFX)     Xorshift32 / SlowDrift   random source, analog drift
// Until 1.1.0 Mug had its own copies here (LadderFilter, VintageLadder, SvfLowPass, HighPass, Random32,
// Drift, HalfBand, Upsampler2x, Downsampler2x); the library's are the same code, bit for bit (checked:
// every factory preset's render identical).

#pragma once

#include "Parameters.h"
#include <EffectsCore/Filters.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mug
{
namespace filters = fx::filters;

inline constexpr float twoPi = 6.283185307179586f;


// Deterministic hash -> -1..1. Used for sample & hold so both sides can agree when linked.
inline float hashToBipolar (uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return (float) (x & 0xFFFFFF) / (float) 0x7FFFFF - 1.0f;
}

// PolyBLEP: smooths the hard jump in a saw/square so it doesn't alias (fold back as
// inharmonic whistles). t = phase 0..1, dt = phase increment per sample.
inline float polyBlep (float t, float dt)
{
    if (t < dt)        { t /= dt;                return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt;    return t * t + t + t + 1.0f; }
    return 0.0f;
}

// PolyBLAMP: smooths a sudden change of slope (a corner) the way polyBlep smooths a jump. Same t / dt as polyBlep;
// scaled by the change of slope per sample at the corner (1.4.11, the reshaping waves of MORPH).
inline float polyBlamp (float t, float dt)
{
    if (t < dt)        { t = t / dt - 1.0f;          return -(1.0f / 3.0f) * t * t * t; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt + 1.0f; return  (1.0f / 3.0f) * t * t * t; }
    return 0.0f;
}

struct Oscillator
{
    double phase = 0.0;   // 0..1

    // pwShift (PWM, 0.11.0): moves the pulse waves' width away from their nominal width (square 50 %,
    // Pulse: pulseWidth, 0.24.0; before that fixed Wide 30 % / Narrow 10 %).
    // At 0 the output is exactly what it was before PWM existed.
    // phaseOffset (stacks, 0.12.0): reads the waveform this far (0..1) ahead of the running phase,
    // so a stack's mini-oscillators can sit at fixed offsets. 0 = exactly the plain oscillator.
    // morph (MORPH, 1.4.11): -1 = off, the waves exactly as before; 0..1 reshapes the wave toward the next one:
    //   Triangle -> Saw     the triangle's low corner slides to the start of the cycle (a ramp at 1)
    //   Saw -> Square       a second saw half a cycle later is taken away (saw - saw' = square at 1)
    //   Square -> Triangle  the edges lean into ramps (a trapezoid; a triangle at 1)
    // Corners are smoothed with PolyBLAMP, jumps with PolyBLEP. Pulse has PW instead and ignores it.
    float process (Wave wave, double hz, double sampleRate, float pwShift = 0.0f, double phaseOffset = 0.0,
                   float pulseWidth = 0.3f, float morph = -1.0f)
    {
        const double inc = std::clamp (hz / sampleRate, 0.0, 0.5);
        double readPhase = phase + phaseOffset;
        if (readPhase >= 1.0) readPhase -= 1.0;
        const auto t  = (float) readPhase;
        const auto dt = (float) inc;
        float out = 0.0f;

        if (morph >= 0.0f && wave != Wave::pulse)
        {
            out = morphed (wave, t, dt, std::min (morph, 1.0f), pwShift);
            phase += inc;
            if (phase >= 1.0) phase -= 1.0;
            return out;
        }

        switch (wave)
        {
            case Wave::triangle:
                // Harmonics fall off fast (1/n^2), so a plain triangle aliases very little.
                out = 4.0f * std::abs (t - 0.5f) - 1.0f;
                break;

            case Wave::saw:
                out = 2.0f * t - 1.0f - polyBlep (t, dt);
                break;

            case Wave::square:
            case Wave::pulse:
            {
                float pw = wave == Wave::square ? 0.5f : pulseWidth;
                if (pwShift != 0.0f)
                    pw = std::clamp (pw + pwShift, 0.05f, 0.95f);
                out = t < pw ? 1.0f : -1.0f;
                out += polyBlep (t, dt);                         // rising edge at 0
                float t2 = t + 1.0f - pw;                        // falling edge at pw
                if (t2 >= 1.0f) t2 -= 1.0f;
                out -= polyBlep (t2, dt);
                out -= 2.0f * pw - 1.0f;                         // remove DC offset of a non-square pulse
                break;
            }
        }

        phase += inc;
        if (phase >= 1.0) phase -= 1.0;
        return out;
    }

    // polyBlamp is the residual of a slope change of 2 per sample (as polyBlep is of a jump of 2), so a change of
    // k per sample takes k / 2. Measured (scratchpad, energy between the harmonics): at 1.2 kHz the morphed
    // triangle aliases at -60 dB with it, -47 dB without (the plain triangle: -47 dB); 0.25 or 1.0 are worse.
    static constexpr float blampScale = 0.5f;

private:
    static float wrapped (float x) { return x < 0.0f ? x + 1.0f : (x >= 1.0f ? x - 1.0f : x); }

    static float saw (float t, float dt) { return 2.0f * t - 1.0f - polyBlep (t, dt); }

    static float morphed (Wave wave, float t, float dt, float m, float pwShift)
    {
        switch (wave)
        {
            case Wave::triangle:
            {
                // Falls from +1 to -1 over [0, c), rises back over [c, 1). c = 0.5: the triangle; c -> 0: the saw.
                const float c = 0.5f * (1.0f - m);
                if (c < dt) return saw (t, dt);
                const float down = 2.0f / c, up = 2.0f / (1.0f - c);
                float out = t < c ? 1.0f - down * t : -1.0f + up * (t - c);
                const float k = blampScale * (down + up) * dt;           // change of slope per sample
                out += k * polyBlamp (wrapped (t - c), dt);              // low corner: the slope turns up
                out -= k * polyBlamp (t, dt);                            // high corner at 0: turns down
                return out;
            }

            case Wave::saw:
            {
                float t2 = t + 0.5f;
                if (t2 >= 1.0f) t2 -= 1.0f;
                return saw (t, dt) - m * saw (t2, dt);
            }

            case Wave::square:
            case Wave::pulse:
            {
                float pw = 0.5f;
                if (pwShift != 0.0f) pw = std::clamp (pw + pwShift, 0.05f, 0.95f);
                // Each edge becomes a ramp r wide, centred on it; r = the narrower half-cycle at 1 (a triangle).
                const float r = m * std::min (pw, 1.0f - pw);
                float out;
                if (r < dt)
                {
                    out = t < pw ? 1.0f : -1.0f;
                    out += polyBlep (t, dt);
                    out -= polyBlep (wrapped (t + 1.0f - pw), dt);
                }
                else
                {
                    const float h = 0.5f * r, slope = 2.0f / r;
                    if      (t < h)          out = slope * t;
                    else if (t < pw - h)     out = 1.0f;
                    else if (t < pw + h)     out = 1.0f - slope * (t - (pw - h));
                    else if (t < 1.0f - h)   out = -1.0f;
                    else                     out = -1.0f + slope * (t - (1.0f - h));
                    const float k = blampScale * slope * dt;
                    out -= k * polyBlamp (wrapped (t - h), dt);           // top of the rise
                    out -= k * polyBlamp (wrapped (t - (pw - h)), dt);    // start of the fall
                    out += k * polyBlamp (wrapped (t - (pw + h)), dt);    // bottom of the fall
                    out += k * polyBlamp (wrapped (t - (1.0f - h)), dt);  // start of the rise
                }
                return out - (2.0f * pw - 1.0f);
            }
        }
        return 0.0f;
    }
};

// One LFO per voice; read at two phase offsets to drive the left and right chains.
struct Lfo
{
    double phase = 0.0;     // keeps counting up; whole part = cycle number

    void reset() { phase = 0.0; }
    void advance (double rateHz, double sampleRate) { phase += rateHz / sampleRate; }

    // offset: fraction of a cycle (0.25 = 90 degrees). seed: makes S&H differ per side.
    float read (LfoShape shape, float offset, uint32_t seed) const
    {
        const double p = phase + (double) offset;
        const double cycle = std::floor (p);
        const auto t = (float) (p - cycle);

        switch (shape)
        {
            case LfoShape::triangle:   return 1.0f - 4.0f * std::abs (t - 0.5f);
            case LfoShape::sine:       return std::sin (twoPi * t);
            case LfoShape::square:     return t < 0.5f ? 1.0f : -1.0f;
            case LfoShape::saw:        return 1.0f - 2.0f * t;
            case LfoShape::sampleHold: return hashToBipolar ((uint32_t) (int64_t) cycle * 2654435761u + seed);
        }
        return 0.0f;
    }
};

// White noise through Paul Kellet's cheap pink filter: darker and more "analog" than white.
struct Noise
{
    filters::Xorshift32 rng;
    float b0 = 0, b1 = 0, b2 = 0;

    explicit Noise (uint32_t seed = 3) : rng (seed) {}

    float process()
    {
        const float white = rng.bipolar();
        b0 = 0.99765f * b0 + white * 0.0990460f;
        b1 = 0.96300f * b1 + white * 0.2965164f;
        b2 = 0.57000f * b2 + white * 1.0526913f;
        return (b0 + b1 + b2 + white * 0.1848f) * 0.25f;
    }
};

// A contour (envelope), one value per sample: rises to 1 in the attack time, falls to the sustain level in the decay
// time, holds there while the key is down, then falls to 0 in the release time (from wherever it is then). Each
// stage is a straight line. A new start() rises from the current value, so a re-trigger never jumps (MONO).
// Times can change while it runs: they take effect from the next sample (a held note follows the knobs); a release
// already under way keeps its own speed.
class Contour
{
public:
    void setSampleRate (double rate) { sampleRate = rate; refresh(); }

    void setTimes (const ContourTimes& t)
    {
        times = t;
        refresh();
    }

    void start()
    {
        stage = Stage::rise;
        if (riseStep <= 0.0f) { value = 1.0f; stage = Stage::fall; }
    }

    void release()
    {
        if (stage == Stage::idle)
            return;
        const double samples = (double) times.release * sampleRate;
        if (samples < 1.0) { stop(); return; }
        releaseStep = value / (float) samples;
        stage = Stage::fade;
    }

    void stop() { value = 0.0f; stage = Stage::idle; }

    bool isActive() const { return stage != Stage::idle; }

    float next()
    {
        switch (stage)
        {
            case Stage::idle:
                return 0.0f;
            case Stage::rise:
                value += riseStep;
                if (value >= 1.0f) { value = 1.0f; stage = Stage::fall; }
                return value;
            case Stage::fall:
                value -= fallStep;
                if (value <= times.sustain) { value = times.sustain; stage = Stage::hold; }
                return value;
            case Stage::hold:
                value = times.sustain;
                return value;
            case Stage::fade:
                value -= releaseStep;
                if (value <= 0.0f) stop();
                return value;
        }
        return value;
    }

private:
    enum class Stage { idle, rise, fall, hold, fade };

    void refresh()
    {
        const double attackSamples = (double) times.attack * sampleRate;
        const double decaySamples = (double) times.decay * sampleRate;
        riseStep = attackSamples >= 1.0 ? (float) (1.0 / attackSamples) : 0.0f;
        fallStep = decaySamples >= 1.0 ? (float) ((1.0 - (double) times.sustain) / decaySamples) : 1.0f;
    }

    ContourTimes times;
    double sampleRate = 44100.0;
    Stage stage = Stage::idle;
    float value = 0.0f, riseStep = 0.0f, fallStep = 1.0f, releaseStep = 0.0f;
};

} // namespace mug
