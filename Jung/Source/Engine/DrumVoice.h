// One of Jung's 8 drum voices.
//
// A voice is monophonic: a new hit replaces the previous one. To avoid a click, the previous
// hit is not cut but faded out over 3 ms while the new one starts, so each voice keeps two
// "hit slots" and alternates between them. A choke (from another voice in the same choke
// group) fades every sounding hit out over 5 ms.
//
// Signal chain per hit:  source (synth drum: mono / sample: mono or stereo) -> drive
//                        -> (sample only) 4-pole ladder low-pass + pitch -> filter
//                        (bypassed when fully open: low-pass at 20 kHz or high-pass at 20 Hz)
// then per voice:        x velocity x level -> pan (balance for stereo) -> the voice's bus
//
// Modulation (M3, see ModMatrix.h): pitch, cutoff, level and pan are recomputed at control
// rate, every 32 samples of SONG POSITION (not host blocks), with level/pan gains ramping
// linearly in between. Decay and start are applied when a hit starts. The per-hit sources
// (velocity, random, envelope, retriggered LFO) follow the newest hit.
//
// The voice's mode is captured when a hit starts, so switching SYNTH/SAMPLE never cuts a
// sounding hit. A SAMPLE-mode voice with no sample loaded (or a missing one) stays silent.
//
// 0.102.0, SamplePlay: SAMPLE hits are played by NY's shared library SamplePlay (sampleplay::DrumInstrument = this
// voice's sample playback as it was in 0.101.0: the same statements, the modulation matrix included). The library only
// plays; this voice processes its stereo output per sample as before: drive, the sample's low-pass (ladder), the
// filter, level / pan ramps (cutoff, level and pan modulation come from the instrument's control ticks, the same
// ticks this voice used). The owner's decision (option B): drive, the ladder and the filter act on the voice's summed
// hits (after velocity and the retrigger fade), one filter state per voice (reset when the voice starts from silence,
// no longer at every hit); with drive 0 and the filters open the sound is bit-identical (golden renders). SYNTH hits
// (and the synth open-hat pedal) are entirely Jung's, unchanged.

#pragma once

#include "ModMatrix.h"
#include "SampleData.h"
#include "SynthDrum.h"
#include <SamplePlay/DrumInstrument.h>

namespace jung
{
class DrumVoice : private sampleplay::DrumInstrument::TickListener
{
public:
    DrumVoice()
    {
        instrument.setSettings (playSettings);   // 0.102.0: the instrument reads this voice's playSettings
        instrument.setTickListener (this);
    }
    DrumVoice (const DrumVoice&) = delete;
    DrumVoice& operator= (const DrumVoice&) = delete;

    void prepare (float sampleRate, uint32_t seed, int index)
    {
        sr = sampleRate;
        voiceIndex = index;
        for (int i = 0; i < 2; ++i)
        {
            hits[i].drum.prepare (sr, seed * 2654435761u + (uint32_t) i + 1);   // distinct noise per voice
            hits[i].active = false;
        }
        retriggerFade = (int) (0.003f * sr);
        chokeFade = (int) (0.005f * sr);
        attackSamples = std::max (1, (int) (0.0003f * sr));
        hasHit = false;
        snapNextTick = needTick = true;
        channelPressure = polyPressure = pressure = 0.0f;
        instrument.prepare (sr, index);   // 0.102.0
        resetSampleFilters();
        sampleCurrent = false;
    }

    // Called once per block, before rendering, with this block's settings.
    void setSettings (const VoiceSettings& s) { settings = &s; }

    // The sample SAMPLE mode plays (nullptr = none / missing). Called once per block.
    void setSample (const SampleData* s)
    {
        sample = s;
        if (s != nullptr && ! s->bassViewReady)   // published samples have it (SampleManager); a test's own SampleData not
            const_cast<SampleData*> (s)->buildBassView();
        instrument.setSample (s != nullptr ? &s->bassView : nullptr);   // the same view serves the drum instrument
    }

    // Aftertouch (0..1). The voice uses max(channel, poly), smoothed over ~15 ms.
    void setChannelPressure (float p) { channelPressure = p; instrument.setChannelPressure (p); }
    // The pitch wheel (semitones, live: playing hits follow it from the next control update).
    void setPitchBend (float semitones) { wheelSemis = semitones; bendSemis = wheelSemis + keySemis; instrument.setPitchBend (bendSemis); }
    // 1.11.0 (NOTES mode), for the hit about to start: its key's tuning, and a length (to -60 dB; 0 = the sound's own). A hit still
    // sounding is fading out by then (3 ms).
    void setKey (float semitones, float decayMs, float gain = 1.0f)   // gain: 1.12.0, velocity::evenGain
    {
        if (semitones != keySemis)
        {
            keySemis = semitones;
            setPitchBend (wheelSemis);
        }
        keyDecayK = decayMs > 0.0f ? std::exp (-6.9077553f / (0.001f * decayMs * sr)) : 1.0f;
        keyGain = gain;
        releaseGain = 1.0f;
        releaseStep = 0.0f;
    }
    // 1.12.0: a new hit of the same drum: this one fades away under it (a drum has one sound at a time; DrumKit::takeOver)
    void release (float ms)
    {
        if (const float step = 1.0f / std::max (1.0f, 0.001f * ms * sr); step > releaseStep)
            releaseStep = step;
    }
    bool isReleasing() const { return releaseStep > 0.0f; }
    int drum = 0;                // which drum of the kit the hit belongs to (DrumKit)
    int64_t startedAt = 0;       // the song position and strength of the hit
    float startedWith = 0.0f;
    void setPolyPressure (float p)    { polyPressure = p; instrument.setPolyPressure (p); }

    // sliceOverride >= 0 plays that slice instead of the voice's Slice setting (used by the
    // sequencer's per-step slice assignment). `when` is the song position of the hit.
    void trigger (float velocity, int sliceOverride, const Timeline& when)
    {
        if (settings == nullptr)
            return;
        const bool isSample = settings->mode == VoiceMode::sample;
        if (isSample && sample == nullptr)
            return;   // nothing loaded: silent (the UI shows a warning)

        if (isSample)   // 0.102.0: SamplePlay's drum instrument plays it
        {
            if (! sampleCurrent && hits[current].active)
                hits[current].startFade (retriggerFade);   // a synth hit still sounding (the mode was switched)
            if (! instrument.isActive())
                resetSampleFilters();   // one filter state per voice, fresh when the voice starts from silence
            syncPlaySettings();
            instrument.trigger (velocity, sliceOverride, toPlay (when));
            sampleCurrent = true;
            return;
        }
        if (sampleCurrent)
            instrument.fadeOut();   // a sample hit still sounding (the mode was switched): 3 ms, as a new hit did
        const bool wasSampleCurrent = sampleCurrent;
        sampleCurrent = false;

        if (! isActive())
            snapNextTick = true;   // an idle voice starts at its exact level, no ramp from the past

        const float v = std::clamp (velocity, 0.0f, 1.0f);
        hasHit = true;
        hitStart = when.sample;
        hitVelocity = v;
        hitRandom = mod::randomForHit (voiceIndex, when.sample);

        // Hit-time destinations: decay and start.
        VoiceSettings s = *settings;
        const auto m = mod::evaluate (s, sources (when, 0));
        if (m.decay != 0.0f)
        {
            const float scale = std::exp2 (std::clamp (3.0f * m.decay, -3.0f, 3.0f));
            s.decayMs *= scale;
            s.noiseDecayMs *= scale;
            s.sampleDecayMs *= scale;
        }
        s.sampleStart = std::clamp (s.sampleStart + m.start, 0.0f, 1.0f);

        if (hits[current].active && ! wasSampleCurrent)
            hits[current].startFade (retriggerFade);
        current ^= 1;

        auto& h = hits[current];
        h.velocityGain = 1.0f - s.velSens * (1.0f - v * v);   // squared: soft hits get ghostly
        // 0.48.0: the open-hat voice (4) asked for zone 2 (the pedal "chink", slice 1) while it is a
        // synth hat: play it as a pedal hat instead - short, darker, 6 dB down - so a Groove's pedal
        // steps sound right with the synth kits too (sample kits have the pedal as their zone 2).
        if (! isSample && voiceIndex == 3 && sliceOverride == 1 && s.model == SynthModel::hat)
        {
            s.decayMs = std::min (s.decayMs, 28.0f);
            s.noiseDecayMs = std::min (s.noiseDecayMs, 22.0f);
            s.noiseToneHz *= 0.6f;
            h.velocityGain *= 0.5f;
        }
        h.drum.trigger (s);
        h.filterL.reset();
        h.filterR.reset();
        h.active = true;
        h.fadeLeft = -1;
        h.age = 0;
        needTick = true;   // apply this hit's modulation from its first sample
    }

    void choke()
    {
        for (auto& h : hits)
            if (h.active && (h.fadeLeft < 0 || h.fadeLeft > chokeFade))
                h.startFade (chokeFade);
        instrument.choke();
    }

    bool isActive() const { return hits[0].active || hits[1].active || instrument.isActive(); }

    // Adds this voice's output to L/R. `tl` is the song position of left[0].
    void render (float* left, float* right, int numSamples, const Timeline& tl)
    {
        if (numSamples <= 0 || settings == nullptr)
            return;
        if (hits[0].active || hits[1].active)
            renderSynth (left, right, numSamples, tl);
        if (instrument.isActive())
            renderSample (left, right, numSamples, tl);
        if (releaseStep > 0.0f && releaseGain <= 0.0f)
            choke();   // faded away: silent already
    }

private:
    // The synth hits (unchanged; until 0.101.0 this loop played the sample hits too).
    void renderSynth (float* left, float* right, int numSamples, const Timeline& tl)
    {

        const auto type = settings->filterType;
        const float driveAmount = settings->drive;

        for (int n = 0; n < numSamples; ++n)
        {
            const int64_t t = tl.sample + n;
            if (needTick || ((t % mod::controlInterval) + mod::controlInterval) % mod::controlInterval == 0)
                tick (tl, n);

            float l = 0.0f, r = 0.0f;
            for (auto& h : hits)
                if (h.active)
                    h.process (type, bypass, driveAmount, attackSamples, pitchMul, l, r);
            gainL += stepL;
            gainR += stepR;
            if (keyDecayK < 1.0f || keyGain != 1.0f)
            {
                keyGain *= keyDecayK;
                l *= keyGain;
                r *= keyGain;
            }
            if (releaseStep > 0.0f)
            {
                releaseGain = std::max (0.0f, releaseGain - releaseStep);
                l *= releaseGain;
                r *= releaseGain;
            }
            left[n] += l * gainL;
            right[n] += r * gainR;

            if (! hits[0].active && ! hits[1].active)
                break;
        }
    }

    // 0.102.0: the sample hits, from the instrument (into the scratch buffers, up to scratchSize frames at a time), then
    // drive, the ladder, the filter and the level / pan ramps per sample, the ticks applied where the instrument made them.
    void renderSample (float* left, float* right, int numSamples, const Timeline& tl)
    {
        syncPlaySettings();
        const auto type = settings->filterType;
        const float driveAmount = settings->drive;
        for (int done = 0; done < numSamples;)
        {
            const int n = std::min (numSamples - done, scratchSize);
            auto part = tl;
            if (done > 0)   // only for host blocks over scratchSize frames
            {
                part.sample += done;
                part.ppq += done * tl.bpm / (60.0 * sr);
            }
            std::fill (scratchL.begin(), scratchL.begin() + n, 0.0f);
            std::fill (scratchR.begin(), scratchR.begin() + n, 0.0f);
            numTicks = 0;
            tickPart = part;
            const int frames = instrument.render (scratchL.data(), scratchR.data(), n, toPlay (part));
            int nextTick = 0;
            for (int i = 0; i < frames; ++i)
            {
                if (nextTick < numTicks && ticks[(size_t) nextTick].offset == i)
                    applyTick (ticks[(size_t) nextTick++]);
                float l = dsp::drive (scratchL[(size_t) i], driveAmount);
                float r = dsp::drive (scratchR[(size_t) i], driveAmount);
                if (sLadderOn)
                {
                    l = sLadderL.process (l);
                    r = sLadderR.process (r);
                }
                if (! sBypass)
                {
                    l = Hit::pick (sFilterL.process (l), type);
                    r = Hit::pick (sFilterR.process (r), type);
                }
                sGainL += sStepL;
                sGainR += sStepR;
                if (keyDecayK < 1.0f || keyGain != 1.0f)
                {
                    keyGain *= keyDecayK;
                    l *= keyGain;
                    r *= keyGain;
                }
                if (releaseStep > 0.0f)
                {
                    releaseGain = std::max (0.0f, releaseGain - releaseStep);
                    l *= releaseGain;
                    r *= releaseGain;
                }
                left[done + i] += l * sGainL;
                right[done + i] += r * sGainR;
            }
            if (frames < n)
                return;   // fell silent
            done += n;
        }
    }

    struct TickRecord { int offset; mod::Values m; bool snap; };

    // The instrument's control tick (during its render): kept, applied at its frame in renderSample.
    void controlTick (int offset, const sampleplay::mod::Values& v, bool snap) override
    {
        if (numTicks >= maxTicks)
            return;   // cannot happen: at most one tick per 32 frames, plus one
        auto& t = ticks[(size_t) numTicks++];
        t.offset = offset;
        t.m.pitch = v.pitch; t.m.cutoff = v.cutoff; t.m.level = v.level; t.m.pan = v.pan; t.m.decay = v.decay; t.m.start = v.start;
        t.snap = snap;
    }

    // What DrumVoice::tick computed from the modulation (the filters' coefficients, level / pan gain ramps), for the
    // sample hits' processing; the same expressions.
    void applyTick (const TickRecord& rec)
    {
        const auto& s = *settings;
        const auto& m = rec.m;
        const int64_t t = tickPart.sample + rec.offset;
        const float cutoff = m.cutoff == 0.0f ? s.cutoffHz
                                              : std::clamp (s.cutoffHz * std::exp2 (5.0f * m.cutoff), 20.0f, 20000.0f);
        sBypass = (s.filterType == FilterType::lowPass && cutoff >= 19999.0f)
               || (s.filterType == FilterType::highPass && cutoff <= 20.001f);
        const float lpHz = m.cutoff == 0.0f ? s.sampleLpHz
                                            : std::clamp (s.sampleLpHz * std::exp2 (5.0f * m.cutoff), 20.0f, 20000.0f);
        sLadderOn = s.mode == VoiceMode::sample && (lpHz < 19999.0f || s.sampleLpRes > 0.0f);
        if (sLadderOn)
        {
            // 1.12.0: a low-pass that is moved (by a hit's strength, an LFO...) is bypassed when fully open; just below that it
            // still took 1-4 dB off a bright cymbal, so a slightly harder hit jumped. Here it opens all the way first.
            const float top = 0.49f * sr;
            const float hz = m.cutoff != 0.0f && lpHz > 12000.0f && top > 20000.0f
                                 ? 12000.0f * std::pow (top / 12000.0f, std::min (1.0f, std::log (lpHz / 12000.0f) / std::log (20000.0f / 12000.0f))) : lpHz;
            sLadderL.setCoeffs (hz, s.sampleLpRes, sr);
            sLadderR.setCoeffs (hz, s.sampleLpRes, sr);
        }
        if (! sBypass)
        {
            sFilterL.setCoeffs (cutoff, s.resonance, sr);
            sFilterR.setCoeffs (cutoff, s.resonance, sr);
        }
        const float level = dsp::dbToGain (s.levelDb) * std::clamp (1.0f + m.level, 0.0f, 2.0f);
        const float pan = std::clamp (s.pan + m.pan, -1.0f, 1.0f);
        const float angle = (pan + 1.0f) * 0.25f * dsp::pi;
        const float targetL = level * std::cos (angle) * 1.41421356f;
        const float targetR = level * std::sin (angle) * 1.41421356f;
        if (rec.snap)
        {
            sGainL = targetL;
            sGainR = targetR;
            sStepL = sStepR = 0.0f;
        }
        else
        {
            const int64_t phase = ((t % mod::controlInterval) + mod::controlInterval) % mod::controlInterval;
            const float steps = (float) (mod::controlInterval - phase);
            sStepL = (targetL - sGainL) / steps;
            sStepR = (targetR - sGainR) / steps;
        }
    }

    void resetSampleFilters()
    {
        sFilterL.reset();
        sFilterR.reset();
        sLadderL.reset();
        sLadderR.reset();
    }

    // The instrument's settings and time (SamplePlay's own shapes; the same values).
    void syncPlaySettings()
    {
        const auto& s = *settings;
        auto& p = playSettings;
        p.tuneSemis = s.tuneSemis;
        p.velSens = s.velSens;
        p.sampleStart = s.sampleStart;
        p.sampleAttackMs = s.sampleAttackMs;
        p.sampleHoldMs = s.sampleHoldMs;
        p.sampleDecayMs = s.sampleDecayMs;
        p.sliceCount = s.sliceCount;
        p.slice = s.slice;
        p.samplePitchSemis = s.samplePitchSemis;
        p.lfoShape = (sampleplay::LfoShape) (int) s.lfoShape;
        p.lfoRateHz = s.lfoRateHz;
        p.lfoSyncBeats = s.lfoSyncBeats;
        p.lfoRetrigger = s.lfoRetrigger;
        p.modEnvAttackMs = s.modEnvAttackMs;
        p.modEnvDecayMs = s.modEnvDecayMs;
        for (size_t i = 0; i < (size_t) numModSlots; ++i)
            p.mods[i] = { (sampleplay::ModSource) (int) s.mods[i].source, (sampleplay::ModDest) (int) s.mods[i].dest, s.mods[i].amount };
    }
    static sampleplay::Timeline toPlay (const Timeline& t) { return { t.sample, t.ppq, t.bpm, t.sampleRate }; }

    // Source values at sample `offset` of a segment starting at `tl`.
    mod::Sources sources (const Timeline& tl, int offset) const
    {
        const int64_t t = tl.sample + offset;
        mod::Sources src;
        src.velocity = hitVelocity;
        src.random = hitRandom;
        src.aftertouch = pressure;
        src.envelope = hasHit ? mod::envelopeValue (t - hitStart, settings->modEnvAttackMs,
                                                    settings->modEnvDecayMs, sr) : 0.0f;

        if (mod::uses (*settings, ModSource::lfo))
        {
            const double beatsPerSample = tl.bpm / (60.0 * sr);
            double phase;
            if (settings->lfoRetrigger)
            {
                const double age = (double) (t - hitStart);
                phase = settings->lfoSyncBeats > 0.0f ? age * beatsPerSample / settings->lfoSyncBeats
                                                      : age * settings->lfoRateHz / sr;
            }
            else
            {
                phase = settings->lfoSyncBeats > 0.0f ? (tl.ppq + offset * beatsPerSample) / settings->lfoSyncBeats
                                                      : (double) t * settings->lfoRateHz / sr;
            }
            src.lfo = mod::lfoValue (settings->lfoShape, phase, voiceIndex);
        }
        return src;
    }

    // Control-rate update: modulation -> pitch, filter, level/pan gain ramps.
    void tick (const Timeline& tl, int offset)
    {
        const int64_t t = tl.sample + offset;

        // Aftertouch smoothing, by the real time since the last update.
        const float target = std::max (channelPressure, polyPressure);
        const double elapsed = needTick && snapNextTick ? 1.0e9 : (double) (t - lastTick);
        const float alpha = 1.0f - (float) std::exp (-std::max (0.0, elapsed) / (0.015 * sr));
        pressure += alpha * (target - pressure);
        lastTick = t;

        const auto& s = *settings;
        const auto m = mod::evaluate (s, sources (tl, offset));

        const float semis = 24.0f * m.pitch + bendSemis;   // mod matrix + pitch wheel
        pitchMul = semis == 0.0f ? 1.0f : std::exp2 (std::clamp (semis, -48.0f, 48.0f) / 12.0f);

        const float cutoff = m.cutoff == 0.0f ? s.cutoffHz
                                              : std::clamp (s.cutoffHz * std::exp2 (5.0f * m.cutoff), 20.0f, 20000.0f);
        bypass = (s.filterType == FilterType::lowPass && cutoff >= 19999.0f)
              || (s.filterType == FilterType::highPass && cutoff <= 20.001f);

        if (! bypass)
            for (auto& h : hits)
            {
                h.filterL.setCoeffs (cutoff, s.resonance, sr);
                h.filterR.setCoeffs (cutoff, s.resonance, sr);
            }

        const float level = dsp::dbToGain (s.levelDb) * std::clamp (1.0f + m.level, 0.0f, 2.0f);
        const float pan = std::clamp (s.pan + m.pan, -1.0f, 1.0f);
        const float angle = (pan + 1.0f) * 0.25f * dsp::pi;   // 0..pi/2
        const float targetL = level * std::cos (angle) * 1.41421356f;   // centre = unity on both sides
        const float targetR = level * std::sin (angle) * 1.41421356f;

        if (snapNextTick)
        {
            gainL = targetL;
            gainR = targetR;
            stepL = stepR = 0.0f;
            snapNextTick = false;
        }
        else
        {
            const int64_t phase = ((t % mod::controlInterval) + mod::controlInterval) % mod::controlInterval;
            const float steps = (float) (mod::controlInterval - phase);   // samples to the next tick
            // render() adds the step before each sample, so the gain lands exactly on the
            // target on the last sample before the next tick.
            stepL = (targetL - gainL) / steps;
            stepR = (targetR - gainR) / steps;
        }
        needTick = false;
    }

    struct Hit
    {
        SynthDrum drum;
        dsp::Svf filterL, filterR;
        bool active = false;
        float velocityGain = 1.0f;
        int age = 0;               // samples since the hit started
        int fadeLeft = -1;         // -1 = not fading
        int fadeLength = 1;

        void startFade (int samples)
        {
            fadeLength = std::max (1, samples);
            fadeLeft = fadeLength;
        }

        static float pick (const dsp::Svf::Out& f, FilterType type)
        {
            return type == FilterType::lowPass ? f.low : type == FilterType::bandPass ? f.band : f.high;
        }

        // Adds this hit's stereo output to outL/outR.
        void process (FilterType type, bool skipFilter, float driveAmount, int attackLength,
                      float pitchMultiplier, float& outL, float& outR)
        {
            float l = dsp::drive (drum.process (pitchMultiplier), driveAmount);
            if (! skipFilter)
                l = pick (filterL.process (l), type);
            const float r = l;

            float gain = velocityGain;
            if (age < attackLength)   // 0.3 ms ramp: no click even with a non-zero first sample
                gain *= (float) (age + 1) / (float) attackLength;
            ++age;

            if (fadeLeft >= 0)
            {
                gain *= (float) fadeLeft / (float) fadeLength;
                if (--fadeLeft < 0)
                    finish();
            }
            else if (! drum.isActive())
                finish();
            outL += l * gain;
            outR += r * gain;
        }

        void finish() { active = false; }
    };

    float sr = 48000.0f;
    float bendSemis = 0.0f, wheelSemis = 0.0f, keySemis = 0.0f;   // the wheel and (NOTES mode) the key's tuning, together
    float keyDecayK = 1.0f, keyGain = 1.0f;
    float releaseGain = 1.0f, releaseStep = 0.0f;   // release()
    int voiceIndex = 0;
    const VoiceSettings* settings = nullptr;
    const SampleData* sample = nullptr;
    Hit hits[2];
    int current = 0;
    int retriggerFade = 144, chokeFade = 240, attackSamples = 14;

    // Modulation state
    bool hasHit = false, needTick = true, snapNextTick = true, bypass = false;
    int64_t hitStart = 0, lastTick = 0;
    float hitVelocity = 0.0f, hitRandom = 0.0f;
    float channelPressure = 0.0f, polyPressure = 0.0f, pressure = 0.0f;
    float pitchMul = 1.0f;
    float gainL = 1.0f, gainR = 1.0f, stepL = 0.0f, stepR = 0.0f;

    // 0.102.0: the sample hits: SamplePlay's drum instrument and this voice's processing of its output
    sampleplay::DrumInstrument instrument;
    sampleplay::DrumPlaySettings playSettings;
    bool sampleCurrent = false;   // the newest hit is a sample hit (the instrument's)
    static constexpr int scratchSize = 4096, maxTicks = scratchSize / mod::controlInterval + 8;
    std::array<float, (size_t) scratchSize> scratchL {}, scratchR {};
    std::array<TickRecord, (size_t) maxTicks> ticks {};
    int numTicks = 0;
    Timeline tickPart;
    dsp::Svf sFilterL, sFilterR;
    dsp::Ladder sLadderL, sLadderR;
    bool sBypass = true, sLadderOn = false;
    float sGainL = 1.0f, sGainR = 1.0f, sStepL = 0.0f, sStepR = 0.0f;
};
} // namespace jung
