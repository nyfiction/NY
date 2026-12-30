// The bass voice (0.29.0): one monophonic voice that plays notes with a length, unlike the drum
// voices' one-shot hits. SYNTH mode or SAMPLE mode, like a drum voice.
//
//   SYNTH : oscillator (sine / triangle / saw / square, band-limited) + an optional second one
//           detuned (Reese) -> drive; plus a sine one octave down (sub), which since 0.41.0 skips
//           the drive and the filter: a clean, steady low end under the driven / filtered sound
//           (it still follows the amp envelope, the compressor and the kick duck)
//   SAMPLE: a pitched sample. The sample may hold several zones (the library's markers), each with
//           its own root note; a note plays the zone whose root is nearest (equally near zones take
//           turns, chosen by the note's song position, so it is deterministic)
//   then  : filter (low-pass = 4-pole ladder; band/high-pass = state-variable) with its own
//           envelope (instant attack, decay) and the LFO -> amp envelope (ADSR) x velocity
//           -> DYNAMICS (0.34.0): compressor, then the kick duck -> level -> pan -> the bass output
//
// Dynamics (0.34.0):
//   - Compressor: THRESHOLD (-40..0 dB; 0 = off). Fixed inside: ratio 4:1, 6 dB soft knee, peak detector
//     with 2 ms attack (10 ms let each note's start through ~15 dB too loud with full make-up) and 100 ms release, and automatic make-up gain (the gain reduction a 0 dB signal
//     would get), so a full-level note keeps its level and quieter parts come up: denser, not quieter.
//   - Kick duck: DUCK (0..1). Every kick (drum voice 1) pulls the bass down by DUCK x 20 dB x the kick's
//     velocity: a 3 ms slope down, then back up with a 45 ms time constant (about 150 ms to recover),
//     like a side-chained compressor, but on the kick's exact sample (Jung knows when it plays).
//   Both off = the code is skipped: bit-identical to 0.33.0.
//
// Notes: noteOn (pitch as a MIDI note number, velocity, length in samples, glide). After the
// length the note is released (the amp envelope's release). A note with glide while the previous
// one still sounds is legato: the pitch slides there (time constant GLIDE) without restarting
// the envelopes or the sample - a fretless slide. Any other new note restarts, and the previous one
// fades out over 3 ms (two note slots, as in DrumVoice), so nothing clicks.
//
// Determinism (identical playback and offline bounce): the envelopes and glide advance per sample
// from the note's start, the filter and LFO update every 32 samples of SONG POSITION (as the drum
// voices), and the free LFO's phase is a function of the song position.
//
// 0.101.0, SamplePlay: in SAMPLE mode the notes are played by NY's shared library SamplePlay
// (sampleplay::BassInstrument = this voice's sample playback as it was in 0.100.0, the same statements: picking the
// zone, reading it, glide, bend, LFO to pitch, the modelled vibrato, the amp envelope and velocity, the start ramp, the
// 3 ms retrigger fade). The library only plays notes; everything else stays here and runs on its mono output, in the
// same order as before: drive, filter (with its envelope and the LFO), the LOW and mid bands, the compressor, the kick
// duck, level and pan. The owner's decision (option B): drive and the filter now act after the amp envelope and on the
// summed note slots (one filter for the sample notes instead of one per slot); with drive 0 and the filter open the
// sound is unchanged bit for bit (tested: golden renders before / after). SYNTH mode is entirely Jung's, unchanged.
//
// No JUCE dependency, no allocation.

#pragma once

#include <cmath>
#include "Velocity.h"
#include "DSP.h"
#include "ModMatrix.h"
#include "SampleData.h"
#include "ZoneKinds.h"
#include "VoiceSettings.h"
#include <SamplePlay/BassInstrument.h>

namespace jung
{
enum class BassWave { sine = 0, triangle, saw, square };

struct BassSettings
{
    VoiceMode mode = VoiceMode::synth;
    float levelDb = -8.0f;
    float pan = 0.0f;
    float tuneSemis = 0.0f;
    float glideMs = 60.0f;          // slide time constant for legato (glide) notes
    float velSens = 0.4f;
    float velPush = 0.0f;   // 1.8.0: the VELOCITY knob (Velocity.h)

    // Synth mode
    BassWave wave = BassWave::sine;
    float detuneCents = 0.0f;       // > 0: a second oscillator this much higher (Reese)
    float subLevel = 0.0f;          // a sine one octave down, 0..1
    float drive = 0.0f;             // 0..1 (both modes)

    // Filter (both modes)
    FilterType filterType = FilterType::lowPass;
    float cutoffHz = 20000.0f;
    float resonance = 0.0f;
    float filterEnvOct = 0.0f;      // the filter envelope opens the cutoff by this many octaves
    float filterDecayMs = 200.0f;

    // Amp envelope (both modes)
    float attackMs = 2.0f;
    float decayMs = 400.0f;         // to the sustain level
    float sustain = 0.8f;           // 0..1
    float releaseMs = 60.0f;

    // LFO
    LfoShape lfoShape = LfoShape::sine;
    float lfoRateHz = 2.0f;
    float lfoSyncBeats = 0.0f;      // > 0: one cycle per this many quarter notes
    float lfoToCutoff = 0.0f;       // octaves, -4..4
    float lfoToPitch = 0.0f;        // semitones, 0..2 (vibrato)

    // Dynamics (0.34.0)
    float compThresholdDb = 0.0f;   // 0 = compressor off
    float duckAmount = 0.0f;        // 0 = no ducking; 1 = up to 20 dB at full kick velocity
    // 0.64.0: a modelled finger vibrato (after the owner's fretless takes: ~4.5 Hz, +-20..45 c) on notes of a beat or
    // more: it starts 150 ms after the pluck and fades in over 200 ms. 0 = off.
    float vibratoCents = 0.0f;
    // 0.70.0: a mid EQ band (peaking, Q 0.9) on the bass, after the filter and before the compressor. 0 dB = off (skipped).
    float midGainDb = 0.0f;
    float midFreqHz = 800.0f;
    // 0.114.0: a second band of the same kind after it: the panel's HiMID (the band above is LoMID). 0 dB = off (skipped).
    float hiMidGainDb = 0.0f;
    float hiMidFreqHz = 1500.0f;
    // 0.99.0: a LOW band before the mid band: a low shelf (slope 1) or a bell (Q 1.0), the user's choice. 0 dB = off (skipped).
    float lowGainDb = 0.0f;
    float lowFreqHz = 120.0f;
    bool lowBell = false;
};

class BassVoice
{
public:
    static constexpr int lfoVoiceIndex = 8;   // the S&H hash of the bass LFO (drum voices are 0..7)

    BassVoice() { instrument.setSettings (playSettings); }   // 0.101.0: the instrument reads this voice's playSettings
    BassVoice (const BassVoice&) = delete;
    BassVoice& operator= (const BassVoice&) = delete;


    void prepare (float sampleRate)
    {
        sr = sampleRate;
        for (auto& s : slots)
            s.reset();
        retriggerFade = std::max (1, (int) (0.003f * sr));
        needTick = snapGains = true;
        lastPitch = -1.0f;
        compEnv = 0.0f;
        eq.prepare();   // 0.116.0: the EQ bands (ToneCore): their state and coefficients for this sample rate
        kickSample = noKick;
        instrument.prepare (sampleRate);   // 0.101.0
        instrument.setSettings (playSettings);
        sampleLadder.reset();
        sampleSvf.reset();
        sampleFilterEnv = 1.0f;
        sampleCurrent = false;
    }

    // A kick (drum voice 1) at song position `sample` with this velocity: the duck starts there.
    void kickAt (int64_t sample, float velocity)
    {
        kickSample = sample;
        kickVelocity = std::clamp (velocity, 0.0f, 1.0f);
    }

    // The duck's gain at song position t (1 = none): 3 ms down, then back with a 45 ms time constant.
    float duckGain (int64_t t) const
    {
        if (settings == nullptr || settings->duckAmount <= 0.0f || kickSample == noKick || t < kickSample)
            return 1.0f;
        const float depthDb = settings->duckAmount * maxDuckDb * kickVelocity;
        const float dt = (float) (t - kickSample) / sr;
        const float shape = dt < duckFall ? dt / duckFall : std::exp (-(dt - duckFall) / duckTau);
        return shape < 1.0e-4f ? 1.0f : dsp::dbToGain (-depthDb * shape);
    }

    void setSettings (const BassSettings& s) { settings = &s; }
    void setSample (const SampleData* s)
    {
        sample = s;
        if (s != nullptr && ! s->bassViewReady)   // published samples have it (SampleManager); a test's own SampleData not
            const_cast<SampleData*> (s)->buildBassView();
        instrument.setSample (s != nullptr ? &s->bassView : nullptr);
    }
    void setMasterPush (float push) { masterPush = push; }   // 1.9.0: MASTER VELOCITY, for the notes from now on
    // 1.11.0 (JungBass): DUCK's gain for each sample of the next render (from its first one), instead of Jung's own kicks;
    // nullptr = the kicks.
    void setDuckCurve (const float* gains) { duckCurve = gains; }
    void setPitchBend (float semitones)
    {
        bendSemis = semitones;
        instrument.setPitchBend (semitones);
    }

    bool isActive() const { return slots[0].active || slots[1].active || instrument.isActive(); }
    float currentPitch() const
    {
        if (sampleCurrent)
            return instrument.currentPitch();
        return slots[current].active ? slots[current].pitch : lastPitch;
    }

    // The zone a note plays (0.29.0: the nearest root; equal ones take turns by the note's song position `when`).
    // 0.63.0: zones may carry an articulation (0 plain, 1 vibrato). A long note (sustained) takes the nearest vibrato
    // zone, a short one the nearest plain zone, if that zone is at most maxExtraShift semitones farther than the nearest
    // zone of any kind (else the nearest of any kind: a short G2 plays the vibrato G2, not a plain D2 shifted up 5).
    // 0.72.0: a sample may set its own reach (library.json "articulationReach"); maxExtraShift is the default. Up to
    // maxZones zones (0.72.0: was 32, which left the top notes of 0.69.0's 43- and 49-zone basses out).
    static constexpr float maxExtraShift = 2.0f;
    static constexpr int maxZones = 256;   // 0.89.0: was 128 (the owner's Sample Cutter fretless has 132 zones)
    // 0.89.0, zone scheme 2 (Engine/ZoneKinds.h): with kinds, an ordinary note plays only long / short / vibrato zones:
    // held = the root's held kind (the tags follow the kinds), short = "short"; the reach rule as before. A note asking for
    // a special kind (fall, rise, slide, harmonic, chord: Groove lane "Bk") plays the nearest zone of that kind, if the
    // sample has one; else it plays as an ordinary note. Without kinds: exactly as before.
    static int pickZone (const SampleData& smp, float note, bool sustained, int64_t when, int kind = zonekind::none,
                         int chordInterval = 0)   // 0.91.0: a chord of this interval (semitones) where the sample has one
    {
        // 0.101.0: SamplePlay's pick::jungBass is this rule, moved there unchanged (its tests compare it with this
        // function's 0.100.0 code on 24 000 random picks). A published sample has its view; else (the sample editor's
        // map, tests) one is made here, off the audio thread.
        static_assert (maxZones == sampleplay::pick::maxZones && maxExtraShift == sampleplay::pick::maxExtraShift);
        if (smp.bassViewReady)
            return sampleplay::pick::jungBass (smp.bassView, note, sustained, when, kind, chordInterval);
        const auto view = smp.makeBassView();
        return sampleplay::pick::jungBass (view, note, sustained, when, kind, chordInterval);
    }

    // 0.73.0: a late-caught note (a key pressed a few ms after its step) takes over the note that is ringing, even one whose
    // release just began: new pitch at once, new length, no new attack. False if nothing is ringing (then play a note).
    bool takeOver (float note, float velocity, int length)
    {
        if (settings == nullptr)
            return false;
        if (sampleCurrent)   // 0.101.0: a sample note: the instrument takes it over (the same rule)
        {
            syncPlaySettings();
            if (! instrument.takeOver (note, velocity, length))
                return false;
            lastPitch = note;
            needTick = true;
            return true;
        }
        auto& cur = slots[current];
        if (! cur.active || cur.fadeLeft >= 0)
            return false;
        cur.pitch = cur.target = note;
        cur.remaining = std::max (1, length);
        cur.velocityGain = 1.0f - settings->velSens * (1.0f - std::clamp (velocity, 0.0f, 1.0f) * std::clamp (velocity, 0.0f, 1.0f));
        if (cur.releasing)
        {
            cur.releasing = false;
            cur.stage = Slot::Stage::decay;
        }
        lastPitch = note;
        pushGain = velocity::bassGain (velocity, velocity::together (settings->velPush, masterPush));
        needTick = true;
        return true;
    }

    // A note: `note` is a MIDI note number (69 = A 440 Hz) before Tune; `length` in samples.
    // sustained (0.63.0): a long note (a beat or more): a sample with plain / vibrato zones plays a vibrato take
    // (a short note a plain one), when one is near enough (see Slot::startSample).
    // forcedZone (0.76.0, the sample editor's audition): play that zone of a zoned sample, whatever the note.
    void noteOn (float note, float velocity, int length, bool glide, const Timeline& when, bool sustained = false, int forcedZone = -1,
                 int kind = -1,   // 0.89.0: a zone kind the note asks for (zonekind::fall..chord), -1 = an ordinary note
                 int chordInterval = 0)   // 0.91.0
    {
        if (settings == nullptr)
            return;
        const bool isSample = settings->mode == VoiceMode::sample;
        if (isSample && (sample == nullptr || sample->numFrames <= 0))
            return;
        pushGain = velocity::bassGain (velocity, velocity::together (settings->velPush, masterPush));   // 1.8.0: heard from this note on (the level ramps there)
        if (! isActive())
        {
            snapGains = true;
            compEnv = 0.0f;   // the compressor starts fresh with the bass (no history from the last phrase)
            eq.resetState();        // and the EQ bands (0.70.0 / 0.99.0 / 0.114.0; ToneCore since 0.116.0)
            sampleLadder.reset();   // and the sample notes' filter (0.101.0)
            sampleSvf.reset();
        }

        if (isSample)   // 0.101.0: the sample notes are played by SamplePlay's bass instrument
        {
            for (auto& sl : slots)   // a synth note still sounding (the mode was switched) fades out, as a retrigger did
                if (sl.active)
                    sl.startFade (retriggerFade);
            syncPlaySettings();
            if (instrument.noteOn (note, velocity, length, glide, toPlay (when), sustained, forcedZone, kind, chordInterval))
            {
                sampleFilterEnv = 1.0f;   // a new note restarts the filter envelope (a legato one keeps it running)
                sampleCurrent = true;
                lastPitch = note;
                needTick = true;
            }
            else if (instrument.isCurrentActive())
                lastPitch = note;   // legato: the sounding note slides there
            return;
        }
        if (instrument.isActive())   // a sample note still sounding (the mode was switched): fades out
            instrument.stopNow();
        sampleCurrent = false;

        auto& cur = slots[current];
        const float v = std::clamp (velocity, 0.0f, 1.0f);
        if (glide && cur.active && ! cur.releasing && cur.fadeLeft < 0)
        {
            // Legato: slide to the new pitch, keep the envelopes and the sample running.
            cur.target = note;
            cur.remaining = std::max (1, length);
            cur.velocityGain = gainForVelocity (v);
            cur.longNote = sustained;
            lastPitch = note;
            return;
        }

        const float from = cur.active ? cur.pitch : (glide && lastPitch > 0.0f ? lastPitch : note);
        if (cur.active)
            cur.startFade (retriggerFade);
        current ^= 1;
        auto& s = slots[current];
        s.reset();
        s.active = true;
        s.pitch = glide ? from : note;
        s.target = note;
        s.remaining = std::max (1, length);
        s.velocityGain = gainForVelocity (v);
        s.attackLevel = 0.0f;
        s.stage = Slot::Stage::attack;
        s.hitSample = when.sample;
        s.longNote = sustained;
        lastPitch = note;
        needTick = true;
    }

    // Releases the sounding note now (a pattern stopped, Hold mode's keys were released).
    void release()
    {
        for (auto& s : slots)
            if (s.active && ! s.releasing)
                s.beginRelease();
        instrument.release();
    }

    // Silence at once (transport stop, prepare).
    void stopNow()
    {
        for (auto& s : slots)
            if (s.active)
                s.startFade (retriggerFade);
        instrument.stopNow();
    }

    // Adds the voice to left/right. `tl` = song position of left[0].
    // 0.101.0: sample notes come from SamplePlay's bass instrument (rendered first into a mono scratch buffer, up to
    // scratchSize frames at a time); then, per sample and in the old order, drive and the filter (on its summed output),
    // the synth notes (unchanged), the bands, compressor, duck, level / pan. It stops where the bass falls silent.
    void render (float* left, float* right, int numSamples, const Timeline& tl)
    {
        if (numSamples <= 0 || settings == nullptr || ! isActive())
            return;
        syncPlaySettings();
        for (int done = 0; done < numSamples;)
        {
            const int n = std::min (numSamples - done, scratchSize);
            auto part = tl;
            if (done > 0)   // only for host blocks over scratchSize frames
            {
                part.sample += done;
                part.ppq += done * tl.bpm / (60.0 * sr);
            }
            if (! renderPart (left + done, right + done, n, part, duckCurve != nullptr ? duckCurve + done : nullptr))
                return;   // the bass fell silent
            done += n;
        }
    }

private:
    // One stretch of up to scratchSize frames; false when the bass fell silent inside it (nothing more to do).
    bool renderPart (float* left, float* right, int numSamples, const Timeline& tl, const float* curve)
    {
        const auto& st = *settings;
        const float attack = std::max (1.0f, st.attackMs * 0.001f * sr);
        const float decayK = dsp::decayCoeffTau (st.decayMs / 6.9f, sr);      // ~ -60 dB toward sustain in decayMs
        const float releaseK = dsp::decayCoeff60 (st.releaseMs, sr);
        const float filterK = dsp::decayCoeffTau (st.filterDecayMs / 6.9f, sr);
        const float glideK = st.glideMs <= 0.5f ? 0.0f : dsp::decayCoeffTau (st.glideMs, sr);
        const float sustain = std::clamp (st.sustain, 0.0f, 1.0f);
        const bool compOn = st.compThresholdDb < -0.05f;   // the reader gives exactly 0 / 0 when off
        const bool duckOn = st.duckAmount > 0.0f;
        const auto eqOn = tonecore::BassEq::on (eqSettings (st));   // a band at exactly 0 dB is skipped (the reader gives 0 when off)
        const float compAttack = dsp::decayCoeffTau (compAttackMs, sr), compRelease = dsp::decayCoeffTau (compReleaseMs, sr);
        const float makeupDb = -st.compThresholdDb * (1.0f - 1.0f / compRatio);

        // 0.101.0: the sample notes, played by the instrument (it stops after the frame where it falls silent).
        int sampleFrames = 0;
        if (instrument.isActive())
        {
            std::fill (scratch.begin(), scratch.begin() + numSamples, 0.0f);
            sampleFrames = instrument.render (scratch.data(), numSamples, toPlay (tl));
        }
        const bool sampleGoesOn = instrument.isActive();

        for (int n = 0; n < numSamples; ++n)
        {
            const int64_t t = tl.sample + n;
            // the instrument still sounds after frame n (it stopped after frame sampleFrames - 1)
            const bool sampleOn = sampleGoesOn || n < sampleFrames - 1;
            sampleCurrentOn = sampleCurrent && (sampleGoesOn ? instrument.isCurrentActive() : n < sampleFrames);
            if (needTick || ((t % mod::controlInterval) + mod::controlInterval) % mod::controlInterval == 0)
                tick (tl, n);

            float l = 0.0f;
            if (n < sampleFrames)
            {
                // Drive and the filter (+ its envelope) on the instrument's output (option B: after the amp envelope).
                float x = dsp::drive (scratch[(size_t) n], st.drive);
                if (sampleCurrentOn)
                    sampleFilterEnv *= filterK;
                if (! bypass)
                {
                    if (st.filterType == FilterType::lowPass)
                        x = sampleLadder.process (x);
                    else
                    {
                        const auto f = sampleSvf.process (x);
                        x = st.filterType == FilterType::bandPass ? f.band : f.high;
                    }
                }
                l += x;
            }
            for (auto& s : slots)   // the synth notes (unchanged)
            {
                if (! s.active)
                    continue;
                // Pitch (glide toward the target).
                if (s.pitch != s.target)
                {
                    s.pitch = glideK <= 0.0f ? s.target : s.target + (s.pitch - s.target) * glideK;
                    if (std::abs (s.pitch - s.target) < 1.0e-4f)
                        s.pitch = s.target;
                }
                const float semis = s.pitch + st.tuneSemis + bendSemis + lfoPitch + s.vibSemis;

                // Amp envelope.
                float amp;
                switch (s.stage)
                {
                    case Slot::Stage::attack:
                        s.level += (1.0f - s.attackLevel) / attack;
                        if (s.level >= 1.0f) { s.level = 1.0f; s.stage = Slot::Stage::decay; }
                        break;
                    case Slot::Stage::decay:
                        s.level = sustain + (s.level - sustain) * decayK;
                        break;
                    case Slot::Stage::release:
                        s.level *= releaseK;
                        break;
                }
                amp = s.level;
                if (! s.releasing && --s.remaining <= 0)
                    s.beginRelease();

                // Source.
                float x = s.nextOsc (st, semis, sr);
                const float sub = s.nextSub (st, semis, sr);   // clean (0.41.0)
                x = dsp::drive (x, st.drive);

                // Filter (+ its envelope).
                s.filterEnv *= filterK;
                if (! bypass)
                {
                    if (st.filterType == FilterType::lowPass)
                        x = s.ladder.process (x);
                    else
                    {
                        const auto f = s.svf.process (x);
                        x = st.filterType == FilterType::bandPass ? f.band : f.high;
                    }
                }
                x += sub;   // the clean sub joins here, after the drive and the filter

                float gain = amp * s.velocityGain;
                if (s.age < 16)   // a 16-sample ramp: no click even when a sample starts loud
                    gain *= (float) (s.age + 1) / 16.0f;
                ++s.age;
                if (s.fadeLeft >= 0)
                {
                    gain *= (float) s.fadeLeft / (float) s.fadeLength;
                    if (--s.fadeLeft < 0)
                        s.finish();
                }
                else if (s.stage == Slot::Stage::release && s.level < 1.0e-4f)
                    s.finish();
                l += x * gain;
            }
            if (eqOn.any())   // LOW, LoMID, HiMID (0.99.0, 0.70.0, 0.114.0; ToneCore's code since 0.116.0)
                l = eq.process (l, eqOn);
            if (compOn)
                l = compress (l, st.compThresholdDb, makeupDb, compAttack, compRelease);
            if (duckOn)
                l *= curve != nullptr ? curve[n] : duckGain (t);
            gainL += stepL;
            gainR += stepR;
            left[n] += l * gainL;
            right[n] += l * gainR;
            if (! sampleOn && ! slots[0].active && ! slots[1].active)
                return false;
        }
        return true;
    }

    // The instrument's settings and time (SamplePlay's own shapes; the same values).
    void syncPlaySettings()
    {
        const auto& st = *settings;
        playSettings.tuneSemis = st.tuneSemis;
        playSettings.glideMs = st.glideMs;
        playSettings.velSens = st.velSens;
        playSettings.attackMs = st.attackMs;
        playSettings.decayMs = st.decayMs;
        playSettings.sustain = st.sustain;
        playSettings.releaseMs = st.releaseMs;
        playSettings.lfoShape = (sampleplay::LfoShape) (int) st.lfoShape;
        playSettings.lfoRateHz = st.lfoRateHz;
        playSettings.lfoSyncBeats = st.lfoSyncBeats;
        playSettings.lfoToPitch = st.lfoToPitch;
        playSettings.vibratoCents = st.vibratoCents;
    }
    static sampleplay::Timeline toPlay (const Timeline& t) { return { t.sample, t.ppq, t.bpm, t.sampleRate }; }

    const float* duckCurve = nullptr;
    static constexpr float compRatio = 4.0f, compKneeDb = 6.0f, compAttackMs = 2.0f, compReleaseMs = 100.0f;
    static constexpr float maxDuckDb = 20.0f, duckFall = 0.003f, duckTau = 0.045f;
    static constexpr int64_t noKick = INT64_MIN;

    // One sample through the compressor (peak detector, soft knee, make-up gain).
    float compress (float x, float thresholdDb, float makeupDb, float attackK, float releaseK)
    {
        const float a = std::abs (x);
        compEnv = a + (compEnv - a) * (a > compEnv ? attackK : releaseK);
        const float over = 20.0f * std::log10 (std::max (compEnv, 1.0e-6f)) - thresholdDb;
        const float slope = 1.0f / compRatio - 1.0f;
        float reductionDb = 0.0f;
        if (over >= compKneeDb * 0.5f)
            reductionDb = slope * over;
        else if (over > -compKneeDb * 0.5f)
            reductionDb = slope * (over + compKneeDb * 0.5f) * (over + compKneeDb * 0.5f) / (2.0f * compKneeDb);
        return x * dsp::dbToGain (reductionDb + makeupDb);
    }

    static float midiToHz (float note) { return 440.0f * std::exp2 ((note - 69.0f) / 12.0f); }
    float gainForVelocity (float v) const { return 1.0f - settings->velSens * (1.0f - v * v); }

    // Control rate: LFO, filter cutoff (with its envelope), level/pan ramps.
    void tick (const Timeline& tl, int offset)
    {
        const auto& st = *settings;
        const int64_t t = tl.sample + offset;
        float lfo = 0.0f;
        if (st.lfoToCutoff != 0.0f || st.lfoToPitch != 0.0f)
        {
            const double beatsPerSample = tl.bpm / (60.0 * sr);
            const double phase = st.lfoSyncBeats > 0.0f ? (tl.ppq + offset * beatsPerSample) / st.lfoSyncBeats
                                                        : (double) t * st.lfoRateHz / sr;
            lfo = mod::lfoValue (st.lfoShape, phase, lfoVoiceIndex);
        }
        lfoPitch = lfo * st.lfoToPitch;

        // The EQ bands' coefficients (ToneCore since 0.116.0), recomputed only when their controls move.
        eq.update (eqSettings (st), sr);

        // 0.64.0: the finger vibrato, a closed form of the time since each note's pluck (any block size gives the same).
        for (auto& slot : slots)
        {
            slot.vibSemis = 0.0f;
            if (st.vibratoCents <= 0.0f || ! slot.active || ! slot.longNote || slot.recordedVibrato)
                continue;
            const double d = (double) (t - slot.hitSample) / sr - vibDelay;
            if (d <= 0.0)
                continue;
            const uint64_t h = (uint64_t) slot.hitSample * 0x9E3779B97F4A7C15ull;
            const double spread = (double) ((h >> 40) & 0xFFFF) / 65535.0 * 2.0 - 1.0;   // -1..1, per note
            const double rate = vibRateHz * (1.0 + 0.12 * spread);
            const double amp = st.vibratoCents / 100.0 * std::min (1.0, d / vibFadeIn);
            slot.vibSemis = (float) (amp * std::sin (2.0 * 3.14159265358979323846 * rate * d));
        }

        const auto& s = slots[current];
        const float env = sampleCurrent ? (sampleCurrentOn ? sampleFilterEnv : 0.0f) : (s.active ? s.filterEnv : 0.0f);   // 0.101.0
        const float octaves = st.filterEnvOct * env + lfo * st.lfoToCutoff;
        const float cutoff = std::clamp (st.cutoffHz * std::exp2 (octaves), 20.0f, 20000.0f);
        bypass = (st.filterType == FilterType::lowPass && cutoff >= 19999.0f && st.resonance <= 0.0f)
              || (st.filterType == FilterType::highPass && cutoff <= 20.001f);
        if (! bypass)
        {
            for (auto& slot : slots)
            {
                slot.ladder.setCoeffs (cutoff, st.resonance, sr);
                slot.svf.setCoeffs (cutoff, st.resonance, sr);
            }
            sampleLadder.setCoeffs (cutoff, st.resonance, sr);   // 0.101.0: the sample notes' one filter
            sampleSvf.setCoeffs (cutoff, st.resonance, sr);
        }

        const float level = dsp::dbToGain (st.levelDb) * pushGain;
        const float angle = (std::clamp (st.pan, -1.0f, 1.0f) + 1.0f) * 0.25f * dsp::pi;
        const float targetL = level * std::cos (angle) * 1.41421356f;
        const float targetR = level * std::sin (angle) * 1.41421356f;
        if (snapGains)
        {
            gainL = targetL;
            gainR = targetR;
            stepL = stepR = 0.0f;
            snapGains = false;
        }
        else
        {
            const int64_t phase = ((t % mod::controlInterval) + mod::controlInterval) % mod::controlInterval;
            const float steps = (float) (mod::controlInterval - phase);
            stepL = (targetL - gainL) / steps;
            stepR = (targetR - gainR) / steps;
        }
        needTick = false;
    }

    struct Slot
    {
        enum class Stage { attack, decay, release };

        bool active = false, releasing = false;
        Stage stage = Stage::attack;
        float pitch = 0.0f, target = 0.0f;
        float level = 0.0f, attackLevel = 0.0f, filterEnv = 1.0f, velocityGain = 1.0f;
        int remaining = 0, age = 0, fadeLeft = -1, fadeLength = 1;
        int64_t hitSample = 0;
        bool longNote = false;   // 0.64.0: a note of a beat or more (the modelled vibrato)
        float vibSemis = 0.0f;
        bool recordedVibrato = false;   // the zone is a vibrato take: no modelled vibrato on top
        double phase1 = 0.0, phase2 = 0.0, phaseSub = 0.0;
        dsp::Ladder ladder;
        dsp::Svf svf;

        void reset()
        {
            active = releasing = false;
            stage = Stage::attack;
            level = attackLevel = 0.0f;
            filterEnv = 1.0f;
            remaining = age = 0;
            fadeLeft = -1;
            longNote = recordedVibrato = false;
            vibSemis = 0.0f;
            phase1 = phase2 = phaseSub = 0.0;
            ladder.reset();
            svf.reset();
        }

        void startFade (int samples)
        {
            fadeLength = std::max (1, samples);
            if (fadeLeft < 0 || fadeLeft > fadeLength)
                fadeLeft = fadeLength;
        }

        void beginRelease()
        {
            releasing = true;
            stage = Stage::release;
        }

        void finish() { active = false; }

        // PolyBLEP: removes the step discontinuity's aliasing (t = phase 0..1, dt = increment).
        static float blep (double t, double dt)
        {
            if (t < dt) { t /= dt; return (float) (t + t - t * t - 1.0); }
            if (t > 1.0 - dt) { t = (t - 1.0) / dt; return (float) (t * t + t + t + 1.0); }
            return 0.0f;
        }

        static float wave (BassWave w, double ph, double dt)
        {
            switch (w)
            {
                case BassWave::sine:     return std::sin ((float) (ph * 6.283185307179586));
                case BassWave::triangle: return (float) (ph < 0.5 ? 4.0 * ph - 1.0 : 3.0 - 4.0 * ph);
                case BassWave::saw:      return (float) (2.0 * ph - 1.0) - blep (ph, dt);
                case BassWave::square:
                {
                    float v = ph < 0.5 ? 1.0f : -1.0f;
                    v += blep (ph, dt);
                    v -= blep (std::fmod (ph + 0.5, 1.0), dt);
                    return v;
                }
            }
            return 0.0f;
        }

        float nextOsc (const BassSettings& st, float semis, float sr)
        {
            const double f = 440.0 * std::exp2 ((semis - 69.0) / 12.0);
            const double dt = f / sr;
            float y = wave (st.wave, phase1, dt);
            phase1 += dt;
            phase1 -= std::floor (phase1);
            if (st.detuneCents > 0.0f)
            {
                const double dt2 = dt * std::exp2 (st.detuneCents / 1200.0);
                y = 0.62f * (y + wave (st.wave, phase2, dt2));
                phase2 += dt2;
                phase2 -= std::floor (phase2);
            }
            return y;
        }

        // The sub (0.41.0: added after the drive and the filter, so it stays a clean sine).
        float nextSub (const BassSettings& st, float semis, float sr)
        {
            if (st.subLevel <= 0.0f)
                return 0.0f;
            const double dt = 440.0 * std::exp2 ((semis - 69.0) / 12.0) / sr;
            const float y = st.subLevel * std::sin ((float) (phaseSub * 6.283185307179586));
            phaseSub += dt * 0.5;
            phaseSub -= std::floor (phaseSub);
            return y;
        }
    };

    float sr = 48000.0f;
    static constexpr double vibDelay = 0.15, vibFadeIn = 0.2, vibRateHz = 4.5;   // 0.64.0
    const BassSettings* settings = nullptr;
    const SampleData* sample = nullptr;
    Slot slots[2];
    int current = 0;
    int retriggerFade = 144;
    float bendSemis = 0.0f, lfoPitch = 0.0f, lastPitch = -1.0f;
    float compEnv = 0.0f;                            // the compressor's detector (0.34.0)
    tonecore::BassEq eq;                              // LOW, LoMID, HiMID (0.99.0 / 0.70.0 / 0.114.0; ToneCore 0.116.0)
    static tonecore::EqSettings eqSettings (const BassSettings& b)
    {
        return { b.lowGainDb, b.lowFreqHz, b.lowBell, b.midGainDb, b.midFreqHz, b.hiMidGainDb, b.hiMidFreqHz };
    }
    // 0.101.0: the sample notes: SamplePlay's bass instrument, its settings, its output and its one filter
    sampleplay::BassInstrument instrument;
    sampleplay::BassPlaySettings playSettings;
    static constexpr int scratchSize = 8192;
    std::array<float, (size_t) scratchSize> scratch {};
    dsp::Ladder sampleLadder;
    dsp::Svf sampleSvf;
    float sampleFilterEnv = 1.0f;
    bool sampleCurrent = false;     // the newest note is a sample note (the instrument's)
    bool sampleCurrentOn = false;   // and it sounds (at the sample being processed)
    int64_t kickSample = noKick;                     // the last kick, for the duck
    float kickVelocity = 0.0f;
    bool needTick = true, snapGains = true, bypass = true;
    float masterPush = 0.0f;
    float pushGain = 1.0f;   // 1.8.0: VELOCITY
    float gainL = 1.0f, gainR = 1.0f, stepL = 0.0f, stepR = 0.0f;
};
} // namespace jung
