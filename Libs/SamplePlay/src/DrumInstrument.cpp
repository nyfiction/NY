// Jung's DrumVoice + SamplePlayer (Jung 0.100.0), sample mode, the processing taken out; otherwise the same statements
// in the same order (the tests compare it bit for bit with the original, tests/reference/jung).

#include <SamplePlay/DrumInstrument.h>
#include <SamplePlay/Sinc.h>

// Jung's code compares floats exactly on purpose (a modulation of exactly 0 means none); kept as it is.
#if defined (__clang__)
 #pragma clang diagnostic ignored "-Wfloat-equal"
#endif

namespace sampleplay
{
void DrumInstrument::prepare (float sampleRate, int index)
{
    sr = sampleRate;
    sinc::table();   // 1.21.0: made here, not on the audio thread
    voiceIndex = index;
    for (auto& h : hits)
    {
        h.player.prepare (sr);
        h.active = false;
    }
    retriggerFade = (int) (0.003f * sr);
    chokeFade = (int) (0.005f * sr);
    attackSamples = std::max (1, (int) (0.0003f * sr));
    hasHit = false;
    snapNextTick = needTick = true;
    channelPressure = polyPressure = pressure = 0.0f;
}

bool DrumInstrument::trigger (float velocity, int sliceOverride, const Timeline& when)
{
    if (settings == nullptr || sample == nullptr)
        return false;   // nothing loaded: silent

    if (! isActive())
        snapNextTick = true;   // an idle voice starts at its exact level, no ramp from the past

    const float v = std::clamp (velocity, 0.0f, 1.0f);
    hasHit = true;
    hitStart = when.sample;
    hitVelocity = v;
    hitRandom = mod::randomForHit (voiceIndex, when.sample);

    // Hit-time destinations: decay and start.
    DrumPlaySettings s = *settings;
    const auto m = mod::evaluate (s.mods, sources (when, 0));
    if (m.decay != 0.0f)
    {
        const float scale = std::exp2 (std::clamp (3.0f * m.decay, -3.0f, 3.0f));
        s.sampleDecayMs *= scale;
    }
    s.sampleStart = std::clamp (s.sampleStart + m.start, 0.0f, 1.0f);

    if (hits[current].active)
        hits[current].startFade (retriggerFade);
    current ^= 1;

    auto& h = hits[current];
    h.player.stop();   // in case this slot was still fading
    h.velocityGain = 1.0f - s.velSens * (1.0f - v * v);   // squared: soft hits get ghostly
    h.player.trigger (sample, s, sliceOverride);
    h.active = h.player.isActive();
    h.fadeLeft = -1;
    h.age = 0;
    needTick = true;   // apply this hit's modulation from its first sample
    return h.active;
}

void DrumInstrument::choke()
{
    for (auto& h : hits)
        if (h.active && (h.fadeLeft < 0 || h.fadeLeft > chokeFade))
            h.startFade (chokeFade);
}

int DrumInstrument::render (float* left, float* right, int numSamples, const Timeline& tl)
{
    if (numSamples <= 0 || settings == nullptr || ! isActive())
        return 0;
    for (int n = 0; n < numSamples; ++n)
    {
        const int64_t t = tl.sample + n;
        if (needTick || ((t % mod::controlInterval) + mod::controlInterval) % mod::controlInterval == 0)
            tick (tl, n);

        float l = 0.0f, r = 0.0f;
        for (auto& h : hits)
            if (h.active)
                h.process (attackSamples, pitchMul, l, r);
        left[n] += l;
        right[n] += r;

        if (! isActive())
            return n + 1;
    }
    return numSamples;
}

mod::Sources DrumInstrument::sources (const Timeline& tl, int offset) const
{
    const int64_t t = tl.sample + offset;
    mod::Sources src;
    src.velocity = hitVelocity;
    src.random = hitRandom;
    src.aftertouch = pressure;
    src.envelope = hasHit ? mod::envelopeValue (t - hitStart, settings->modEnvAttackMs, settings->modEnvDecayMs, sr) : 0.0f;

    if (mod::uses (settings->mods, ModSource::lfo))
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

void DrumInstrument::tick (const Timeline& tl, int offset)
{
    const int64_t t = tl.sample + offset;

    // Aftertouch smoothing, by the real time since the last update.
    const float target = std::max (channelPressure, polyPressure);
    const double elapsed = needTick && snapNextTick ? 1.0e9 : (double) (t - lastTick);
    const float alpha = 1.0f - (float) std::exp (-std::max (0.0, elapsed) / (0.015 * sr));
    pressure += alpha * (target - pressure);
    lastTick = t;

    const auto m = mod::evaluate (settings->mods, sources (tl, offset));

    const float semis = 24.0f * m.pitch + bendSemis;   // mod matrix + pitch wheel
    pitchMul = semis == 0.0f ? 1.0f : std::exp2 (std::clamp (semis, -48.0f, 48.0f) / 12.0f);

    // cutoff, level, pan: the caller's processing (at this tick; snap = its gains jump here)
    if (listener != nullptr)
        listener->controlTick (offset, m, snapNextTick);
    snapNextTick = false;
    needTick = false;
}

void DrumInstrument::Hit::process (int attackLength, float pitchMultiplier, float& outL, float& outR)
{
    float l, r;
    player.process (l, r, pitchMultiplier);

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
    else if (! player.isActive())
        finish();
    outL += l * gain;
    outR += r * gain;
}

void DrumInstrument::HitPlayer::trigger (const DrumSample* s, const DrumPlaySettings& st, int sliceOverride)
{
    stop();
    if (s == nullptr || s->numFrames <= 0 || s->numChannels <= 0)
        return;

    int start = 0, end = 0;
    s->region (st.sliceCount, sliceOverride >= 0 ? sliceOverride : st.slice, start, end);
    if (end - start < 2)
        return;

    data = s;
    if (data->playingHits != nullptr)
        data->playingHits->fetch_add (1, std::memory_order_acq_rel);

    regionEnd = end;
    regionStart = start;
    bandLimited = st.bandLimited;
    pos = start + (double) std::clamp (st.sampleStart, 0.0f, 1.0f) * (end - start - 1);
    inc = s->sampleRate / sr * std::exp2 ((st.tuneSemis + st.samplePitchSemis) / 12.0f);
    fadeFrames = std::max (1.0, 0.002 * s->sampleRate);

    attackSamples = std::max (1, (int) (st.sampleAttackMs * 0.001f * sr));
    holdSamples = st.sampleHoldMs >= sampleHoldInfinite ? -1 : (int) (st.sampleHoldMs * 0.001f * sr);
    decayCoeff = dsp::decayCoeff60 (st.sampleDecayMs, sr);
    age = 0;
    env = 1.0f;
}

void DrumInstrument::HitPlayer::stop()
{
    if (data != nullptr)
    {
        if (data->playingHits != nullptr)
            data->playingHits->fetch_sub (1, std::memory_order_acq_rel);
        data = nullptr;
    }
}

void DrumInstrument::HitPlayer::process (float& left, float& right, float pitchMultiplier)
{
    left = right = 0.0f;
    if (data == nullptr)
        return;

    if (pos >= regionEnd - 1)
    {
        stop();
        return;
    }

    const int i = (int) pos;
    const float frac = (float) (pos - i);
    if (bandLimited)   // 1.21.0: band-limited (Sinc.h), within the slice
    {
        const double step = inc * pitchMultiplier;
        const float* x0 = data->channel (0);
        left = sinc::read ([x0] (int k) { return x0[k]; }, regionStart, regionEnd, pos, step);
        if (data->numChannels > 1)
        {
            const float* x1 = data->channel (1);
            right = sinc::read ([x1] (int k) { return x1[k]; }, regionStart, regionEnd, pos, step);
        }
        else
            right = left;
    }
    else
    {
        left = interpolate (data->channel (0), i, frac);
        right = data->numChannels > 1 ? interpolate (data->channel (1), i, frac) : left;
    }

    // Envelope: attack ramp, hold, then exponential decay.
    float gain = 1.0f;
    if (age < attackSamples)
        gain = (float) (age + 1) / (float) attackSamples;
    else if (holdSamples >= 0 && age >= attackSamples + holdSamples)
    {
        env *= decayCoeff;
        gain = env;
    }
    ++age;

    const double framesLeft = regionEnd - 1 - pos;
    if (framesLeft < fadeFrames)
        gain *= (float) (framesLeft / fadeFrames);

    left *= gain;
    right *= gain;
    pos += inc * pitchMultiplier;

    if (env < 1.0e-4f)
        stop();
}

// 4-point, 3rd-order Hermite interpolation between frames i and i+1 (neighbours clamped to the sample's end: Jung's).
float DrumInstrument::HitPlayer::interpolate (const float* x, int i, float t) const
{
    const int last = data->numFrames - 1;
    const float xm1 = x[std::max (i - 1, 0)];
    const float x0  = x[i];
    const float x1  = x[std::min (i + 1, last)];
    const float x2  = x[std::min (i + 2, last)];
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}
} // namespace sampleplay
