// Mug Synth's stereo output section as per-sample building blocks (EffectsCore 1.5.0, 2026-12-09), so a synth can
// put them in its own order and couple them (Mug Synth: Width also scales the hall's own mid / side; the chorus
// split only in its Low Mono voice mode; the reverb skipped while its mix is 0). Header-only, plain C++.
// EffectsCore's Stereo Width, Vintage Chorus, Ping-Pong Delay and Hall Reverb effects are built on them.
//
//   widen          mid / side: the side scaled (0 = mono, 1 = as it is, 2 = twice as wide)
//   ReadLine       a circular delay line read a fractional number of frames back (linear interpolation)
//   Diffuser       a Schroeder all-pass, to smear a reverb's input into a burst of echoes
//   ChorusSweep    a two-mode chorus: a 4.5 ms delay swept by a triangle LFO, the right side's sweep inverted;
//                  optionally only above 250 Hz (Crossover24), the lows passing dry
//   PingPong       two delay lines feeding each other (repeats bounce L, R, L ...), a one-pole low-pass in the loop,
//                  the time gliding to where it is set
//   HallNetwork    an 8-line feedback delay network: prime lengths of 40-90 ms, Hadamard mixing, a per-line gain for
//                  the decay time (RT60), a 6 kHz low-pass in each loop, two lines wandering slowly in length; the
//                  input mono, 20 ms pre-delayed and diffused; left = the even lines, right = the odd ones
//
// They reproduce Mug Synth 1.1's output section bit for bit (checked on every factory preset's render): a change here
// changes Mug's presets, so formulas, constants and the order of operations stay as they are unless the owner decides
// otherwise. Mind floating-point contraction: an extra multiply in an expression can change the last bits.
#pragma once

#include "Filters.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <vector>

namespace fx::stereo
{
// The side (half the difference) scaled by `width`, the mid (half the sum) kept
inline void widen (float& l, float& r, float width)
{
    const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * width;
    l = mid + side;
    r = mid - side;
}

// Reads `delay` frames back from the frame written last (linear interpolation, delay >= 1), then writes the next
struct ReadLine
{
    std::vector<float> data;
    int at = 0;

    void size (int frames) { data.assign ((size_t) std::max (1, frames), 0.0f); at = 0; }
    void clear() { std::fill (data.begin(), data.end(), 0.0f); }
    float read (float delay) const
    {
        const int n = (int) data.size();
        float pos = (float) at - delay;
        while (pos < 0) pos += (float) n;
        const int i0 = (int) pos % n, i1 = (i0 + 1) % n;
        const float frac = pos - std::floor (pos);
        return data[(size_t) i0] + (data[(size_t) i1] - data[(size_t) i0]) * frac;
    }
    void write (float x)
    {
        data[(size_t) at] = x;
        if (++at >= (int) data.size()) at = 0;
    }
};

// Schroeder all-pass: every frequency at the same level, the timing smeared
struct Diffuser
{
    std::vector<float> data;
    int at = 0;

    void size (int frames) { data.assign ((size_t) std::max (1, frames), 0.0f); at = 0; }
    void clear() { std::fill (data.begin(), data.end(), 0.0f); }
    float process (float x, float g)
    {
        const float delayed = data[(size_t) at], y = delayed - g * x;
        data[(size_t) at] = x + g * y;
        if (++at >= (int) data.size()) at = 0;
        return y;
    }
};

// Two-mode chorus. Mode I: 0.51 Hz, +-1.6 ms; mode II: 0.83 Hz, +-2.4 ms; dry and wet at 3/4 each.
struct ChorusSweep
{
    double rate = 48000.0;
    ReadLine lines[2];
    filters::Crossover24 splits[2];
    float phase = 0.0f, hz = 0.51f, depth = 0.0f, base = 0.0f;

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        for (auto& l : lines) l.size ((int) (sampleRate * 0.03) + 4);
        for (auto& s : splits) s.reset();
        phase = 0.0f;
        setMode (false);
    }
    void clear() { for (auto& l : lines) l.clear(); for (auto& s : splits) s.reset(); }   // the sweep keeps its place
    void restartSweep() { phase = 0.0f; }
    void setMode (bool second)
    {
        hz = second ? 0.83f : 0.51f;
        depth = (float) rate * (second ? 0.0024f : 0.0016f);
        base = (float) rate * 0.0045f;
    }
    // splitG: filters::HighPass12::coefficient (250 Hz); used only when lowsDry
    void process (float& l, float& r, bool lowsDry, float splitG)
    {
        phase += hz / (float) rate;
        if (phase >= 1.0f) phase -= 1.0f;
        const float tri = 1.0f - 4.0f * std::abs (phase - 0.5f);
        float lowL = 0, lowR = 0;
        if (lowsDry)
        {
            float hiL, hiR;
            splits[0].process (l, splitG, lowL, hiL);
            splits[1].process (r, splitG, lowR, hiR);
            l = hiL;
            r = hiR;
        }
        lines[0].write (l);
        lines[1].write (r);
        const float wetL = lines[0].read (base + depth * tri);
        const float wetR = lines[1].read (base - depth * tri);
        l = lowL + 0.75f * (l + wetL);
        r = lowR + 0.75f * (r + wetR);
    }
};

// Ping-pong delay: the input (mono) enters the left line only, each line feeds the other through a one-pole low-pass
struct PingPong
{
    ReadLine lines[2];
    float dampL = 0, dampR = 0, delay = 0;   // delay: frames, gliding

    void prepare (double sampleRate) { for (auto& l : lines) l.size ((int) (sampleRate * 1.1) + 4); dampL = dampR = 0; }
    void clear() { for (auto& l : lines) l.clear(); dampL = dampR = 0; }   // the time keeps its place
    void jumpTo (float frames) { delay = frames; }

    // One frame: the time glides towards `target` (frames); the echoes are added to l and r
    void process (float& l, float& r, float target, float feedback, float mix)
    {
        delay += (target - delay) * 0.0005f;
        const float echoL = lines[0].read (delay), echoR = lines[1].read (delay);
        dampL += (echoL - dampL) * 0.45f;
        dampR += (echoR - dampR) * 0.45f;
        lines[0].write (0.5f * (l + r) + dampR * feedback);
        lines[1].write (dampL * feedback);
        l += echoL * mix;
        r += echoR * mix;
    }
    // One frame while off: the time still glides, silence goes in (so turning it on starts clean)
    void idle (float target)
    {
        delay += (target - delay) * 0.0005f;
        lines[0].write (0.0f);
        lines[1].write (0.0f);
    }
};

// Hall: an 8-line feedback delay network. process() gives the wet signal only.
class HallNetwork
{
public:
    static constexpr int count = 8;

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        const double scale = sampleRate / 48000.0;
        static constexpr int lineLength[count] { 1931, 2213, 2591, 2887, 3229, 3557, 3923, 4297 };   // prime, 40-90 ms
        static constexpr int diffuserLength[4] { 241, 349, 557, 821 };
        for (int i = 0; i < count; ++i)
        {
            length[i] = (float) std::round (lineLength[i] * scale);
            lines[i].size ((int) length[i] + wander + 8);
        }
        for (int i = 0; i < 4; ++i) diffusers[i].size ((int) std::round (diffuserLength[i] * scale));
        pre.size ((int) (0.02 * sampleRate) + 4);
        damp = 1.0f - std::exp (-2.0f * filters::piF * 6000.0f / (float) sampleRate);
        clear();
    }

    void clear()
    {
        for (auto& l : lines) l.clear();
        for (auto& d : diffusers) d.clear();
        pre.clear();
        std::fill (std::begin (lowpass), std::end (lowpass), 0.0f);
        wanderPhase[0] = 0.0f;
        wanderPhase[1] = 0.37f;
    }

    // The gain per pass that makes the tail fall 60 dB in rt60 seconds (once per block is enough)
    void setTime (float rt60)
    {
        for (int i = 0; i < count; ++i)
            gain[i] = std::pow (10.0f, -3.0f * length[i] / (std::max (0.1f, rt60) * (float) rate));
    }

    void process (float inL, float inR, float& outL, float& outR)
    {
        pre.write (0.5f * (inL + inR));
        float x = pre.read ((float) (0.02 * rate));
        for (auto& d : diffusers) x = d.process (x, 0.62f);

        for (int k = 0; k < 2; ++k)
        {
            wanderPhase[k] += (k == 0 ? 0.53f : 0.71f) / (float) rate;
            if (wanderPhase[k] >= 1.0f) wanderPhase[k] -= 1.0f;
        }
        constexpr float twoPiF = 6.28318530717958647692f;
        float out[count];
        for (int i = 0; i < count; ++i)
        {
            float d = length[i];
            if (i == 1) d += (float) wander * 0.5f * (1.0f + std::sin (twoPiF * wanderPhase[0]));
            if (i == 6) d += (float) wander * 0.5f * (1.0f + std::sin (twoPiF * wanderPhase[1]));
            out[i] = lines[i].read (d);
        }
        outL = 1.6f * (out[0] - out[2] + out[4] - out[6]);
        outR = 1.6f * (out[1] - out[3] + out[5] - out[7]);

        float h[count];   // fast Walsh-Hadamard transform, scaled by 1 / sqrt (8): no energy gained or lost
        std::copy (std::begin (out), std::end (out), h);
        for (int span = 1; span < count; span *= 2)
            for (int i = 0; i < count; i += 2 * span)
                for (int j = i; j < i + span; ++j)
                {
                    const float a = h[j], c = h[j + span];
                    h[j] = a + c;
                    h[j + span] = a - c;
                }
        static constexpr float sign[count] { 1, -1, 1, 1, -1, 1, -1, -1 };
        for (int i = 0; i < count; ++i)
        {
            const float back = h[i] * 0.35355339f;
            lowpass[i] += (back - lowpass[i]) * damp;   // the highs die sooner
            lines[i].write (lowpass[i] * gain[i] + x * sign[i] * 0.35f);
        }
    }

private:
    static constexpr int wander = 12;   // frames of slow length wander on two lines
    double rate = 48000.0;
    ReadLine lines[count], pre;
    Diffuser diffusers[4];
    float length[count] {}, gain[count] {}, lowpass[count] {}, wanderPhase[2] {}, damp = 0.5f;
};

} // namespace fx::stereo
