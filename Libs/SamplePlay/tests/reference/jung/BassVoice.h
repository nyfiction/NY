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
// No JUCE dependency, no allocation.

#pragma once

#include <cmath>
#include "DSP.h"
#include "ModMatrix.h"
#include "SampleData.h"
#include "ZoneKinds.h"
#include "VoiceSettings.h"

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
    // 0.99.0: a LOW band before the mid band: a low shelf (slope 1) or a bell (Q 1.0), the user's choice. 0 dB = off (skipped).
    float lowGainDb = 0.0f;
    float lowFreqHz = 120.0f;
    bool lowBell = false;
};

class BassVoice
{
public:
    static constexpr int lfoVoiceIndex = 8;   // the S&H hash of the bass LFO (drum voices are 0..7)

    ~BassVoice() { for (auto& s : slots) s.releaseSample(); }

    void prepare (float sampleRate)
    {
        sr = sampleRate;
        for (auto& s : slots)
            s.reset();
        retriggerFade = std::max (1, (int) (0.003f * sr));
        needTick = snapGains = true;
        lastPitch = -1.0f;
        compEnv = 0.0f;
        midZ1 = midZ2 = 0.0f;
        midGainNow = 0.0f;   // recompute the mid band's coefficients for this sample rate
        lowZ1 = lowZ2 = 0.0f;
        lowGainNow = 0.0f;   // and the low band's (0.99.0)
        kickSample = noKick;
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
    void setSample (const SampleData* s) { sample = s; }
    void setPitchBend (float semitones) { bendSemis = semitones; }

    bool isActive() const { return slots[0].active || slots[1].active; }
    float currentPitch() const { return slots[current].active ? slots[current].pitch : lastPitch; }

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
        const int zones = std::min ((int) smp.markers.size(), maxZones);
        const bool kinded = smp.hasKinds();
        std::array<int, maxZones> candidates {};
        auto turn = [&] (int count) { return candidates[(size_t) (((uint64_t) (when / 64) * 0x9E3779B97F4A7C15ull >> 40) % (uint64_t) std::max (1, count))]; };
        if (kinded && zonekind::isSpecial (kind))
        {
            auto intervalOf = [&] (int z) { return z < (int) smp.chordNotes.size() && smp.chordNotes[(size_t) z][0] >= 0
                                                       ? smp.chordNotes[(size_t) z][1] - smp.chordNotes[(size_t) z][0] : 0; };
            bool anyInterval = kind == zonekind::chord && chordInterval > 0;
            if (anyInterval)
            {
                anyInterval = false;
                for (int z = 0; z < zones && ! anyInterval; ++z)
                    anyInterval = smp.kinds[(size_t) z] == kind && intervalOf (z) == chordInterval;
            }
            auto fits = [&] (int z) { return smp.kinds[(size_t) z] == kind && (! anyInterval || intervalOf (z) == chordInterval); };
            float best = 1.0e9f;
            for (int z = 0; z < zones; ++z)
                if (fits (z))
                    best = std::min (best, std::abs ((float) smp.roots[(size_t) z] - note));
            if (best < 1.0e8f)
            {
                int count = 0;
                for (int z = 0; z < zones; ++z)
                    if (fits (z) && std::abs (std::abs ((float) smp.roots[(size_t) z] - note) - best) <= 0.01f)
                        candidates[(size_t) count++] = z;
                return turn (count);
            }
        }
        // ordinary zones: with kinds, long / short / vibrato only (all zones if a sample has none of them)
        bool anyOrdinary = ! kinded;
        for (int z = 0; kinded && z < zones && ! anyOrdinary; ++z)
            anyOrdinary = smp.kinds[(size_t) z] >= 0 && ! zonekind::isSpecial (smp.kinds[(size_t) z]);
        auto usable = [&] (int z) { return ! kinded || ! anyOrdinary || (smp.kinds[(size_t) z] >= 0 && ! zonekind::isSpecial (smp.kinds[(size_t) z])); };
        const bool tagged = (int) smp.articulations.size() >= zones;
        const int wanted = sustained ? 1 : 0;
        auto isWanted = [&] (int z)
        {
            if (kinded && anyOrdinary)
                return sustained ? (tagged && smp.articulations[(size_t) z] == 1) : smp.kinds[(size_t) z] == zonekind::shortNote;
            return tagged && smp.articulations[(size_t) z] == wanted;
        };
        float nearest = 1.0e9f, nearestWanted = 1.0e9f;
        for (int z = 0; z < zones; ++z)
        {
            if (! usable (z))
                continue;
            const float d = std::abs ((float) smp.roots[(size_t) z] - note);
            nearest = std::min (nearest, d);
            if (isWanted (z))
                nearestWanted = std::min (nearestWanted, d);
        }
        const bool useWanted = nearestWanted < 1.0e8f && nearestWanted <= nearest + (smp.articulationReach > 0.0f ? smp.articulationReach : maxExtraShift);
        const float best = useWanted ? nearestWanted : nearest;
        int count = 0;
        for (int z = 0; z < zones; ++z)
        {
            if (! usable (z))
                continue;
            const float d = std::abs ((float) smp.roots[(size_t) z] - note);
            if (std::abs (d - best) <= 0.01f && (! useWanted || isWanted (z)))
                candidates[(size_t) count++] = z;
        }
        return turn (count);
    }

    // 0.73.0: a late-caught note (a key pressed a few ms after its step) takes over the note that is ringing, even one whose
    // release just began: new pitch at once, new length, no new attack. False if nothing is ringing (then play a note).
    bool takeOver (float note, float velocity, int length)
    {
        if (settings == nullptr)
            return false;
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
        if (! isActive())
        {
            snapGains = true;
            compEnv = 0.0f;   // the compressor starts fresh with the bass (no history from the last phrase)
            midZ1 = midZ2 = 0.0f;   // and the mid band (0.70.0)
            lowZ1 = lowZ2 = 0.0f;   // and the low band (0.99.0)
        }

        auto& cur = slots[current];
        const float v = std::clamp (velocity, 0.0f, 1.0f);
        if (glide && cur.active && ! cur.releasing && cur.fadeLeft < 0 && cur.isSample == isSample)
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
        s.isSample = isSample;
        s.pitch = glide ? from : note;
        s.target = note;
        s.remaining = std::max (1, length);
        s.velocityGain = gainForVelocity (v);
        s.attackLevel = 0.0f;
        s.stage = Slot::Stage::attack;
        s.hitSample = when.sample;
        s.longNote = sustained;
        if (isSample && ! s.startSample (sample, note, sr, when.sample, sustained, forcedZone, kind, chordInterval))
        {
            s.active = false;
            return;
        }
        lastPitch = note;
        needTick = true;
    }

    // Releases the sounding note now (a pattern stopped, Hold mode's keys were released).
    void release()
    {
        for (auto& s : slots)
            if (s.active && ! s.releasing)
                s.beginRelease();
    }

    // Silence at once (transport stop, prepare).
    void stopNow()
    {
        for (auto& s : slots)
            if (s.active)
                s.startFade (retriggerFade);
    }

    // Adds the voice to left/right. `tl` = song position of left[0].
    void render (float* left, float* right, int numSamples, const Timeline& tl)
    {
        if (numSamples <= 0 || settings == nullptr || ! isActive())
            return;
        const auto& st = *settings;
        const float attack = std::max (1.0f, st.attackMs * 0.001f * sr);
        const float decayK = dsp::decayCoeffTau (st.decayMs / 6.9f, sr);      // ~ -60 dB toward sustain in decayMs
        const float releaseK = dsp::decayCoeff60 (st.releaseMs, sr);
        const float filterK = dsp::decayCoeffTau (st.filterDecayMs / 6.9f, sr);
        const float glideK = st.glideMs <= 0.5f ? 0.0f : dsp::decayCoeffTau (st.glideMs, sr);
        const float sustain = std::clamp (st.sustain, 0.0f, 1.0f);
        const bool compOn = st.compThresholdDb < -0.05f;   // the reader gives exactly 0 / 0 when off
        const bool duckOn = st.duckAmount > 0.0f;
        const bool midOn = st.midGainDb != 0.0f;   // the reader gives exactly 0 when off
        const bool lowOn = st.lowGainDb != 0.0f;   // 0.99.0: likewise
        const float compAttack = dsp::decayCoeffTau (compAttackMs, sr), compRelease = dsp::decayCoeffTau (compReleaseMs, sr);
        const float makeupDb = -st.compThresholdDb * (1.0f - 1.0f / compRatio);

        for (int n = 0; n < numSamples; ++n)
        {
            const int64_t t = tl.sample + n;
            if (needTick || ((t % mod::controlInterval) + mod::controlInterval) % mod::controlInterval == 0)
                tick (tl, n);

            float l = 0.0f, r = 0.0f;
            for (auto& s : slots)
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
                float x = s.isSample ? s.nextSample (semis, sr) : s.nextOsc (st, semis, sr);
                const float sub = s.isSample ? 0.0f : s.nextSub (st, semis, sr);   // clean (0.41.0)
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
                else if ((s.stage == Slot::Stage::release && s.level < 1.0e-4f) || (s.isSample && s.data == nullptr))
                    s.finish();
                l += x * gain;
            }
            if (lowOn)   // 0.99.0: the low band (shelf or bell), before the mid band
            {
                const float y = lowB0 * l + lowZ1;
                lowZ1 = lowB1 * l - lowA1 * y + lowZ2;
                lowZ2 = lowB2 * l - lowA2 * y;
                l = y;
            }
            if (midOn)   // 0.70.0: the mid band (transposed direct form II)
            {
                const float y = midB0 * l + midZ1;
                midZ1 = midB1 * l - midA1 * y + midZ2;
                midZ2 = midB2 * l - midA2 * y;
                l = y;
            }
            if (compOn)
                l = compress (l, st.compThresholdDb, makeupDb, compAttack, compRelease);
            if (duckOn)
                l *= duckGain (t);
            gainL += stepL;
            gainR += stepR;
            left[n] += l * gainL;
            right[n] += l * gainR;
            if (! isActive())
                break;
        }
    }

private:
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

        // 0.70.0: the mid band's coefficients (RBJ peaking EQ), recomputed only when its knobs move.
        if (st.midGainDb != 0.0f && (st.midGainDb != midGainNow || st.midFreqHz != midFreqNow))
        {
            midGainNow = st.midGainDb;
            midFreqNow = st.midFreqHz;
            const double A = std::pow (10.0, midGainNow / 40.0);
            const double w = 2.0 * 3.14159265358979323846 * std::clamp ((double) midFreqNow, 20.0, 0.45 * sr) / sr;
            const double alpha = std::sin (w) / (2.0 * midQ);
            const double a0 = 1.0 + alpha / A;
            midB0 = (float) ((1.0 + alpha * A) / a0);
            midB1 = (float) (-2.0 * std::cos (w) / a0);
            midB2 = (float) ((1.0 - alpha * A) / a0);
            midA1 = midB1;
            midA2 = (float) ((1.0 - alpha / A) / a0);
        }

        // 0.99.0: the low band's coefficients (RBJ low shelf, slope 1, or peaking EQ, Q 1.0), only when its controls move.
        if (st.lowGainDb != 0.0f && (st.lowGainDb != lowGainNow || st.lowFreqHz != lowFreqNow || st.lowBell != lowBellNow))
        {
            lowGainNow = st.lowGainDb;
            lowFreqNow = st.lowFreqHz;
            lowBellNow = st.lowBell;
            const double A = std::pow (10.0, lowGainNow / 40.0);
            const double w = 2.0 * 3.14159265358979323846 * std::clamp ((double) lowFreqNow, 20.0, 0.45 * sr) / sr;
            const double cw = std::cos (w), sw = std::sin (w);
            double b0, b1, b2, a0, a1, a2;
            if (lowBellNow)
            {
                const double alpha = sw / (2.0 * lowQ);
                b0 = 1.0 + alpha * A; b1 = -2.0 * cw; b2 = 1.0 - alpha * A;
                a0 = 1.0 + alpha / A; a1 = -2.0 * cw; a2 = 1.0 - alpha / A;
            }
            else
            {
                const double alpha = sw / 2.0 * std::sqrt (2.0);   // shelf slope S = 1
                const double sA = 2.0 * std::sqrt (A) * alpha;
                b0 = A * ((A + 1.0) - (A - 1.0) * cw + sA);
                b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw);
                b2 = A * ((A + 1.0) - (A - 1.0) * cw - sA);
                a0 = (A + 1.0) + (A - 1.0) * cw + sA;
                a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw);
                a2 = (A + 1.0) + (A - 1.0) * cw - sA;
            }
            lowB0 = (float) (b0 / a0); lowB1 = (float) (b1 / a0); lowB2 = (float) (b2 / a0);
            lowA1 = (float) (a1 / a0); lowA2 = (float) (a2 / a0);
        }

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
        const float octaves = st.filterEnvOct * (s.active ? s.filterEnv : 0.0f) + lfo * st.lfoToCutoff;
        const float cutoff = std::clamp (st.cutoffHz * std::exp2 (octaves), 20.0f, 20000.0f);
        bypass = (st.filterType == FilterType::lowPass && cutoff >= 19999.0f && st.resonance <= 0.0f)
              || (st.filterType == FilterType::highPass && cutoff <= 20.001f);
        if (! bypass)
            for (auto& slot : slots)
            {
                slot.ladder.setCoeffs (cutoff, st.resonance, sr);
                slot.svf.setCoeffs (cutoff, st.resonance, sr);
            }

        const float level = dsp::dbToGain (st.levelDb);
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

        bool active = false, isSample = false, releasing = false;
        Stage stage = Stage::attack;
        float pitch = 0.0f, target = 0.0f;
        float level = 0.0f, attackLevel = 0.0f, filterEnv = 1.0f, velocityGain = 1.0f;
        int remaining = 0, age = 0, fadeLeft = -1, fadeLength = 1;
        int64_t hitSample = 0;
        bool longNote = false;   // 0.64.0: a note of a beat or more (the modelled vibrato)
        float vibSemis = 0.0f;
        bool recordedVibrato = false;   // the zone is a vibrato take: no modelled vibrato on top
        double phase1 = 0.0, phase2 = 0.0, phaseSub = 0.0;
        // Sample playback
        const SampleData* data = nullptr;
        double pos = 0.0, rate = 1.0, fadeFrames = 96.0;
        int zoneEnd = 0;
        float zoneRoot = 36.0f;
        dsp::Ladder ladder;
        dsp::Svf svf;

        void reset()
        {
            releaseSample();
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

        void finish()
        {
            active = false;
            releaseSample();
        }

        void releaseSample()
        {
            if (data != nullptr)
            {
                data->playingHits.fetch_sub (1, std::memory_order_acq_rel);
                data = nullptr;
            }
        }

        // The zone whose root is nearest the note (equal ones take turns by the note's position).
        bool startSample (const SampleData* smp, float note, float hostRate, int64_t when, bool sustained = false, int forcedZone = -1,
                          int kind = -1, int chordInterval = 0)
        {
            int start = 0, end = smp->numFrames;
            float root = 36.0f;
            const int zones = (int) smp->markers.size();
            if (zones > 0 && (int) smp->roots.size() == zones)
            {
                const int z = forcedZone >= 0 && forcedZone < std::min (zones, maxZones) ? forcedZone : pickZone (*smp, note, sustained, when, kind, chordInterval);
                smp->region (-1, z, start, end);
                root = (float) smp->roots[(size_t) z];
                // 0.92.0: with kinds (zone scheme 2) a held tag may be a plain long take: only a vibrato take counts
                recordedVibrato = smp->hasKinds() ? smp->kinds[(size_t) z] == zonekind::vibrato
                                                  : (size_t) z < smp->articulations.size() && smp->articulations[(size_t) z] == 1;
            }
            else if (! smp->roots.empty())
                root = (float) smp->roots.front();
            if (end - start < 2)
                return false;
            data = smp;
            data->playingHits.fetch_add (1, std::memory_order_acq_rel);
            pos = start;
            zoneEnd = end;
            zoneRoot = root;
            rate = smp->sampleRate / hostRate;
            fadeFrames = std::max (1.0, 0.002 * smp->sampleRate);
            return true;
        }

        float nextSample (float semis, float)
        {
            if (data == nullptr)
                return 0.0f;
            if (pos >= zoneEnd - 1)
            {
                releaseSample();
                return 0.0f;
            }
            const int i = (int) pos;
            const float t = (float) (pos - i);
            const float* x = data->channel (0);
            const int last = zoneEnd - 1;
            const float xm1 = x[std::max (i - 1, 0)], x0 = x[i], x1 = x[std::min (i + 1, last)], x2 = x[std::min (i + 2, last)];
            const float c1 = 0.5f * (x1 - xm1);
            const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
            const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
            float y = ((c3 * t + c2) * t + c1) * t + x0;
            if (data->numChannels > 1)
                y = 0.5f * (y + data->channel (1)[i]);   // the bass is mono
            const double framesLeft = zoneEnd - 1 - pos;
            if (framesLeft < fadeFrames)
                y *= (float) (framesLeft / fadeFrames);
            pos += rate * std::exp2 ((semis - zoneRoot) / 12.0f);
            return y;
        }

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
    static constexpr double midQ = 0.9;              // 0.70.0: the mid band
    float midB0 = 1.0f, midB1 = 0.0f, midB2 = 0.0f, midA1 = 0.0f, midA2 = 0.0f, midZ1 = 0.0f, midZ2 = 0.0f;
    float midGainNow = 0.0f, midFreqNow = 0.0f;
    static constexpr double lowQ = 1.0;              // 0.99.0: the low band's bell
    float lowB0 = 1.0f, lowB1 = 0.0f, lowB2 = 0.0f, lowA1 = 0.0f, lowA2 = 0.0f, lowZ1 = 0.0f, lowZ2 = 0.0f;
    float lowGainNow = 0.0f, lowFreqNow = 0.0f;
    bool lowBellNow = false;
    int64_t kickSample = noKick;                     // the last kick, for the duck
    float kickVelocity = 0.0f;
    bool needTick = true, snapGains = true, bypass = true;
    float gainL = 1.0f, gainR = 1.0f, stepL = 0.0f, stepR = 0.0f;
};
} // namespace jung
