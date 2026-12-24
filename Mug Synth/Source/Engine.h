// Mug Synth's sound engine (1.2.0): everything between the incoming MIDI and the stereo output, apart from the
// plug-in shell around it. Both shells own one:
//   - the JUCE build (MugSynthProcessor)
//   - the makeasound build (Source/MS)
// A shell gives it a way to read the parameters (ParameterReader::Finder) and, per block, its MIDI; the engine
// renders stereo into its own buffer (left(), right()) and publishes what the panel shows (the display atomics).
//
//   per block:  read parameters -> MIDI controllers (mod wheel, ribbon) -> 8 stereo voices -> stereo FX -> volume
//
// The block's MIDI arrives as MidiEvents (channel messages with their sample offsets, in time order). No JUCE
// since 1.3.0 (step 3 of the move off JUCE: Polyphony plays the voices).

#pragma once

#include "Parameters.h"
#include "Polyphony.h"
#include "StereoFX.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

namespace mug
{
class Engine
{
public:
    static constexpr int numVoices = 32;  // 6 until 0.31.3, 8 until 1.4.6 (user: 32 voices)
    static constexpr float ribbonJump = 0.2f, ribbonGlideSeconds = 0.15f;   // 0.33.1: touch glide

    explicit Engine (ParameterReader::Finder finder) : reader (std::move (finder))
    {
        settings = reader.read();
    }

    void prepare (double newSampleRate, int maxBlockSize)
    {
        sampleRate = newSampleRate;
        voices.setSampleRate (sampleRate);
        voices.reset();
        fx.prepare (sampleRate);
        left_.assign ((size_t) std::max (1, maxBlockSize), 0.0f);
        right_.assign ((size_t) std::max (1, maxBlockSize), 0.0f);
    }

    // Renders numSamples into left() / right(). `events`: the block's MIDI, in time order.
    void render (const MidiEvent* events, int numEvents, int numSamples)
    {
        settings = reader.read();

        // The mod wheel is tracked here (block accuracy is plenty) so every voice sees it,
        // including notes started after the wheel moved.
        for (int e = 0; e < numEvents; ++e)
        {
            const auto& m = events[e];
            if (m.size < 3 || (m.data[0] & 0xF0) != 0xB0)
                continue;
            if (m.data[1] == 1)
                globals.modWheel = (float) m.data[2] / 127.0f;
            else if (m.data[1] == 9)   // 0.33.0: ribbon (touch strip); 64 = centre = 0
            {
                const float t = std::clamp ((float) (m.data[2] - 64) / 63.0f, -1.0f, 1.0f);
                if (std::abs (t - globals.ribbonLastRaw) > ribbonJump)   // 0.33.1: a touch (or a release): glide there
                    globals.ribbonRate = std::abs (t - globals.ribbon) / ribbonGlideSeconds;
                if (t != globals.ribbonLastRaw) globals.ribbonQuietSeconds = 0.0;   // 0.33.2: it moved
                globals.ribbonTarget = globals.ribbonLastRaw = t;
            }
        }
        // Ribbon glide (0.33.1), per block; the voices smooth the rest (~5 ms).
        if (globals.ribbonRate > 0.0f)
        {
            const float step = globals.ribbonRate * (float) numSamples / (float) std::max (1.0, sampleRate);
            const float d = globals.ribbonTarget - globals.ribbon;
            if (std::abs (d) <= step) { globals.ribbon = globals.ribbonTarget; globals.ribbonRate = 0.0f; }
            else                      globals.ribbon += d > 0 ? step : -step;
        }
        else
            globals.ribbon = globals.ribbonTarget;
        globals.ribbonMoving = globals.ribbonRate > 0.0f || globals.ribbonQuietSeconds < 0.08;   // 0.33.2: vibrato hold
        globals.ribbonQuietSeconds += numSamples / std::max (1.0, sampleRate);

        if ((int) left_.size() < numSamples)   // hosts may exceed the promised size (not on the audio thread normally)
        {
            left_.resize ((size_t) numSamples);
            right_.resize ((size_t) numSamples);
        }
        auto* l = left_.data();
        auto* r = right_.data();
        std::fill_n (l, numSamples, 0.0f);
        std::fill_n (r, numSamples, 0.0f);
        voices.render (l, r, numSamples, events, numEvents);

        publishDisplays();

        fx.process (l, r, numSamples, settings);

        for (int n = 0; n < numSamples; ++n)
        {
            l[n] *= settings.volumeGain;
            r[n] *= settings.volumeGain;
        }

        publishMixer (l, r, numSamples);
        scope.push (l, r, numSamples);
        wave.push (l, r, numSamples);   // 1.4.13: the header's waveform display (its own reader)
    }

    const float* left() const  { return left_.data(); }
    const float* right() const { return right_.data(); }

    // Smoothed pressure of the held key `note` (-1 if not held). Used by the test tool.
    float pressureForNote (int note) const { return voices.pressureForNote (note); }

    // Test tool: largest loudness-contour step of any voice since the last call (a click if > ~0.03).
    float takeMaxAmpJump()
    {
        float j = 0.0f;
        for (int i = 0; i < voices.numVoices(); ++i)
            j = std::max (j, voices.voice (i).takeMaxAmpJump());
        return j;
    }

    // What the panel shows, written by the audio thread each block.
    ScopeBuffer scope;
    ScopeBuffer wave;   // 1.4.13: the same output for the waveform display in the header
    std::atomic<float> pressureDisplay { 0.0f };   // strongest key pressure
    std::atomic<float> bendDisplay { 0.0f };       // latest pitch-wheel position -1..1 (0.15.0)
    std::atomic<int> scaleDisplay { 0 };           // 1.4.15: the wheel's scale, root * 8 + mode (Scales.h)
    std::atomic<int> chordDisplay { scales::defaultChord };   // 1.6.0: the last chord, its root * 4096 + notes
    std::atomic<float> modWheelDisplay { 0.0f };   // mod wheel 0..1 (0.15.0)
    std::atomic<float> ribbonDisplay { 0.0f };     // ribbon -1..1 as heard, after the touch glide (0.33.1)
    std::atomic<float> modSourceDisplay[mod::numSrc] {};   // matrix sources now (0.27.0)

    // The mixer's meters (1.7.0), linear peaks: OSC 1, 2, 3, NOISE as they leave their faders (all voices, by power), then
    // the output's left and right after VOLUME.
    static constexpr int numMeters = 6;
    std::atomic<float> mixerDisplay[numMeters] {};

    // Newest sounding note's envelope position, for the envelope displays.
    // Index 0 = filter contour, 1 = loudness contour. stage -1 = no note sounding.
    struct EnvelopeDisplay
    {
        std::atomic<float> level[2] {}, progress[2] {};
        std::atomic<int> stage[2] { -1, -1 };
    } envelopeDisplay;

    // Per-voice state for the voice monitor (one slot per synth voice).
    // state: 0 free, 1 held, 2 release. level = L/R chain output peak (linear).
    struct VoiceMonitor
    {
        std::atomic<int> note[numVoices] {}, state[numVoices] {};
        std::atomic<float> pressure[numVoices] {}, levelL[numVoices] {}, levelR[numVoices] {};
    } voiceMonitor;

private:
    void publishMixer (const float* l, const float* r, int numSamples)
    {
        float now[numMeters] {};
        for (int i = 0; i < voices.numVoices(); ++i)
            for (int s = 0; s < 4; ++s)
            {
                const float v = voices.voice (i).getSourceLevel (s);
                now[s] += v * v;
            }
        for (int s = 0; s < 4; ++s) now[s] = std::sqrt (now[s]);
        for (int n = 0; n < numSamples; ++n)
        {
            now[4] = std::max (now[4], std::abs (l[n]));
            now[5] = std::max (now[5], std::abs (r[n]));
        }
        const float fall = std::exp (-(float) numSamples / (0.15f * (float) std::max (1.0, sampleRate)));
        for (int m = 0; m < numMeters; ++m)
        {
            meter[m] = std::max (now[m], meter[m] * fall);
            if (meter[m] < 1.0e-5f) meter[m] = 0.0f;
            mixerDisplay[m].store (meter[m], std::memory_order_relaxed);
        }
    }

    void publishDisplays()
    {
        // Strongest key pressure across voices, for the pressure readout.
        float maxPressure = 0.0f;
        for (int i = 0; i < voices.numVoices(); ++i)
            maxPressure = std::max (maxPressure, voices.voice (i).getPressure());
        pressureDisplay.store (maxPressure, std::memory_order_relaxed);
        bendDisplay.store (globals.lastBend, std::memory_order_relaxed);
        scaleDisplay.store (globals.scale.root * 8 + globals.scale.mode, std::memory_order_relaxed);
        chordDisplay.store (globals.scale.root * 4096 + globals.chordMask, std::memory_order_relaxed);
        modWheelDisplay.store (globals.modWheel, std::memory_order_relaxed);
        ribbonDisplay.store (globals.ribbon, std::memory_order_relaxed);

        // Envelope displays follow the most recently started note that is still sounding.
        const MugVoice* newest = nullptr;
        for (int i = 0; i < voices.numVoices(); ++i)
        {
            const auto* v = &voices.voice (i);
            if (v->isActive() && (newest == nullptr || v->getStartOrder() > newest->getStartOrder()))
                newest = v;
        }
        for (int e = 0; e < 2; ++e)
        {
            if (newest == nullptr)
            {
                envelopeDisplay.stage[e].store (-1, std::memory_order_relaxed);
                continue;
            }
            const auto view = newest->getEnvView (e == 0);
            envelopeDisplay.level[e].store (view.level, std::memory_order_relaxed);
            envelopeDisplay.progress[e].store (view.progress, std::memory_order_relaxed);
            envelopeDisplay.stage[e].store (view.stage, std::memory_order_relaxed);
        }

        // Matrix panel (0.27.0): the newest sounding note's source values; the wheel even with no note.
        // Pressure (0.27.2) is the strongest key's, not just the newest note's (the panel adds a dot per key).
        for (int r = 0; r < mod::numSrc; ++r)
            modSourceDisplay[r].store (r == mod::press ? maxPressure
                                       : newest != nullptr ? newest->getSourceView()[r]
                                       : (r == mod::wheel ? globals.modWheel : r == mod::ribbon ? globals.ribbon : 0.0f),
                                       std::memory_order_relaxed);

        // Voice monitor: each voice's note, state, pressure and L/R chain levels.
        for (int i = 0; i < std::min (numVoices, voices.numVoices()); ++i)
            {
                const auto m = voices.voice (i).getMonitorView();
                voiceMonitor.note[i].store (m.note, std::memory_order_relaxed);
                voiceMonitor.state[i].store (m.state, std::memory_order_relaxed);
                voiceMonitor.pressure[i].store (m.pressure, std::memory_order_relaxed);
                voiceMonitor.levelL[i].store (m.level[0], std::memory_order_relaxed);
                voiceMonitor.levelR[i].store (m.level[1], std::memory_order_relaxed);
            }
    }

    ParameterReader reader;
    Settings settings;   // refreshed each block; voices hold a reference to it
    Globals globals;
    Polyphony voices { globals, settings, numVoices };   // which voice plays what; PerKeyPressure routing
    StereoFX fx;
    std::vector<float> left_, right_;   // always stereo; the shell fits it to its output
    float meter[numMeters] {};
    double sampleRate = 0.0;   // until prepare()
};

} // namespace mug
