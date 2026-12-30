// JungBass (1.11.0, the owner): Jung's bass alone, played note by note. The engine is Jung's (JungEngine, bassOnly): the same
// bass kits (its presets: the owner, 2026-12-30), samples and bass voice; only what follows is its own.
//
//   keys      every key plays the bass where a bass is written: E1 = the low E, 41 Hz (+ OCTAVE), one note at a time, for as long as it is held. The last key
//             wins; letting it go returns to one still held. "Overlapping keys": such a note slides there, or is plucked anew
//   takes     a recorded bass has takes for held notes and short ones: NOTES PLAY says which
//   pressure  aftertouch (a key's own, poly or MPE; else the channel's) and the mod wheel each add vibrato, brightness or
//             loudness; the stronger of the two counts. Worked out every 32 samples of the song position, so a part sounds the
//             same at any block size
//   DUCK      a side chain, as compressors have: how loud it is right now (its lows only, "Kick", or all of it) pulls the bass
//             down by up to DUCK x 20 dB: 3 ms down, back with a 45 ms time constant, as under Jung's own kick

#include "JungEngine.h"
#include "Engine/DSP.h"

#include <algorithm>
#include <cmath>

namespace jung
{
namespace
{
    constexpr float vibratoSemis = 0.5f;          // at full
    constexpr double vibratoHz = 5.2;
    constexpr float brightOctaves = 3.0f, brightHiMidDb = 6.0f, loudDb = 6.0f;
    constexpr float smoothing = 0.012f;           // s, for the wheel and aftertouch
    constexpr float sideLowHz = 110.0f, sideFloorDb = -36.0f, sideFullDb = -12.0f;
    constexpr float duckDown = 0.001f, duckBack = 0.045f, envRelease = 0.010f, duckMaxDb = 20.0f;
}

void JungEngine::processBass (float* const* channels, int numSamples, const MidiEvent* midi, int numMidi, const HostInfo& host)
{
    updateTimeline (host, numSamples);   // (the transport stopping silences the bass)
    bassChannel = 0;
    reader.read (bassSettings);
    shapeBass();   // (as the last control tick left it, also when the block begins between two)
    bass.setSettings (bassShaped);
    bass.setSample (samples.getForAudio (SampleManager::bassSlot));
    bass.setMasterPush (0.0f);
    followSideChain (numSamples);

    if (const int request = zonePreviewRequest.exchange (-1); request >= 0 && request / 4096 == SampleManager::bassSlot)
    {   // a take clicked in the sample editor
        const int zone = request % 4096;
        const auto* smp = samples.getForAudio (SampleManager::bassSlot);
        if (smp != nullptr && (size_t) zone < smp->roots.size())
        {
            int a = 0, b = 0;
            smp->region (-1, zone, a, b);
            bass.noteOn ((float) smp->roots[(size_t) zone], 0.85f, std::max (1, (int) ((b - a) * engineRate / smp->sampleRate)), false,
                         timelineAt (0), false, zone);
            bassTriggers.fetch_add (1, std::memory_order_relaxed);
        }
        auditionZone.store (zone, std::memory_order_relaxed);
    }
    int clicked = previewBassRequest.exchange (-1);   // the bass's name, or a key of the window
    if (const int note = noteKeyRequest.exchange (-1); note >= 0)
    {
        clicked = reader.bassPitch (note);
        lastNoteKey.store (note, std::memory_order_relaxed);
        noteKeyCount.fetch_add (1, std::memory_order_relaxed);
    }
    if (clicked >= 0)
    {
        bass.noteOn ((float) clicked, 0.8f, (int) (0.6 * engineRate), false, timelineAt (0), reader.heldTakes());
        bassTriggers.fetch_add (1, std::memory_order_relaxed);
        bassNoteNow.store (clicked, std::memory_order_relaxed);
    }

    int pos = 0;
    for (int m = 0; m < numMidi; ++m)
    {
        const int at = std::clamp (midi[m].offset, 0, numSamples);
        renderBass (pos, at - pos);
        pos = std::max (pos, at);
        handleMidi (midi[m].message, at);   // (the sample editor's audition and MPE first, then handleBassMidi)
    }
    renderBass (pos, numSamples - pos);
    (void) channels;

    modWheelPosition.store ((float) modWheel / 127.0f, std::memory_order_relaxed);
    pitchWheelPosition.store (pitchWheel, std::memory_order_relaxed);
    bassExpression.store (pressureSmooth, std::memory_order_relaxed);
    sideChainLevel.store (duckCurveOn ? sidePull : 0.0f, std::memory_order_relaxed);
    sideLeft = sideRight = nullptr;
    samples.audioBlockDone();
    grooves.audioBlockDone();
    variationStores.audioBlockDone();
    outChannels = nullptr;
}

// The bass, in stretches that end where the voice's own control rate ticks.
void JungEngine::renderBass (int start, int numSamples)
{
    while (numSamples > 0)
    {
        const auto when = timelineAt (start);
        const int phase = (int) (((when.sample % mod::controlInterval) + mod::controlInterval) % mod::controlInterval);
        if (phase == 0)
            updateExpression (when);
        const int n = std::min (numSamples, (int) mod::controlInterval - phase);
        bass.setDuckCurve (duckCurveOn ? duckCurve.data() + start : nullptr);
        bass.render (outChannels[bassChannel] + start, outChannels[bassChannel + 1] + start, n, when);
        start += n;
        numSamples -= n;
    }
}

void JungEngine::updateExpression (const Timeline& when)
{
    const float k = 1.0f - std::exp (-(float) mod::controlInterval / (smoothing * (float) std::max (1.0, engineRate)));
    const float key = heldBassCount > 0 ? keyPressureNow[(size_t) heldBass[(size_t) heldBassCount - 1].note] : 0.0f;
    pressureSmooth += (std::max (key, sharedPressure) - pressureSmooth) * k;
    wheelSmooth += ((float) modWheel / 127.0f - wheelSmooth) * k;
    auto amount = [&] (int which)
    {
        const float a = std::max (reader.pressureAdds (which) ? pressureSmooth : 0.0f, reader.wheelAdds() == which ? wheelSmooth : 0.0f);
        return a < 1.0e-4f ? 0.0f : a;
    };
    const float vib = amount (0), bright = amount (1), loud = amount (2);
    const float wobble = vib <= 0.0f ? 0.0f
        : vib * vibratoSemis * (float) std::sin (2.0 * 3.14159265358979323846 * std::fmod ((double) when.sample * vibratoHz / when.sampleRate, 1.0));
    bass.setPitchBend (pitchWheel * reader.bassBendSemitones() + wobble);
    shapedBright = bright;
    shapedLoud = loud;
    shapeBass();
}

void JungEngine::shapeBass()
{
    const float bright = shapedBright, loud = shapedLoud;
    bassShaped = bassSettings;
    bassShaped.cutoffHz = bright <= 0.0f ? bassSettings.cutoffHz : std::min (20000.0f, bassSettings.cutoffHz * std::exp2 (brightOctaves * bright));
    bassShaped.hiMidGainDb = std::min (12.0f, bassSettings.hiMidGainDb + brightHiMidDb * bright);
    bassShaped.levelDb = bassSettings.levelDb + loudDb * loud;
}

// DUCK's gain for every sample of this block. Without a side chain (none chosen, or silence) it is 1.
void JungEngine::followSideChain (int numSamples)
{
    duckCurveOn = sideLeft != nullptr && numSamples <= (int) duckCurve.size();
    if (! duckCurveOn)
    {
        sideEnv = sidePull = 0.0f;
        sideLow.fill (0.0f);
        return;
    }
    const float rate = (float) std::max (1.0, engineRate);
    const bool kick = reader.duckByKick();
    const float low = 1.0f - std::exp (-2.0f * dsp::pi * sideLowHz / rate);
    const float fall = std::exp (-1.0f / (envRelease * rate)), down = 1.0f - std::exp (-1.0f / (duckDown * rate)), back = 1.0f - std::exp (-1.0f / (duckBack * rate));
    const float depth = bassSettings.duckAmount * duckMaxDb;
    for (int n = 0; n < numSamples; ++n)
    {
        float x = sideRight != nullptr ? 0.5f * (sideLeft[n] + sideRight[n]) : sideLeft[n];
        if (! std::isfinite (x))
            x = 0.0f;
        if (kick)
            for (int i = 0; i < 3; ++i)   // 18 dB an octave: a snare or a hi-hat hardly gets through
                x = sideLow[(size_t) i] += (x - sideLow[(size_t) i]) * low;
        sideEnv = std::max (std::abs (x), sideEnv * fall);
        const float db = sideEnv > 1.0e-5f ? 20.0f * std::log10 (sideEnv) : -100.0f;
        const float target = std::clamp ((db - sideFloorDb) / (sideFullDb - sideFloorDb), 0.0f, 1.0f);
        sidePull += (target - sidePull) * (target > sidePull ? down : back);
        duckCurve[(size_t) n] = depth <= 0.0f || sidePull < 1.0e-4f ? 1.0f : dsp::dbToGain (-depth * sidePull);
    }
}

void JungEngine::handleBassMidi (const MidiMessage3& msg, int offset)
{
    const int note = msg.note();
    if (msg.isNoteOn() || msg.isNoteOff())
    {
        auto& held = noteKeysHeld[(size_t) (note >> 6)];
        const uint64_t bit = uint64_t { 1 } << (note & 63);
        if (msg.isNoteOn())
        {
            held.fetch_or (bit, std::memory_order_relaxed);
            lastNoteKey.store (note, std::memory_order_relaxed);
            noteKeyCount.fetch_add (1, std::memory_order_relaxed);
            keyPressureNow[(size_t) note] = 0.0f;
        }
        else
            held.fetch_and (~bit, std::memory_order_relaxed);

        const bool wasTop = heldBassCount > 0 && heldBass[(size_t) heldBassCount - 1].note == note, others = heldBassCount > (wasTop ? 1 : 0);
        int kept = 0;
        for (int i = 0; i < heldBassCount; ++i)
            if (heldBass[(size_t) i].note != note)
                heldBass[(size_t) kept++] = heldBass[(size_t) i];
        heldBassCount = kept;
        if (msg.isNoteOn())
        {
            if (heldBassCount == (int) heldBass.size())
            {
                std::copy (heldBass.begin() + 1, heldBass.end(), heldBass.begin());
                --heldBassCount;
            }
            heldBass[(size_t) heldBassCount++] = { note, msg.velocity() };
            playBassKey (note, msg.velocity(), offset, others && reader.overlapSlides());
        }
        else if (wasTop && heldBassCount > 0)
            playBassKey (heldBass[(size_t) heldBassCount - 1].note, heldBass[(size_t) heldBassCount - 1].velocity, offset, reader.overlapSlides());
        else if (wasTop)
        {
            bass.release();
            if (testBassReleaseLog != nullptr)
                testBassReleaseLog->push_back (timelineAt (offset).sample);
        }
    }
    else if (msg.isKeyPressure())
        keyPressureNow[(size_t) note] = (float) msg.keyPressure() / 127.0f;
    else if (msg.isChannelPressure())
        sharedPressure = (float) msg.channelPressure() / 127.0f;
    else if (msg.isPitchWheel())
    {
        const int v = msg.pitchWheel();
        pitchWheel = (float) (v - 8192) / (v >= 8192 ? 8191.0f : 8192.0f);
    }
    else if (msg.isController (1))
        modWheel = msg.controllerValue();
    else if (msg.isController (120) || msg.isController (123))   // the host's "all notes off"
    {
        heldBassCount = 0;
        bass.release();
        for (auto& held : noteKeysHeld)
            held.store (0, std::memory_order_relaxed);
    }
}

void JungEngine::playBassKey (int note, float velocity, int offset, bool slide)
{
    const auto when = timelineAt (offset);
    const int pitch = reader.bassPitch (note);
    // How long the key will be held isn't known yet: a long note, ended by the key's release
    bass.noteOn ((float) pitch, velocity, (int) (3600.0 * engineRate), slide, when, reader.heldTakes());
    lastBassStart = when.sample;
    bassTriggers.fetch_add (1, std::memory_order_relaxed);
    bassNoteNow.store (pitch, std::memory_order_relaxed);
    if (testTriggerLog != nullptr)
        testTriggerLog->push_back ({ when.sample, 8, velocity, pitch, slide ? 1 : 0 });
}
} // namespace jung
