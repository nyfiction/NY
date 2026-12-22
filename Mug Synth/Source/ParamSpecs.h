// Every parameter of Mug Synth, described once and without any framework (1.2.0, the move off JUCE): id, name,
// kind, range, default, choices and how the value reads as text. Both plug-in shells build their parameters from
// this list, in this order:
//   - the JUCE build (Parameters.h, createParameterLayout)
//   - the makeasound build (Source/MS)
// The order is the parameters' order everywhere (host lists, the panel check). Never rename or remove an id
// (saved songs use them); append new parameters at the end.
//
// A range is [min, max], snapped to `interval` when it is above 0. Its travel is shaped by a skew: `centre` (when
// set) is the value at the middle of the travel; or `skew` directly (with `symmetric`, from the middle out).

#pragma once

#include "Parameters.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace mug
{
struct ParamSpec
{
    enum class Kind { real, choice, toggle };

    const char* id;
    std::string name;
    Kind kind = Kind::real;
    float min = 0.0f, max = 1.0f, interval = 0.0f;
    std::optional<float> centre;      // the value halfway along the travel
    float skew = 1.0f;                // used when there is no centre
    bool symmetric = false;
    float def = 0.0f;                 // a choice's: its index; a toggle's: 0 or 1
    std::vector<std::string> choices;
    std::function<std::string (float)> text;   // real values only; empty = the number as it is
};

namespace spectext
{
    inline long nearest (float v) { return std::lround (v); }
    inline std::string fixed (float v, int decimals)
    {
        char buf[48];
        std::snprintf (buf, sizeof (buf), "%.*f", decimals, (double) v);
        return buf;
    }
    inline std::string whole (float v) { return std::to_string (nearest (v)); }
    inline std::string pct (float v) { return whole (v * 100.0f) + " %"; }
    inline std::string signedPct (float v) { return (v > 0 ? "+" : "") + whole (v * 100.0f) + " %"; }
    inline std::string secs (float v) { return v < 1.0f ? whole (v * 1000.0f) + " ms" : fixed (v, 2) + " s"; }
    inline std::string hz (float v) { return fixed (v, 2) + " Hz"; }
    inline std::string halfStepPct (float v) { return fixed (v, nearest (v * 2.0f) % 2 == 0 ? 0 : 1) + " %"; }
    inline std::string pwPoints (float v) { return (v > 0 ? "+" : "") + whole (v * 40.0f) + " %"; }
}

inline const std::vector<ParamSpec>& parameterSpecs()
{
    static const std::vector<ParamSpec> specs = []
    {
        using namespace spectext;
        using K = ParamSpec::Kind;
        std::vector<ParamSpec> p;

        auto real = [&] (const char* pid, std::string name, float lo, float hi, float def,
                         std::function<std::string (float)> text = {}, float interval = 0.0f)
        {
            ParamSpec s { pid, std::move (name) };
            s.min = lo; s.max = hi; s.interval = interval; s.def = def; s.text = std::move (text);
            p.push_back (std::move (s));
            return &p.back();
        };
        auto centred = [&] (const char* pid, std::string name, float lo, float hi, float centre, float def,
                            std::function<std::string (float)> text)
        {
            real (pid, std::move (name), lo, hi, def, std::move (text))->centre = centre;
        };
        auto time = [&] (const char* pid, std::string name, float lo, float hi, float def)
        {
            centred (pid, std::move (name), lo, hi, lo + (hi - lo) * 0.05f, def, secs);
        };
        auto choice = [&] (const char* pid, std::string name, std::vector<std::string> choices, int def)
        {
            ParamSpec s { pid, std::move (name), K::choice };
            s.min = 0.0f; s.max = (float) choices.size() - 1.0f; s.interval = 1.0f; s.def = (float) def;
            s.choices = std::move (choices);
            p.push_back (std::move (s));
        };
        auto toggle = [&] (const char* pid, std::string name, bool def)
        {
            ParamSpec s { pid, std::move (name), K::toggle };
            s.min = 0.0f; s.max = 1.0f; s.interval = 1.0f; s.def = def ? 1.0f : 0.0f;
            p.push_back (std::move (s));
        };

        const std::vector<std::string> ranges { "32'", "16'", "8'", "4'", "2'" };
        const std::vector<std::string> waves  { "Triangle", "Saw", "Square", "Pulse" };   // 0.24.0: was ..., Wide Pulse, Narrow Pulse

        // Controllers
        time (id::glide, "Glide", 0.0f, 2.0f, 0.0f);
        centred (id::lfoRate, "LFO Rate", 0.05f, 20.0f, 3.0f, 4.5f, hz);
        choice (id::lfoShape, "LFO Shape", { "Triangle", "Sine", "Square", "Saw", "S&H" }, 0);
        centred (id::lfoPitch, "LFO > Pitch", 0.0f, 12.0f, 1.0f, 0.0f, [] (float v) { return fixed (v, 2) + " st"; });
        real (id::lfoFilter, "LFO > Filter", 0.0f, 1.0f, 0.0f, pct);
        real (id::lfoAmp, "LFO > Amp", 0.0f, 1.0f, 0.0f, pct);

        // Oscillators
        choice (id::osc1Range, "Osc 1 Range", ranges, 1);
        choice (id::osc2Range, "Osc 2 Range", ranges, 1);
        choice (id::osc3Range, "Osc 3 Range", ranges, 2);
        choice (id::osc1Wave, "Osc 1 Wave", waves, 1);
        choice (id::osc2Wave, "Osc 2 Wave", waves, 1);
        choice (id::osc3Wave, "Osc 3 Wave", waves, 3);
        auto st = [] (float v) { return (v >= 0 ? "+" : "") + fixed (v, 2) + " st"; };
        real (id::osc2Detune, "Osc 2 Detune", -7.0f, 7.0f, 0.08f, st);
        real (id::osc3Detune, "Osc 3 Detune", -7.0f, 7.0f, -0.06f, st);

        // Mixer
        real (id::mixOsc1, "Osc 1 Level", 0.0f, 1.0f, 1.0f, pct);
        real (id::mixOsc2, "Osc 2 Level", 0.0f, 1.0f, 0.8f, pct);
        real (id::mixOsc3, "Osc 3 Level", 0.0f, 1.0f, 0.0f, pct);
        real (id::mixNoise, "Noise Level", 0.0f, 1.0f, 0.0f, pct);
        real (id::drive, "Drive", 0.0f, 1.0f, 0.25f, pct);

        // Filter
        centred (id::cutoff, "Cutoff", 20.0f, 18000.0f, 800.0f, 900.0f,
                 [] (float v) { return v < 1000 ? whole (v) + " Hz" : fixed (v / 1000.0f, 2) + " kHz"; });
        real (id::emphasis, "Emphasis", 0.0f, 1.0f, 0.35f, pct);
        real (id::contour, "Contour Amount", 0.0f, 1.0f, 0.45f, pct);
        real (id::keyTrack, "Keyboard Tracking", 0.0f, 1.0f, 0.5f, pct);
        time (id::fAttack, "Filter Attack", 0.001f, 10.0f, 0.005f);
        time (id::fDecay, "Filter Decay", 0.001f, 10.0f, 0.5f);
        real (id::fSustain, "Filter Sustain", 0.0f, 1.0f, 0.35f, pct);
        time (id::fRelease, "Filter Release", 0.001f, 10.0f, 0.3f);
        time (id::aAttack, "Amp Attack", 0.001f, 10.0f, 0.005f);
        time (id::aDecay, "Amp Decay", 0.001f, 10.0f, 0.6f);
        real (id::aSustain, "Amp Sustain", 0.0f, 1.0f, 0.8f, pct);
        time (id::aRelease, "Amp Release", 0.001f, 10.0f, 0.35f);

        real (id::volume, "Volume", -36.0f, 6.0f, -6.0f, [] (float v) { return fixed (v, 1) + " dB"; });

        // Stereo field
        toggle (id::stLink, "Stereo Link", false);
        toggle (id::stFreePhase, "Free Phase", true);
        real (id::stDetune, "Stereo Detune", 0.0f, 50.0f, 9.0f, [] (float v) { return fixed (v, 1) + " ct"; });
        real (id::stFilter, "Stereo Filter Offset", 0.0f, 24.0f, 3.0f, [] (float v) { return fixed (v, 1) + " st"; });
        real (id::stLfoPhase, "Stereo LFO Phase", 0.0f, 180.0f, 90.0f, [] (float v) { return whole (v) + " deg"; });
        real (id::stEnv, "Stereo Envelope Offset", 0.0f, 1.0f, 0.1f, pct);
        real (id::stDrift, "Analog Drift", 0.0f, 1.0f, 0.3f, pct);
        real (id::stPing, "Note Ping", 0.0f, 1.0f, 0.0f, pct);
        real (id::stWidth, "Width", 0.0f, 2.0f, 1.0f, pct);
        choice (id::chorus, "Chorus", { "Off", "I", "II" }, 0);
        centred (id::dlyTime, "Delay Time", 20.0f, 1000.0f, 300.0f, 375.0f, [] (float v) { return whole (v) + " ms"; });
        real (id::dlyFeedback, "Delay Feedback", 0.0f, 0.9f, 0.35f, pct);
        real (id::dlyMix, "Delay Mix", 0.0f, 1.0f, 0.0f, pct);

        // Aftertouch
        real (id::atFilter, "AT > Filter", -1.0f, 1.0f, 0.6f, signedPct);   // 0.36.0: 0.3 -> 0.6
        real (id::atVibrato, "AT > Vibrato", 0.0f, 1.0f, 0.0f, pct);
        real (id::atAmp, "AT > Loudness", 0.0f, 1.0f, 0.0f, pct);
        real (id::atDrive, "AT > Drive", 0.0f, 1.0f, 0.0f, pct);
        real (id::atSpread, "AT > L/R Spread", 0.0f, 1.0f, 0.0f, pct);

        // Velocity. velAmp's default 0.55 reproduces the fixed curve used before 0.4.0.
        real (id::velAmp, "Vel > Loudness", 0.0f, 1.0f, 0.55f, pct);
        real (id::velFilterEnv, "Vel > Filter Env", 0.0f, 1.0f, 0.3f, pct);
        real (id::velAttack, "Vel > Attack", 0.0f, 1.0f, 0.0f, pct);

        // Drums / percussion helpers (0.5.0)
        real (id::pitchEnv, "Contour > Pitch", 0.0f, 48.0f, 0.0f, [] (float v) { return fixed (v, 1) + " st"; });
        centred (id::hpCutoff, "Hi-Pass", 20.0f, 8000.0f, 400.0f, 20.0f, [] (float v)
                 { return v <= 20.5f ? std::string ("Off") : v < 1000 ? whole (v) + " Hz" : fixed (v / 1000.0f, 2) + " kHz"; });

        // Early-80s poly additions (0.11.0)
        choice (id::fSlope, "Filter Slope", { "24 dB (Ladder)", "12 dB (Bright)", "24 dB Vintage" }, 0);   // 0.34.0: Vintage appended
        real (id::lfoPw, "LFO > Pulse Width", 0.0f, 1.0f, 0.0f, pct);
        real (id::atPitch, "AT > Pitch", -1.0f, 1.0f, 0.0f, [] (float v) { return (v > 0 ? "+" : "") + fixed (v * 2.0f, 2) + " st"; });
        real (id::bendRange, "Bend Range", 1.0f, 24.0f, 2.0f, [] (float v) { return "+-" + whole (v) + " st"; }, 1.0f);

        // Oscillator stacks (0.12.0)
        const char* stackIds[]  { id::osc1Stack, id::osc2Stack, id::osc3Stack };
        const char* spreadIds[] { id::osc1Spread, id::osc2Spread, id::osc3Spread };
        const char* phaseIds[]  { id::osc1Phase, id::osc2Phase, id::osc3Phase };
        for (int i = 0; i < 3; ++i)
        {
            const std::string osc = "Osc " + std::to_string (i + 1) + " ";
            choice (stackIds[i], osc + "Stack", { "1", "2", "3", "4" }, 0);
            real (spreadIds[i], osc + "Spread", 0.0f, 100.0f, 0.0f, [] (float v) { return whole (v) + " ct"; });
            real (phaseIds[i], osc + "Phase", 0.0f, 1.0f, 0.0f, pct);
        }

        // Hall reverb (0.17.0)
        centred (id::revTime, "Reverb Time", 0.3f, 10.0f, 2.5f, 2.5f, [] (float v) { return fixed (v, 1) + " s"; });
        real (id::revMix, "Reverb Mix", 0.0f, 1.0f, 0.0f, pct);

        // 0.21.0
        real (id::lfoSpread, "LFO > Spread", 0.0f, 1.0f, 0.0f, pct);
        centred (id::lfoDelay, "LFO Delay", 0.0f, 5.0f, 1.0f, 0.0f, [] (float v) { return v < 0.005f ? std::string ("Off") : fixed (v, 2) + " s"; });
        choice (id::voiceMode, "Voice Mode", { "Poly", "Mono", "Legato", "Low Mono" }, 0);

        // Pulse width (0.24.0, 0.25.0)
        const char* pwIds[] { id::osc1Pw, id::osc2Pw, id::osc3Pw };
        for (int i = 0; i < 3; ++i)
            real (pwIds[i], "Osc " + std::to_string (i + 1) + " Pulse Width", 5.0f, 50.0f, 30.0f, halfStepPct, 0.5f);
        real (id::envPw, "Env > PW", -1.0f, 1.0f, 0.0f, pwPoints);
        real (id::atPw, "AT > PW", -1.0f, 1.0f, 0.0f, pwPoints);
        real (id::stPw, "Stereo PW Offset", 0.0f, 30.0f, 0.0f, halfStepPct, 0.5f);

        // Modulation matrix (0.27.0). LFO 2's default 5.4999 survives the 0..1 round trip (the reader makes it 5.5).
        centred (id::lfo2Rate, "LFO 2 Rate", 0.05f, 20.0f, 4.0f, 5.4999f, hz);
        choice (id::lfo2Shape, "LFO 2 Shape", { "Sine", "Triangle", "Square", "Saw" }, 0);
        real (id::wheelVib, "Mod Wheel > Vib 1", 0.0f, 1.0f, 1.0f, pct);
        for (int r = 0; r < mod::numSrc; ++r)
        {
            for (int d = 0; d < mod::numDst; ++d)
                if (mod::possible (r, d) && mod::legacyId (r, d) == nullptr)
                    real (mod::cellId (r, d), std::string (mod::srcName[r]) + " > " + mod::dstName[d], -1.0f, 1.0f, 0.0f, signedPct);
            real (mod::depthId (r), std::string (mod::srcName[r]) + " Depth", 0.0f, 1.0f, 1.0f, pct);
        }

        // L/R LFO rate (0.28.0, bipolar since 0.28.1): +-10 % halfway to each end
        {
            auto* s = real (id::stLfoRate, "Stereo LFO Rate Offset", -0.5f, 0.5f, 0.0f, [] (float v)
            {
                const float a = std::abs (v) * 100.0f;
                return a < 0.05f ? std::string ("0") : std::string (v < 0 ? "L +" : "R +") + fixed (a, a < 10.0f ? 1 : 0) + " %";
            });
            s->skew = std::log (0.5f) / std::log (0.2f);
            s->symmetric = true;
        }

        // Stereo stacks (0.37.0)
        const char* stereoIds[] { id::osc1Stereo, id::osc2Stereo, id::osc3Stereo };
        for (int i = 0; i < 3; ++i)
            real (stereoIds[i], "Osc " + std::to_string (i + 1) + " Stack Stereo", 0.0f, 1.0f, 0.0f, pct);

        // Morph (1.4.11)
        const char* morphIds[] { id::osc1Morph, id::osc2Morph, id::osc3Morph };
        const char* fanIds[]   { id::osc1Fan, id::osc2Fan, id::osc3Fan };
        for (int i = 0; i < 3; ++i)
            real (morphIds[i], "Osc " + std::to_string (i + 1) + " Morph", 0.0f, 1.0f, 0.0f, pct);
        for (int i = 0; i < 3; ++i)
            real (fanIds[i], "Osc " + std::to_string (i + 1) + " Morph Fan", 0.0f, 1.0f, 0.0f, pct);

        // Pitch wheel mode (1.4.15)
        choice (id::bendMode, "Bend Mode", { "Smooth", "Chromatic", "Scale", "Arp" }, 0);

        return p;
    }();
    return specs;
}

} // namespace mug
