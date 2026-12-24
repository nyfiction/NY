// One polyphonic voice = two complete, independent sound chains: Left and Right.
//
//   Chain:  3 oscillators + noise -> mixer/drive -> ladder filter -> high-pass -> amp
//           with its own filter contour, loudness contour and drift
//   Voice:  shared note, glide, pitch bend, aftertouch and LFO clock; the LFO is read at a phase offset
//           for the right chain.
//
// The main panel sets the values both chains share. The Stereo Field section sets how far
// the right chain departs from the left (detune, filter, LFO phase, envelope times, drift,
// oscillator start phases). With LINK on, all those offsets are ignored and R is an exact
// copy of L, so the voice is effectively mono-in-stereo.

#pragma once

#include "DSP.h"

namespace mug
{
// Played by Polyphony (Polyphony.h), which decides which voice gets which note (1.3.0: Mug's own voice handling,
// before that JUCE's Synthesiser).
class MugVoice final
{
public:
    static constexpr int maxStack = 4;   // mini-oscillators per oscillator (STACK 1..4, 0.12.0)

    MugVoice (const Settings& settingsRef, Globals& globalsRef, uint32_t seed)
        : settings (settingsRef), globals (globalsRef), rng (seed)
    {
        for (int c = 0; c < 2; ++c)
        {
            chains[c].drift = filters::SlowDrift (seed * 31u + (uint32_t) c * 977u + 11u);
            chains[c].noise = Noise (seed * 17u + (uint32_t) c * 131u + 5u);
            chains[c].filterV = filters::VintageLadder24 (seed * 59u + (uint32_t) c * 389u + 23u);   // its own imperfections
        }
    }

    // What Polyphony keeps track of: is it sounding, which note on which channel, is its key down.
    void setSampleRate (double rate) { sampleRate = rate; }
    bool isActive() const { return active; }
    int note() const { return activeNote; }
    int channel() const { return noteChannel; }
    bool keyDown() const { return keyIsDown; }
    void setKeyDown (bool down) { keyIsDown = down; }
    bool pedalHeld = false;   // released while the sustain pedal was down: sounds on until the pedal goes up

    // VOICE MODE (0.21.0). MugSynthesiser calls this just before re-starting a voice that is
    // still sounding (MONO / LEGATO): the next stopNote is skipped and startNote only changes the
    // note, keeping filters, oscillator phases and LFO running (no click). legato = keep the
    // envelopes too (no new attack), so overlapping notes just slide.
    void prepareRetrigger (bool legato) { softRetrigger = true; keepEnvelopes = legato; }

    // LOW MONO (0.21.0): only the owner (the newest note) plays its 32' / 16' oscillators' low
    // end; the others fade it out in ~10 ms. Since 0.22.0 only the part below lowSplitHz fades
    // (a 12 dB crossover): their harmonics above it keep playing, so the upper register (and its
    // stereo width) is unchanged. Outside LOW MONO every voice owns its low oscillators.
    static constexpr float lowSplitHz = 250.0f;
    void setLowOwner (bool owner)
    {
        if (! owner && lowGain == 1.0f && lowTarget == 1.0f)   // a fade starts: a clean crossover
            for (auto& ch : chains) ch.lowSplit.reset();
        lowTarget = owner ? 1.0f : 0.0f;
    }

    const Settings& getSettings() const { return settings; }

    // A new note on this voice (velocity 0..1, MIDI channel 1..16).
    void begin (int midiNote, float velocity, int midiChannel)
    {
        const auto& s = settings;
        const double sr = sampleRate;
        active = true;
        activeNote = midiNote;
        bendStep = noBendStep;   // 1.4.15: a new note takes the wheel's step afresh

        if (softRetrigger)   // MONO / LEGATO: the same sound continues on a new note
        {
            softRetrigger = false;
            targetNote = midiNote;
            if (s.glide <= 0.0005f)
                currentNote = (double) midiNote;   // otherwise glide on from the pitch sounding now
            globals.lastNote = midiNote;
            pressureTarget = globals.sharedPressure[(size_t) midiChannel];
            noteChannel = midiChannel;
            lowTarget = 1.0f;
            if (! keepEnvelopes || released)   // MONO, or a new phrase over a release tail
            {
                noteVelocity = velocity;
                startOrder = globals.noteCounter++;
                samplesSinceOn = samplesSinceOff = 0;
                released = false;
                updateEnvelopes();
                for (auto& ch : chains) { ch.filterEnv.start(); ch.ampEnv.start(); }   // from the current level
            }
            keepEnvelopes = false;
            return;
        }

        targetNote = midiNote;
        currentNote = (s.glide > 0.0005f && globals.lastNote >= 0) ? globals.lastNote : (double) midiNote;
        globals.lastNote = midiNote;

        // Bends come from Globals::bend (see Polyphony).
        noteVelocity = velocity;   // 0..1; turned into loudness / envelope changes while rendering
        ribbonNow = globals.ribbon;   // 0.33.0: a new note starts where the ribbon is

        // Aftertouch: a new key starts with its channel's current shared pressure (0 unless the
        // hand is already pressing on that channel). Per-key events then take over.
        pressureTarget = globals.sharedPressure[(size_t) midiChannel];
        noteChannel = midiChannel;
        pressure = pressureTarget;
        atVibratoPhase = 0.0f;

        // Note ping-pong: alternate notes lean left / right.
        startOrder = globals.noteCounter;   // newer notes have higher numbers (for the GUI)
        pan = s.stPing * ((globals.noteCounter++ & 1u) ? 1.0f : -1.0f);
        samplesSinceOn = samplesSinceOff = 0;
        released = false;
        chainLevel[0] = chainLevel[1] = 0.0f;
        std::fill (std::begin (sourceLevel), std::end (sourceLevel), 0.0f);

        lfo.reset();
        lfoRight.reset();
        lfoSeed[0] = rng.next();
        lfoSeed[1] = s.link ? lfoSeed[0] : rng.next();

        for (int c = 0; c < 2; ++c)
        {
            auto& ch = chains[c];
            for (auto& stack : ch.osc)
            {
                // The stack's first oscillator: free-running vs. reset (the same random draws as
                // before stacks existed). The others start with it; PHASE offsets them when read.
                stack[0].phase = s.freePhase ? (double) rng.unipolar() : 0.0;
                for (int k = 1; k < maxStack; ++k)
                    stack[k].phase = stack[0].phase;
            }
            ch.filter.reset();
            ch.filter12.reset();
            ch.filterV.reset();
            ch.highPass.reset();
            ch.filterEnv.setSampleRate (sr);
            ch.ampEnv.setSampleRate (sr);
        }
        // Both sides always start from the same phases. Different start phases per side
        // would create a fixed L/R phase offset that cancels when summed to mono (we measured
        // negative correlation). Stereo movement comes from detune and drift instead, which
        // make the sides drift apart and back over time.
        for (int i = 0; i < 3; ++i)
            for (int k = 0; k < maxStack; ++k)
                chains[1].osc[i][k].phase = chains[0].osc[i][k].phase;

        lowGain = lowTarget = 1.0f;   // a new note owns its low oscillators (LOW MONO)
        velGainNow = 1.0f - s.velAmp * (1.0f - noteVelocity);
        updateEnvelopes();
        for (auto& ch : chains) { ch.filterEnv.start(); ch.ampEnv.start(); }
    }

    // The note ends: with its release (withRelease), or at once (a stolen voice; it fades in ~3 ms, no click).
    void end (bool withRelease)
    {
        if (softRetrigger)   // VOICE MODE: the hard stop before a re-start is skipped; begin() continues the sound
            return;
        if (withRelease)
        {
            for (auto& ch : chains) { ch.filterEnv.release(); ch.ampEnv.release(); }
            released = true;
            samplesSinceOff = 0;
        }
        else
        {
            // A hard stop (voice stealing: a 7th note needs this voice). Cutting the sound
            // dead would click, so the last output value is handed to a ~3 ms fade ("declick")
            // that the voice keeps adding to its output while the new note starts from 0.
            declick[0] += prevOut[0];
            declick[1] += prevOut[1];
            checkNextStep = true;
            prevAmpEnv[0] = prevAmpEnv[1] = 0.0f;
            for (auto& ch : chains) { ch.filterEnv.stop(); ch.ampEnv.stop(); }
            active = false;
        }
    }

    // Pitch bend (0.15.0) is read every block from Globals::bend, which Polyphony fills:
    // channel 1's wheel (the MPE master channel) bends every note, another channel's bend only
    // that channel's notes. The BEND RANGE knob scales it.

    // Pressure (0..1) for this voice, from Polyphony's PerKeyPressure routing: either this
    // key's own pressure (poly aftertouch or MPE) or shared pressure on its channel. The most
    // recent one wins, so pressure can always go down again (see MugSynthesiser.h).
    void setPressure (float value) { pressureTarget = std::clamp (value, 0.0f, 1.0f); }

    // Current smoothed pressure 0..1 (for the GUI meter).
    float getPressure() const { return active ? pressure : 0.0f; }

    // For the GUI's voice monitor: this voice's note, state, pressure and per-chain output level.
    struct MonitorView { int note = -1, state = 0; float pressure = 0, level[2] { 0, 0 }; };   // state: 0 free, 1 held, 2 release
    MonitorView getMonitorView() const
    {
        MonitorView m;
        if (! active)
            return m;
        m.note = activeNote;
        m.state = keyIsDown ? 1 : 2;
        m.pressure = pressure;
        m.level[0] = chainLevel[0];
        m.level[1] = chainLevel[1];
        return m;
    }

    // The mixer's meters (1.7.0): how much of this voice each source is (OSC 1-3, NOISE), after its fader and with the note's
    // loudness: peak followers like the chain levels.
    float getSourceLevel (int source) const { return active ? sourceLevel[source] : 0.0f; }

    // Where this note's (left-chain) envelopes are, for the GUI's envelope displays.
    // stage: 0 attack, 1 decay, 2 sustain, 3 release. progress: 0..1 within that stage.
    struct EnvView { float level = 0, progress = 0; int stage = 0; };
    uint32_t getStartOrder() const { return startOrder; }
    EnvView getEnvView (bool filter) const
    {
        const auto& p = filter ? shownFilterEnv : shownAmpEnv;
        const double sr = sampleRate > 0 ? sampleRate : 48000.0;
        EnvView v;
        v.level = filter ? lastFilterLevel : lastAmpLevel;
        if (released)
        {
            v.stage = 3;
            v.progress = std::clamp ((float) (samplesSinceOff / sr) / std::max (0.001f, p.release), 0.0f, 1.0f);
        }
        else
        {
            const auto t = (float) (samplesSinceOn / sr);
            if (t < p.attack)                { v.stage = 0; v.progress = t / std::max (0.001f, p.attack); }
            else if (t < p.attack + p.decay) { v.stage = 1; v.progress = (t - p.attack) / std::max (0.001f, p.decay); }
            else                             { v.stage = 2; v.progress = 0.5f; }
        }
        return v;
    }
    // Adds samples [start, start + numSamples) of this voice to outL / outR (outR null: mono, the average).
    void render (float* outL, float* outR, int start, int numSamples)
    {
        declickFade = std::exp (-1.0f / (0.003f * (float) sampleRate));
        if (! active)
        {
            renderDeclickTail (outL, outR, start, start + numSamples);
            return;
        }

        const auto& s = settings;
        const double sr = sampleRate;
        updateEnvelopes();   // so knob moves affect held notes too
        const float bendPosition = globals.bend[1] + (noteChannel != 1 ? globals.bend[(size_t) noteChannel] : 0.0f);
        bendSemis = s.bendRange * bendPosition;
        // 1.4.15: CHROMATIC, SCALE and ARP (1.6.0) bend in whole steps (taken on the sample the wheel's message arrives:
        // Polyphony cuts the block there). SMOOTH is the old path, untouched.
        if (s.bendMode != 0)
        {
            const int range = (int) std::lround (s.bendRange);
            const uint16_t mask = s.bendMode == 1 ? (uint16_t) 0x0FFF : s.bendMode == 2 ? globals.scaleMask : globals.chordMask;
            bendStep = scales::scaleStep (bendSemis, activeNote, range, mask, bendStep, 0.1f);
            bendSemis = (float) bendStep;
        }

        // Per-block constants -------------------------------------------------------------
        const bool link = s.link;
        const float sideSign[2] { -0.5f, 0.5f };                        // L goes down, R goes up
        float detuneSemis[2], filterSemis[2];
        for (int c = 0; c < 2; ++c)
        {
            detuneSemis[c] = link ? 0.0f : sideSign[c] * s.stDetuneCents / 100.0f;
            filterSemis[c] = link ? 0.0f : sideSign[c] * s.stFilterSemis;
        }
        const float lfoOffset[2] { 0.0f, link ? 0.0f : s.stLfoPhase };
        const float driftSemis = s.stDrift * 0.12f;                     // up to +-12 cents

        double oscRatio[3];
        for (int i = 0; i < 3; ++i)
            oscRatio[i] = std::exp2 ((double) s.octave[i] + (double) s.detune[i] / 12.0);

        // Stacks (0.12.0): each oscillator plays stack[i] mini-oscillators, detuned evenly across
        // SPREAD cents (centred on the oscillator's pitch) and read at evenly spaced phase offsets
        // (PHASE 1 = spread over a whole cycle). A stack of 1 is the plain oscillator, bit for bit.
        // Gain 1/sqrt(n): detuned copies add up in power, so the level stays about the same.
        int stackSize[3];
        double miniRatio[3][maxStack];
        double miniPhase[3][maxStack];
        double miniOctaves[3][maxStack];   // each mini's offset in octaves at SPREAD (for LFO > Spread)
        float stackGain[3];
        bool stackPanOn[3];
        float stackPan[2][3][maxStack];   // [side][oscillator][copy]
        bool morphOn[3];
        float miniMorph[3][maxStack];     // each copy's offset from MORPH (FAN)
        for (int i = 0; i < 3; ++i)
        {
            const int n = stackSize[i] = std::clamp (s.stack[i], 1, maxStack);
            stackGain[i] = n == 1 ? 1.0f : 1.0f / std::sqrt ((float) n);
            for (int k = 0; k < maxStack; ++k)
            {
                const double position = n == 1 ? 0.0 : (double) k / (double) (n - 1) - 0.5;   // -0.5..0.5
                miniOctaves[i][k] = position * (double) s.spreadCents[i] / 1200.0;
                miniRatio[i][k] = n == 1 ? oscRatio[i]
                                         : oscRatio[i] * std::exp2 (miniOctaves[i][k]);
                miniPhase[i][k] = n == 1 ? 0.0 : (double) s.phaseSpread[i] * (double) k / (double) n;
            }
            // Stereo stacks (0.37.0): copy k sits at pan position -1 (lowest, left) .. +1 (highest, right).
            // Left gain 1 - w * pos, right gain 1 + w * pos: L + R is the same for every copy, so the mono
            // sum is unchanged. w follows SPREAD (full from 10 cents): copies at the same pitch (a PHASE-only
            // stack) stay centred, since panning them apart would put part of the tone only in the sides.
            // Ignored with LINK (identical sides) and on a single oscillator.
            const float w = (link || n < 2) ? 0.0f
                          : s.stackStereo[i] * std::clamp (s.spreadCents[i] / 10.0f, 0.0f, 1.0f);
            stackPanOn[i] = w > 0.0001f;
            for (int k = 0; k < maxStack; ++k)
            {
                const float pos = n < 2 ? 0.0f : 2.0f * (float) k / (float) (n - 1) - 1.0f;
                stackPan[0][i][k] = 1.0f - w * pos;
                stackPan[1][i][k] = 1.0f + w * pos;
            }
            // Morph (1.4.11): Triangle / Saw / Square reshape toward the next wave. Off (the old waves, bit for bit)
            // unless MORPH is up or the matrix routes to Morph; Pulse has PW instead. FAN spreads a stack's copies
            // across the morph, centred on it like SPREAD's pitches: copy k gets MORPH + FAN x (k / (n - 1) - 0.5).
            morphOn[i] = s.wave[i] != Wave::pulse && (s.morph[i] > 0.0f || s.dstOn[mod::morph]);
            for (int k = 0; k < maxStack; ++k)
                miniMorph[i][k] = n == 1 ? 0.0f : s.morphFan[i] * ((float) k / (float) (n - 1) - 0.5f);
            // Unused mini-oscillators follow the first one, so raising STACK mid-note starts them in step.
            for (auto& ch : chains)
                for (int k = n; k < maxStack; ++k)
                    ch.osc[i][k].phase = ch.osc[i][0].phase;
        }

        const double glideCoeff = s.glide > 0.0005f ? 1.0 - std::exp (-1.0 / (s.glide * 0.35 * sr)) : 1.0;
        const float k = 4.0f * s.emphasis;
        // Pressure is smoothed (~15 ms) because MIDI sends it in coarse 0..127 steps.
        // Velocity, applied per block so the VELOCITY knobs also affect held notes.
        //   loudness:    soft notes are quieter; how much depends on velAmp
        //   filter env:  soft notes get less filter contour (darker); harder = brighter
        const float velocityGain = 1.0f - s.velAmp * (1.0f - noteVelocity);
        const float velCoeff = 1.0f - std::exp (-1.0f / (0.005f * (float) sr));   // ~5 ms (MONO velocity changes)
        // LFO DELAY (0.21.0): the LFO's depth fades in over lfoDelay seconds after the note starts.
        const bool lfoFading = s.lfoDelay > 0.005f;
        const double lfoFadeSamples = (double) s.lfoDelay * sr;
        // LOW MONO (0.21.0): ~10 ms fades of the 32' / 16' oscillators; skipped while fully on.
        const float lowCoeff = 1.0f - std::exp (-1.0f / (0.010f * (float) sr));
        const bool lowOsc[3] { s.octave[0] < 0, s.octave[1] < 0, s.octave[2] < 0 };
        const float lowSplitG = filters::HighPass12::coefficient (lowSplitHz, sr);
        const float contourScale = 1.0f - s.velFilterEnv * (1.0f - noteVelocity);

        // High-pass: bypassed entirely at its 20 Hz minimum, so older presets are bit-identical.
        const bool hpOn = s.hpCutoff > 20.5f;
        const float hpG = hpOn ? filters::HighPass12::coefficient (s.hpCutoff, sr) : 0.0f;

        // Level followers for the voice monitor: instant rise, ~80 ms fall (like a meter).
        const float levelFall = std::exp (-1.0f / (0.08f * (float) sr));

        const float pressureCoeff = 1.0f - std::exp (-1.0f / (0.015f * (float) sr));
        // 0.33.2: 30 ms (was 5): a touch strip sends a step every ~20-50 ms, 1/63 of the strip (0.19 st on a
        // +-12 st preset); 5 ms left an audible staircase, 30 ms turns the steps into one ramp.
        const float ribbonCoeff = 1.0f - std::exp (-1.0f / (0.030f * (float) sr));
        // 0.33.2: vibrato hold. While the ribbon moves and it bends the pitch (a Ribbon > Pitch route), the pitch
        // vibratos (LFO 1, wheel, pressure / LFO 2, matrix Vib 1 / Vib 2) fade out in ~50 ms and return over ~0.3 s
        // once the finger stops: a 5 Hz vibrato is faster than a slow slide, so it made the slide stall or reverse.
        const bool holdVibrato = s.anyRoute && s.route[mod::ribbon][mod::pitch] != 0.0f && globals.ribbonMoving;
        const float holdOutCoeff = 1.0f - std::exp (-1.0f / (0.015f * (float) sr));
        const float holdInCoeff  = 1.0f - std::exp (-1.0f / (0.100f * (float) sr));
        const float atVibratoInc = twoPi * s.lfo2Rate / (float) sr;      // LFO 2 (5.5 Hz until 0.27.0)
        const float keyOctaves = s.keyTrack;                              // 1.0 = filter follows the keyboard 1:1

        // Pan law for note ping: moving a voice to one side folds the other chain into it.
        float gLL = 1, gRL = 0, gLR = 0, gRR = 1;   // gXY = gain from chain X to output Y
        if (pan < 0) { const float q = -pan; gLL = 1 - q + q * 0.707f; gRL = q * 0.707f; gRR = 1 - q; }
        if (pan > 0) { const float q =  pan; gRR = 1 - q + q * 0.707f; gLR = q * 0.707f; gLL = 1 - q; }

        for (int n = start; n < start + numSamples; ++n)
        {
            currentNote += ((double) targetNote - currentNote) * glideCoeff;
            velGainNow += (velocityGain - velGainNow) * velCoeff;
            const float lfoFade = lfoFading ? (float) std::min (1.0, (double) samplesSinceOn / lfoFadeSamples) : 1.0f;
            const bool lowFading = lowGain != 1.0f || lowTarget != 1.0f;
            if (lowFading)
            {
                lowGain += (lowTarget - lowGain) * lowCoeff;
                if (std::abs (lowGain - lowTarget) < 1.0e-5f) lowGain = lowTarget;
            }
            const float driftShared = chains[0].drift.process (sr);
            const float driftOther  = chains[1].drift.process (sr);
            const float noiseShared = chains[0].noise.process();
            const float noiseOther  = chains[1].noise.process();

            // Aftertouch for this sample, smoothed toward the routed target.
            pressure += (pressureTarget - pressure) * pressureCoeff;
            const float p = pressure;
            if (s.anyRoute) ribbonNow += (globals.ribbon - ribbonNow) * ribbonCoeff;   // 0.33.0 / 0.33.2: ~30 ms ramp
            if (holdVibrato)          vibHold -= vibHold * holdOutCoeff;
            else if (vibHold != 1.0f) { vibHold += (1.0f - vibHold) * holdInCoeff; if (vibHold > 0.99999f) vibHold = 1.0f; }
            const float lfo2Val = lfo2Value (s.lfo2Shape);                            // LFO 2 (0.27.0)
            const float atVibrato = lfo2Val * s.atVibrato * p;                        // semitones
            atVibratoPhase += s.dstOn[mod::lfo2Rate] ? atVibratoInc * lfo2IncMul : atVibratoInc;
            if (atVibratoPhase >= twoPi) atVibratoPhase -= twoPi;
            const float atSpreadSemis  = link ? 0.0f : s.atSpread * p * 0.30f;      // up to 30 cents apart
            const float atSpreadFilter = link ? 0.0f : s.atSpread * p * 12.0f;      // up to 12 st apart
            const float driveGain = 0.6f + 3.0f * std::min (1.5f, s.drive + s.atDrive * p);
            const float atGain = 1.0f + s.atAmp * p;                                 // up to +6 dB
            const float keyPos = std::clamp ((float) (currentNote - 60.0) / 48.0f, -1.0f, 1.0f);   // +-4 octaves

            float sideOut[2];
            for (int c = 0; c < 2; ++c)
            {
                auto& ch = chains[c];
                const bool useOwn = (c == 1 && ! link);
                // 0.28.0: with L/R LFO RATE the right side reads its own, faster-running LFO clock
                float lfoVal = (c == 1 && ! link && s.stLfoRate != 0.0f) ? lfoRight.read (s.lfoShape, lfoOffset[c], lfoSeed[c])
                                                                         : lfo.read (s.lfoShape, lfoOffset[c], lfoSeed[c]);
                const float drift = useOwn ? driftOther : driftShared;
                const float noise = useOwn ? noiseOther : noiseShared;

                // Contours (computed first: the filter contour can also drive pitch)
                const float fEnv = ch.filterEnv.next();
                const float aEnv = ch.ampEnv.next();
                if (c == 0) { lastFilterLevel = fEnv; lastAmpLevel = aEnv; }
                // Click watch (test tool): the loudness contour must never jump. A correct
                // envelope moves at most ~1/48 per sample (a 1 ms attack at 48 kHz).
                maxAmpJump = std::max (maxAmpJump, std::abs (aEnv - prevAmpEnv[c]));
                prevAmpEnv[c] = aEnv;

                // Modulation matrix (0.27.0): the new routes, summed per destination (G). Legacy
                // routes keep their own terms below. Nothing here runs without a new route, so
                // older sounds take exactly the old path.
                float G[mod::numDst] {};
                if (s.anyRoute)
                {
                    float sv[mod::numSrc] { lfoVal * lfoFade, lfo2Val, globals.modWheel, p, noteVelocity, fEnv, aEnv, keyPos, ribbonNow };
                    if (s.dstOn[mod::lfo1Amt])   // LFO 1 amt scales everything LFO 1 does, old routes too
                    {
                        float m = 1.0f;
                        for (int r = 0; r < mod::numSrc; ++r) m += s.route[r][mod::lfo1Amt] * sv[r];
                        lfoVal *= std::max (0.0f, m);
                        sv[mod::lfo1] = lfoVal * lfoFade;
                    }
                    for (int d = 0; d < mod::numDst; ++d)
                        if (s.dstOn[d])
                            for (int r = 0; r < mod::numSrc; ++r) G[d] += s.route[r][d] * sv[r];
                    if (c == 0)
                    {
                        lfo1RateMul = s.dstOn[mod::lfo1Rate] ? std::exp2 (2.0f * G[mod::lfo1Rate]) : 1.0f;   // +-2 octaves
                        lfo2IncMul  = s.dstOn[mod::lfo2Rate] ? std::exp2 (2.0f * G[mod::lfo2Rate]) : 1.0f;
                    }
                }
                if (c == 0)   // the sources as they are now, for the matrix panel's activity bars
                {
                    const float now[mod::numSrc] { lfoVal * lfoFade, lfo2Val, globals.modWheel, p, noteVelocity, fEnv, aEnv, keyPos,
                                                   s.anyRoute ? ribbonNow : globals.ribbon };
                    std::copy (std::begin (now), std::end (now), std::begin (sourceNow));
                }

                // Pitch. "Contour > Pitch" makes the note start high and fall with the filter
                // contour: the classic analog kick / tom / zap.
                double semis = s.pitchEnv * fEnv
                                   + currentNote + bendSemis + detuneSemis[c] + drift * driftSemis
                                   + lfoVal * (s.lfoPitch * lfoFade + globals.modWheel * s.wheelVib) * vibHold   // wheel: Vib 1 amount (0.27.0); hold 0.33.2
                                   + atVibrato * vibHold + sideSign[c] * atSpreadSemis
                                   + s.atPitch * 2.0f * p;                   // press to bend (0.11.0)
                if (s.anyRoute)
                    semis += G[mod::pitch] * 12.0f + (lfoVal * G[mod::vib1] + lfo2Val * G[mod::vib2]) * vibHold
                           + (link ? 0.0f : sideSign[c] * G[mod::lr] * 0.30f);
                const double hz = 440.0 * std::exp2 ((semis - 69.0) / 12.0);

                // Oscillators + mixer
                float pwShift = s.lfoPw * 0.4f * lfoVal * lfoFade;          // PWM (0.11.0)
                // 0.25.0: the filter contour and key pressure move the width too (skipped at 0, so
                // the plain path stays bit-identical).
                if (s.envPw != 0.0f) pwShift += s.envPw * 0.4f * fEnv;
                if (s.atPw != 0.0f)  pwShift += s.atPw * 0.4f * p;
                if (s.dstOn[mod::pw]) pwShift += G[mod::pw] * 0.4f;
                // LFO > Spread (0.21.0): the stacks breathe, 0..2x SPREAD; each side reads the LFO at
                // its own stereo phase. Skipped at 0, so the plain path is bit-identical.
                const bool spreadMod = s.lfoSpread > 0.0001f || s.dstOn[mod::spread];
                const double spreadScale = spreadMod ? std::max (0.0, 1.0 + (double) (s.lfoSpread * lfoVal * lfoFade)
                                                                        + (double) G[mod::spread]) : 1.0;
                float mixed = noise * s.noise;
                float source[4] { 0.0f, 0.0f, 0.0f, mixed };   // each source alone, for the mixer's meters (1.7.0)
                float lowMixed = 0.0f;   // LOW MONO while fading: the 32' / 16' oscillators, crossed over below
                for (int i = 0; i < 3; ++i)
                {
                    // Pulse width (0.24.0); PW L/R moves the sides apart (L narrower, R wider).
                    // At 0 (or LINK) it is exactly the knob's width.
                    const float pulseW = (link || s.stPw == 0.0f) ? s.pw[i]
                                       : std::clamp (s.pw[i] + sideSign[c] * s.stPw, 0.05f, 0.95f);
                    const float morphNow = morphOn[i] ? s.morph[i] + (s.dstOn[mod::morph] ? G[mod::morph] : 0.0f) : 0.0f;
                    float sum = 0.0f;
                    for (int m = 0; m < stackSize[i]; ++m)   // silent oscillators still run: keep phase moving
                    {
                        const double ratio = (spreadMod && stackSize[i] > 1) ? oscRatio[i] * std::exp2 (miniOctaves[i][m] * spreadScale)
                                                                             : miniRatio[i][m];
                        const float morphV = morphOn[i] ? std::clamp (morphNow + miniMorph[i][m], 0.0f, 1.0f) : -1.0f;
                        const float v = ch.osc[i][m].process (s.wave[i], hz * ratio, sr, pwShift, miniPhase[i][m], pulseW, morphV);
                        sum += stackPanOn[i] ? v * stackPan[c][i][m] : v;
                    }
                    // Osc 1/2 (0.31.0): osc 1 x (1 + G), osc 2 x (1 - G), each 0..2. Each side reads its own
                    // LFO phase, so LFO 1 with STEREO LFO PHASE 180 crossfades the two layers in opposite
                    // directions per side (an auto-pan of the layers whose mono sum stays the same).
                    if (s.dstOn[mod::oscMix] && i < 2)
                        sum *= std::clamp (1.0f + (i == 0 ? G[mod::oscMix] : -G[mod::oscMix]), 0.0f, 2.0f);
                    if (s.mix[i] > 0.0001f)
                    {
                        source[i] = sum * stackGain[i] * s.mix[i] * (lowFading && lowOsc[i] ? lowGain : 1.0f);
                        if (lowFading && lowOsc[i]) lowMixed += sum * stackGain[i] * s.mix[i];
                        else                        mixed    += sum * stackGain[i] * s.mix[i];
                    }
                }
                if (lowFading)   // keep everything above the split; fade only the low end
                {
                    const float high = ch.lowSplit.process (lowMixed, lowSplitG);
                    mixed += lowGain * lowMixed + (1.0f - lowGain) * high;
                }

                // Filter: cutoff * 2^(contour + keyboard + LFO + stereo offset), all in octaves
                float octaves = s.contour * 6.0f * fEnv * contourScale
                                    + keyOctaves * (float) (currentNote - 60.0) / 12.0f
                                    + s.lfoFilter * 3.0f * lfoVal * lfoFade
                                    + filterSemis[c] / 12.0f
                                    + s.atFilter * 3.0f * p
                                    + sideSign[c] * atSpreadFilter / 12.0f;
                float emphNow = s.emphasis, kNow = k, driveNow = driveGain;
                if (s.anyRoute)
                {
                    octaves += G[mod::cutoff] * 3.0f + (link ? 0.0f : sideSign[c] * G[mod::lr]);
                    if (s.dstOn[mod::envAmt])   // scales how far the filter contour opens
                        octaves += s.contour * 6.0f * fEnv * contourScale * (std::max (0.0f, 1.0f + G[mod::envAmt]) - 1.0f);
                    if (s.dstOn[mod::emph]) { emphNow = std::clamp (s.emphasis + 0.5f * G[mod::emph], 0.0f, 1.0f); kNow = 4.0f * emphNow; }
                    if (s.dstOn[mod::drive])
                        driveNow = 0.6f + 3.0f * std::clamp (s.drive + s.atDrive * p + G[mod::drive], 0.0f, 1.5f);
                }
                const float cutoffHz = s.cutoff * std::exp2 (octaves);
                float y = s.slope12 ? ch.filter12.process (mixed * driveNow * 0.5f, cutoffHz, emphNow, sr)
                        : s.vintage ? ch.filterV.process (mixed * driveNow * 0.5f, cutoffHz, kNow, sr)
                                    : ch.filter.process (mixed * driveNow * 0.5f, cutoffHz, kNow, sr);
                if (hpOn)
                    y = ch.highPass.process (y, hpG);

                // Amp: contour, velocity, tremolo
                const float trem = 1.0f - s.lfoAmp * lfoFade * 0.5f * (1.0f - lfoVal);
                y *= aEnv * velGainNow * trem * atGain * 0.35f;
                if (s.dstOn[mod::loud]) y *= std::max (0.0f, 1.0f + G[mod::loud]);
                sideOut[c] = y;
                chainLevel[c] = std::max (std::abs (y), chainLevel[c] * levelFall);
                const float loudness = aEnv * velGainNow;
                for (int i = 0; i < 4; ++i)   // (both sides into one meter; the fall is per sample, so once a side)
                    sourceLevel[i] = std::max (std::abs (source[i]) * loudness, c == 0 ? sourceLevel[i] * levelFall : sourceLevel[i]);
            }

            const double lfoHz = s.dstOn[mod::lfo1Rate] ? (double) (s.lfoRate * lfo1RateMul) : (double) s.lfoRate;
            // 0.28.1: above 0 the right clock runs faster, below 0 the left one (never with LINK).
            // At 0 both multipliers are exactly 1, so lfoRight stays equal to lfo.
            const double offset = link ? 0.0 : (double) s.stLfoRate;
            lfo.advance (lfoHz * (offset < 0.0 ? 1.0 - offset : 1.0), sr);
            lfoRight.advance (lfoHz * (offset > 0.0 ? 1.0 + offset : 1.0), sr);
            samplesSinceOn += 1;
            if (released) samplesSinceOff += 1;

            const float l = sideOut[0] * gLL + sideOut[1] * gRL + declick[0];
            const float r = sideOut[0] * gLR + sideOut[1] * gRR + declick[1];
            emitted (l, r);
            if (outR != nullptr) { outL[n] += l; outR[n] += r; }
            else                 { outL[n] += 0.5f * (l + r); }

            if (! chains[0].ampEnv.isActive() && ! chains[1].ampEnv.isActive())
            {
                prevAmpEnv[0] = prevAmpEnv[1] = 0.0f;
                active = false;
                renderDeclickTail (outL, outR, n + 1, start + numSamples);
                break;
            }
        }
    }

private:
    bool softRetrigger = false, keepEnvelopes = false;   // VOICE MODE (0.21.0)
    float lowGain = 1.0f, lowTarget = 1.0f;              // LOW MONO (0.21.0)
    float velGainNow = 1.0f;                             // smoothed velocity loudness (0.21.0)

    struct Chain
    {
        Oscillator osc[3][maxStack];   // [oscillator][mini-oscillator] (stacks, 0.12.0)
        filters::Ladder24 filter;
        filters::SynthLowPass12 filter12;   // used instead of the ladder when Filter Slope = 12 dB
        filters::VintageLadder24 filterV; // used when Filter Slope = 24 dB Vintage (0.34.0)
        filters::HighPass12 highPass;
        filters::HighPass12 lowSplit;     // LOW MONO crossover (0.22.0)
        Contour filterEnv, ampEnv;
        filters::SlowDrift drift;
        Noise noise;
    };

    // Two things reshape the envelope times per note:
    //  - velocity: harder hits shorten both attacks (by up to 90% at full velocity)
    //  - envelope offset: the right chain's times are stretched (up to 4x), so the two sides
    //    bloom and fade at different speeds
    void updateEnvelopes()
    {
        // Once the key is released the times stay as they were (0.10.0; Contour keeps its release speed anyway).
        if (released)
            return;

        const auto& s = settings;
        float attackScale = 1.0f - 0.9f * s.velAttack * noteVelocity;
        if (s.dstOn[mod::attack])   // 0.27.0: wheel, pressure and key position can speed attacks up too
        {
            const float sv[mod::numSrc] { 0, 0, globals.modWheel, pressure, noteVelocity, 0, 0,
                                          std::clamp ((float) (currentNote - 60.0) / 48.0f, -1.0f, 1.0f), globals.ribbon };
            for (int r = 0; r < mod::numSrc; ++r)
                if (s.route[r][mod::attack] != 0.0f)
                    attackScale *= std::max (0.05f, 1.0f - 0.9f * s.route[r][mod::attack] * sv[r]);
        }
        const float stretch = s.link ? 1.0f : 1.0f + 3.0f * s.stEnv;
        auto shaped = [attackScale] (ContourTimes p, float timeStretch)
        {
            p.attack = std::max (0.001f, p.attack * attackScale) * timeStretch;
            p.decay *= timeStretch;
            p.release *= timeStretch;
            return p;
        };
        shownFilterEnv = shaped (s.filterEnv, 1.0f);
        shownAmpEnv = shaped (s.ampEnv, 1.0f);
        chains[0].filterEnv.setTimes (shownFilterEnv);
        chains[0].ampEnv.setTimes (shownAmpEnv);
        chains[1].filterEnv.setTimes (shaped (s.filterEnv, stretch));
        chains[1].ampEnv.setTimes (shaped (s.ampEnv, stretch));
    }

    const Settings& settings;
    Globals& globals;
    filters::Xorshift32 rng;

    Chain chains[2];
    Lfo lfo;
    Lfo lfoRight;   // 0.28.0: the right side's LFO 1 clock (L/R LFO RATE); in step with lfo at 0
    uint32_t lfoSeed[2] {};

    int targetNote = 60;
    double currentNote = 60;
    float bendSemis = 0, noteVelocity = 1, pan = 0;
    static constexpr int noBendStep = 1000;
    int bendStep = noBendStep;   // the wheel's current step in CHROMATIC / SCALE (1.4.15)
    int noteChannel = 1;   // the MIDI channel this voice's note came on

    // Envelope tracking for the GUI (left chain).
    ContourTimes shownFilterEnv, shownAmpEnv;   // effective times incl. velocity
    double samplesSinceOn = 0, samplesSinceOff = 0;
    bool released = false;
    uint32_t startOrder = 0;
    double sampleRate = 44100.0;
    bool active = false, keyIsDown = false;
    int activeNote = -1;
    float lastFilterLevel = 0, lastAmpLevel = 0;
    float prevAmpEnv[2] {};

    // Declick for stolen voices (see stopNote): an offset that fades to 0 in ~3 ms.
    float declick[2] {}, prevOut[2] {}, declickFade = 0.993f;
    bool checkNextStep = false;

    // Called with every output sample: fades the declick and watches the step right after a
    // hard stop (the test tool's click check; 0.35 = the voice's output scale).
    void emitted (float l, float r)
    {
        if (checkNextStep)
        {
            maxAmpJump = std::max ({ maxAmpJump, std::abs (l - prevOut[0]) / 0.35f, std::abs (r - prevOut[1]) / 0.35f });
            checkNextStep = false;
        }
        prevOut[0] = l;
        prevOut[1] = r;
        for (auto& d : declick)
            d = std::abs (d) < 1.0e-6f ? 0.0f : d * declickFade;
    }

    // A silent voice still plays out its declick fade.
    void renderDeclickTail (float* outL, float* outR, int from, int to)
    {
        for (int n = from; n < to; ++n)
        {
            if (declick[0] == 0.0f && declick[1] == 0.0f && ! checkNextStep)
            {
                prevOut[0] = prevOut[1] = 0.0f;
                return;
            }
            const float l = declick[0], r = declick[1];
            emitted (l, r);
            if (outR != nullptr) { outL[n] += l; outR[n] += r; }
            else                 { outL[n] += 0.5f * (l + r); }
        }
    }

public:
    // Largest sample-to-sample step of the loudness contour since the last call (test tool).
    float takeMaxAmpJump() { const float j = maxAmpJump; maxAmpJump = 0.0f; return j; }

private:
    float maxAmpJump = 0.0f;
    float sourceLevel[4] {};  // the same per mixer source (1.7.0)
    float chainLevel[2] {};   // peak-follower output level of the L and R chains (voice monitor)
    float pressureTarget = 0, pressure = 0, atVibratoPhase = 0;
    float lfo1RateMul = 1.0f, lfo2IncMul = 1.0f;   // matrix rate routes (0.27.0)
    float ribbonNow = 0.0f;                          // smoothed ribbon (0.33.0)
    float vibHold = 1.0f;                            // pitch-vibrato gain while the ribbon slides (0.33.2)
    float sourceNow[mod::numSrc] {};               // the matrix sources' current values (GUI)

    // LFO 2 (0.27.0): runs on atVibratoPhase (radians; restarts with each note). Sine is exactly
    // the old pressure vibrato; the others start at 0 and rise too.
    float lfo2Value (int shape) const
    {
        if (shape == 0) return std::sin (atVibratoPhase);
        float t = atVibratoPhase / twoPi + 0.25f;   // a quarter cycle in: 0 and rising, like the sine
        if (t >= 1.0f) t -= 1.0f;
        switch (shape)
        {
            case 1:  return 1.0f - 4.0f * std::abs (t - 0.5f);
            case 2:  return t < 0.75f && t >= 0.25f ? 1.0f : -1.0f;
            default: return t < 0.75f ? 2.0f * t - 0.5f : 2.0f * t - 2.5f;
        }
    }

public:
    // The modulation sources' values right now (left chain), for the matrix panel.
    const float* getSourceView() const { return sourceNow; }
};

} // namespace mug
