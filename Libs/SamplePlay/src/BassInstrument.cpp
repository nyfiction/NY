// Jung's BassVoice (Jung 0.100.0), sample mode, its processing taken out; otherwise the same statements in the same
// order (tests/BassInstrument tests compare it bit for bit with the original, tests/reference/jung).

#include <SamplePlay/BassInstrument.h>
#include <SamplePlay/Sinc.h>

// Jung's code compares floats exactly on purpose (the glide reaching its target); kept as it is.
#if defined (__clang__)
 #pragma clang diagnostic ignored "-Wfloat-equal"
#endif

namespace sampleplay
{
void BassInstrument::prepare (float sampleRate)
{
    sr = sampleRate;
    sinc::table();   // 1.21.0: made here, not on the audio thread
    for (auto& s : slots)
        s.reset();
    retriggerFade = std::max (1, (int) (0.003f * sr));
    needTick = true;
    lastPitch = -1.0f;
}

bool BassInstrument::takeOver (float note, float velocity, int length)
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

bool BassInstrument::noteOn (float note, float velocity, int length, bool glide, const Timeline& when, bool sustained, int forcedZone,
                             int kind, int chordInterval)
{
    if (settings == nullptr)
        return false;
    if (sample == nullptr || sample->numFrames <= 0)
        return false;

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
        return false;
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
    s.loopWanted = settings->loop;
    s.bandLimited = settings->bandLimited;
    if (! s.startSample (sample, note, sr, when.sample, sustained, forcedZone, kind, chordInterval))
    {
        s.active = false;
        return false;
    }
    lastPitch = note;
    needTick = true;
    return true;
}

void BassInstrument::release()
{
    for (auto& s : slots)
        if (s.active && ! s.releasing)
            s.beginRelease();
}

void BassInstrument::stopNow()
{
    for (auto& s : slots)
        if (s.active)
            s.startFade (retriggerFade);
}

int BassInstrument::render (float* out, int numSamples, const Timeline& tl)
{
    if (numSamples <= 0 || settings == nullptr || ! isActive())
        return 0;
    const auto& st = *settings;
    const float attack = std::max (1.0f, st.attackMs * 0.001f * sr);
    const float decayK = dsp::decayCoeffTau (st.decayMs / 6.9f, sr);      // ~ -60 dB toward sustain in decayMs
    const float releaseK = dsp::decayCoeff60 (st.releaseMs, sr);
    const float glideK = st.glideMs <= 0.5f ? 0.0f : dsp::decayCoeffTau (st.glideMs, sr);
    const float sustain = std::clamp (st.sustain, 0.0f, 1.0f);

    for (int n = 0; n < numSamples; ++n)
    {
        const int64_t t = tl.sample + n;
        if (needTick || ((t % mod::controlInterval) + mod::controlInterval) % mod::controlInterval == 0)
            tick (tl, n);

        float l = 0.0f;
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

            float x = s.nextSample (semis);
            x += 0.0f;   // (Jung's synth sub joins here: nothing in sample mode; kept so even a -0 comes out the same)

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
            else if ((s.stage == Slot::Stage::release && s.level < 1.0e-4f) || s.data == nullptr)
                s.finish();
            l += x * gain;
        }
        out[n] += l;
        if (! isActive())
            return n + 1;
    }
    return numSamples;
}

void BassInstrument::tick (const Timeline& tl, int offset)
{
    const auto& st = *settings;
    const int64_t t = tl.sample + offset;
    float lfo = 0.0f;
    if (st.lfoToPitch != 0.0f)
    {
        const double beatsPerSample = tl.bpm / (60.0 * sr);
        const double phase = st.lfoSyncBeats > 0.0f ? (tl.ppq + offset * beatsPerSample) / st.lfoSyncBeats
                                                    : (double) t * st.lfoRateHz / sr;
        lfo = mod::lfoValue (st.lfoShape, phase, lfoVoiceIndex);
    }
    lfoPitch = lfo * st.lfoToPitch;

    // The finger vibrato, a closed form of the time since each note's pluck (any block size gives the same).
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
    needTick = false;
}

void BassInstrument::Slot::reset()
{
    releaseSample();
    active = releasing = false;
    stage = Stage::attack;
    level = attackLevel = 0.0f;
    remaining = age = 0;
    fadeLeft = -1;
    longNote = recordedVibrato = false;
    vibSemis = 0.0f;
    zone = -1;
    loop = nullptr;
}

void BassInstrument::Slot::startFade (int samples)
{
    fadeLength = std::max (1, samples);
    if (fadeLeft < 0 || fadeLeft > fadeLength)
        fadeLeft = fadeLength;
}

void BassInstrument::Slot::releaseSample()
{
    if (data != nullptr)
    {
        if (data->playingHits != nullptr)
            data->playingHits->fetch_sub (1, std::memory_order_acq_rel);
        data = nullptr;
    }
}

// The zone whose root is nearest the note (equal ones take turns by the note's position).
bool BassInstrument::Slot::startSample (const BassSample* smp, float note, float hostRate, int64_t when, bool sustained, int forcedZone,
                                        int kind, int chordInterval)
{
    int start = 0, end = smp->numFrames;
    float root = 36.0f;
    const int zones = (int) smp->markers.size();
    zone = -1;
    if (zones > 0 && (int) smp->roots.size() == zones)
    {
        const int z = forcedZone >= 0 && forcedZone < std::min (zones, pick::maxZones) ? forcedZone
                                                                                       : pick::jungBass (*smp, note, sustained, when, kind, chordInterval);
        smp->region (-1, z, start, end);
        root = (float) smp->roots[(size_t) z];
        if (loopWanted && (size_t) z < smp->loops.size() && smp->loops[(size_t) z].valid())   // 1.12.0
            loop = &smp->loops[(size_t) z];
        recordedVibrato = smp->hasKinds() ? smp->kinds[(size_t) z] == zonekind::vibrato
                                          : (size_t) z < smp->articulations.size() && smp->articulations[(size_t) z] == 1;
        zone = z;
    }
    else if (! smp->roots.empty())
        root = (float) smp->roots.front();
    if (end - start < 2)
        return false;
    data = smp;
    if (data->playingHits != nullptr)
        data->playingHits->fetch_add (1, std::memory_order_acq_rel);
    pos = start;
    zoneStart = start;
    zoneEnd = end;
    zoneRoot = root;
    rate = smp->sampleRate / hostRate;
    fadeFrames = std::max (1.0, 0.002 * smp->sampleRate);
    return true;
}

float BassInstrument::Slot::nextSample (float semis)
{
    if (data == nullptr)
        return 0.0f;
    if (loop != nullptr)   // 1.12.0
    {
        loopStep = rate * std::exp2 ((semis - zoneRoot) / 12.0f);
        const float y = readLooped();
        pos += loopStep;
        return y;
    }
    if (pos >= zoneEnd - 1)
    {
        releaseSample();
        return 0.0f;
    }
    const double step = rate * std::exp2 ((semis - zoneRoot) / 12.0f);
    const int i = (int) pos;
    float y;
    if (bandLimited)   // 1.21.0: band-limited (Sinc.h), within this zone; a stereo sample: both channels, then folded
    {
        const float* x0c = data->channel (0);
        y = sinc::read ([x0c] (int k) { return x0c[k]; }, zoneStart, zoneEnd, pos, step);
        if (data->numChannels > 1)
        {
            const float* x1c = data->channel (1);
            y = 0.5f * (y + sinc::read ([x1c] (int k) { return x1c[k]; }, zoneStart, zoneEnd, pos, step));
        }
    }
    else
    {
        const float t = (float) (pos - i);
        const float* x = data->channel (0);
        const int last = zoneEnd - 1;
        const float xm1 = x[std::max (i - 1, 0)], x0 = x[i], x1 = x[std::min (i + 1, last)], x2 = x[std::min (i + 2, last)];
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        y = ((c3 * t + c2) * t + c1) * t + x0;
        if (data->numChannels > 1)
            y = 0.5f * (y + data->channel (1)[i]);   // the bass is mono (channel 1 not interpolated: Jung's)
    }
    const double framesLeft = zoneEnd - 1 - pos;
    if (framesLeft < fadeFrames)
        y *= (float) (framesLeft / fadeFrames);
    pos += step;
    return y;
}
// 1.12.0: the looped read, as the general instrument's (GeneralInstrument::read): past the loop's end, back by whole
// loops; the last `fade` frames before the end fade into the same stretch before the start, so the jump back is
// continuous; each read evened out by the loop's gain curve, so the level holds where the loop starts. The bass's own
// reading otherwise: 4-point Hermite on channel 0, a stereo sample folded with channel 1 not interpolated.
float BassInstrument::Slot::readLooped()
{
    const auto& lp = *loop;
    const double loopLen = lp.end - lp.start;
    double rel = pos - zoneStart;
    if (rel >= lp.end)
    {
        rel = lp.start + std::fmod (rel - lp.start, loopLen);
        pos = zoneStart + rel;
    }
    const int len = zoneEnd - zoneStart;
    const float* x = data->channel (0) + zoneStart;
    const float* x1c = data->numChannels > 1 ? data->channel (1) + zoneStart : nullptr;
    const double step = loopStep;
    auto at = [&] (double p)
    {
        if (bandLimited)   // 1.21.0
        {
            const float y = sinc::read ([x] (int k) { return x[k]; }, 0, len, p, step);
            return x1c != nullptr ? 0.5f * (y + sinc::read ([x1c] (int k) { return x1c[k]; }, 0, len, p, step)) : y;
        }
        const int k = (int) std::floor (p);
        if (k < 0 || k + 2 >= len)
            return 0.0f;
        const float t = (float) (p - k);
        const float xm1 = x[std::max (0, k - 1)], x0 = x[k], x1 = x[k + 1], x2 = x[k + 2];
        const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        const float y = ((c3 * t + c2) * t + c1) * t + x0;
        return x1c != nullptr ? 0.5f * (y + x1c[k]) : y;
    };
    if (rel >= lp.end - lp.fade)
    {
        float out = 0.0f, in = 0.0f;
        lp.fadeGains ((float) ((rel - (lp.end - lp.fade)) / lp.fade), out, in);
        return out * at (rel) * lp.gainAt (rel) + in * at (rel - loopLen) * lp.gainAt (rel - loopLen);
    }
    return at (rel) * lp.gainAt (rel);
}
} // namespace sampleplay
