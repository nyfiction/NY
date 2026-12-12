#include <SamplePlay/GeneralInstrument.h>
#include <SamplePlay/Sinc.h>
#include <algorithm>
#include <cmath>

namespace sampleplay
{
void GeneralInstrument::prepare (double rate)
{
    if (rate > 0.0)
        hostRate = rate;
    sinc::table();   // 1.21.0: made here, not on the audio thread
}

void GeneralInstrument::setZones (std::shared_ptr<const PreparedZones> z)
{
    lock.lock();
    pending = std::move (z);
    lock.unlock();
}

void GeneralInstrument::releaseRetired()
{
    std::shared_ptr<const PreparedZones> old;
    lock.lock();
    old = std::move (retired);
    lock.unlock();
    // `old` (and the audio its owner holds) is freed here, not on the audio thread
}

void GeneralInstrument::fadeOut (Voice& v, double seconds)
{
    if (! v.active || zones == nullptr)
        return;
    const int len = std::max (1, (int) (seconds * hostRate.load()));
    if (v.fadeLeft < 0 || v.fadeLeft > len)
    {
        v.fadeLeft = len;
        v.fadeLength = len;
    }
}

int GeneralInstrument::freeSlot() const
{
    for (int i = 0; i < (int) pool.size(); ++i)
        if (! pool[(size_t) i].active)
            return i;
    return -1;
}

void GeneralInstrument::noteOn (int key, float velocity)
{
    if (zones == nullptr)
        return;
    const float note = (float) (key + octave.load());
    const int tag = kind.load();
    // dynamic: the long or the vibrato take, by the key's pressure as it is pressed (the last channel pressure)
    const bool dynamic = tag == dynamicKind;
    bool wantVibrato = false, hasVibrato = false;
    int z = -1, usedTag = tag;
    if (dynamic)
    {
        const int64_t when = (turns++) * 64;
        const int zl = pick::byKind (*zones, note, dynamicLong.load(), when);
        int zv = pick::byKind (*zones, note, dynamicVibrato.load(), when);
        if (const int reach = vibratoReach.load(); reach >= 0 && zv >= 0 && zl >= 0 && std::abs (zones->roots[zv] - zones->roots[zl]) > reach)
            zv = -1;   // 1.11.0: too far from the long take: the played vibrato instead
        hasVibrato = zv >= 0;
        wantVibrato = hasVibrato && (sharedPressure >= vibratoFrom || zl < 0);
        z = wantVibrato ? zv : zl;
        usedTag = wantVibrato ? dynamicVibrato.load() : dynamicLong.load();
        if (z < 0)   // 1.18.0: neither a long nor a vibrato take near: the nearest take of any kind (played vibrato on top)
            z = pick::anyKind (*zones, note, when);
    }
    else
        z = pick::byKind (*zones, note, tag, (turns++) * 64);
    const int count = std::clamp (voices.load(), 1, maxVoices);
    int slot = 0;
    if (count == 1)
    {
        // mono (as Sample Cutter's player always was): the newest voice fades (the crossfade, or silence if missing);
        // the new note goes to the other of two slots (unless that one is still crossfading out of a dynamic change)
        fadeOut (pool[(size_t) current], 0.005);
        for (auto& v : pool)   // 1.8.0: a take change's outgoing voice too (it would sound on for up to 400 ms)
            if (v.active && v.powerFade)
            {
                v.powerFade = false;
                fadeOut (v, 0.005);
            }
        slot = 1 - std::min (current, 1);
        if (current > 1 || (pool[(size_t) slot].active && pool[(size_t) slot].powerFade))
            if (const int f = freeSlot(); f >= 0)
                slot = f;
    }
    else
    {
        // the same key again: restart it (its old voice crossfades out); past the count, the oldest sounding fades
        int sounding = 0;
        for (auto& v : pool)
        {
            if (v.active && v.key == key && (v.fadeLeft < 0 || v.powerFade))   // (held or releasing: restarted)
            {
                v.powerFade = false;   // (a take change's outgoing voice of this key goes too)
                fadeOut (v, 0.005);
            }
            sounding += v.held();
        }
        while (z >= 0 && sounding >= count)
        {
            Voice* oldest = nullptr;
            for (auto& v : pool)
                if (v.held() && (oldest == nullptr || v.order < oldest->order))
                    oldest = &v;
            if (oldest == nullptr)
                break;
            fadeOut (*oldest, 0.005);
            --sounding;
        }
        // a free slot, else the one closest to the end of its fade
        slot = freeSlot();
        if (slot < 0)
        {
            slot = 0;
            for (int i = 1; i < (int) pool.size(); ++i)
                if (pool[(size_t) i].fadeLeft >= 0 && (pool[(size_t) slot].fadeLeft < 0 || pool[(size_t) i].fadeLeft < pool[(size_t) slot].fadeLeft))
                    slot = i;
            if (pool[(size_t) slot].fadeLeft < 0)   // 1.9.0: none fading out: the quietest releasing voice (never a held key)
                for (int i = 0; i < (int) pool.size(); ++i)
                    if (pool[(size_t) i].releasing && (! pool[(size_t) slot].releasing || pool[(size_t) i].envLevel < pool[(size_t) slot].envLevel))
                        slot = i;
        }
    }
    if (z < 0)
    {
        missingNote = (int) note;
        missingKind = usedTag;
        ++missingCount;
        return;
    }
    const bool withEnvelope = envelope.load() && loop.load();   // (General with Loop: the owner)
    start (slot, z, key, note, velocity, 0, withEnvelope);
    if (withEnvelope)
        startEnvelope (pool[(size_t) slot]);
    if (dynamic || pressureVibrato.load())   // 1.18.0: or any kind, with pressureVibrato: the played vibrato by pressure
    {
        auto& v = pool[(size_t) slot];
        v.dynamic = true;
        v.onVibrato = dynamic && wantVibrato;
        v.hasVibrato = dynamic && hasVibrato;   // (no take changes outside dynamicKind)
        v.pressure = v.target = sharedPressure;
    }
}

void GeneralInstrument::startEnvelope (Voice& v) const
{
    const double host = hostRate.load();
    v.env = true;
    v.releasing = false;
    v.envStage = 0;
    v.envLevel = 0.0f;
    v.envSustain = std::clamp (envSustain.load(), 0.0f, 1.0f);
    v.envAttackStep = 1.0f / (float) std::max (1.0, envAttack.load() * host);
    // decay and release: exponential, reaching 99 % of the way in their time (time constant / 4.6)
    v.envDecayCoeff = (float) std::exp (-4.6 / std::max (1.0, envDecay.load() * host));
    v.envReleaseCoeff = (float) std::exp (-4.6 / std::max (1.0, envRelease.load() * host));
}

void GeneralInstrument::start (int slot, int z, int key, float note, float velocity, int64_t elapsed, bool fromSteady)
{
    const double host = hostRate.load();
    current = slot;
    auto& v = pool[(size_t) slot];
    v = {};
    v.active = true;
    v.zone = z;
    v.key = key;
    v.note = note;
    v.velocity = velocity;
    v.order = turns;
    v.advance = zones->rate / host;
    v.step = v.advance * std::exp2 ((note - (float) zones->roots[z]) / 12.0);
    v.gain = 0.35f + 0.65f * std::clamp (velocity, 0.0f, 1.0f);
    v.looping = loop.load() && set->loops[(size_t) z].valid();
    v.keep = pitchMode.load() == keepLength && std::abs (v.step / v.advance - 1.0) > 1.0e-6;
    v.elapsed = elapsed;
    v.wheel = wheelSemis;   // 1.13.0: a key pressed with the wheel moved starts bent
    // 1.9.0: with the envelope, from where the take has settled (its attack skipped)
    const double base = fromSteady ? (double) set->loops[(size_t) z].steady : 0.0;
    if (elapsed > 0 || base > 0.0)   // dynamic: the other take joins at the same point in time
    {
        v.pos = base + (double) elapsed * v.step;
        v.t = base + (double) elapsed * v.advance;
    }
    if (v.keep)
    {
        // grains of 2 periods (in output frames), a new one every half; the first starts at full weight (no fade-in
        // of the attack): it is set half-way through its window, reading from the zone's start (or the timeline)
        v.period = set->periods[(size_t) z];
        if (v.looping)   // a whole number of periods per loop, or grains either side of the seam would be out of phase
        {
            const auto& lp = set->loops[(size_t) z];
            v.period = (lp.end - lp.start) / std::max (1.0, std::round ((lp.end - lp.start) / v.period));
        }
        v.grainLength = 2 * (int) std::clamp (std::ceil (v.period / v.advance), 0.015 * host, 0.1 * host);
        v.grains[0] = { true, elapsed > 0 || base > 0.0 ? v.t - v.step * (v.grainLength / 2) : -v.step * (v.grainLength / 2), v.grainLength / 2 };
        v.newest = 0;
        v.sinceGrain = v.grainLength / 2;   // the second grain starts at once
    }
    playingZoneIndex = z;
    playing = zones->noteIndex != nullptr ? zones->noteIndex[z] : z;
}

void GeneralInstrument::pressureFor (int key, float value)
{
    value = std::clamp (value, 0.0f, 1.0f);
    if (key < 0)
        sharedPressure = value;
    for (auto& v : pool)   // held keys only (not those fading out)
        if (v.held() && (key < 0 || v.key == key))
            v.target = value;
}

float GeneralInstrument::levelAt (int z, double pos, bool looping) const
{
    const auto& lp = set->loops[(size_t) z];
    if (lp.level.empty())
        return 0.0f;
    const bool loops = looping && lp.valid();
    if (loops && pos >= lp.end)
        pos = lp.start + std::fmod (pos - lp.start, (double) (lp.end - lp.start));
    const int b = std::clamp ((int) (pos / lp.block), 0, (int) lp.level.size() - 1);
    return lp.level[(size_t) b] * (loops ? lp.gainAt (pos) : 1.0f);
}

void GeneralInstrument::align (const Voice& from, Voice& to, int fadeFrames)
{
    // what `from` reads next (its newest grain in keep length) and what `to` would read: the offset (zone frames of
    // `to`, within half its period either way) where the two waveforms best agree over ~2 periods of the note
    auto reading = [] (const Voice& v)
    {
        if (! v.keep)
            return v.pos;
        const auto& g = v.grains[v.newest];
        return g.src + v.step * g.age + g.bend;
    };
    const double host = hostRate.load();
    const double hz = 440.0 * std::exp2 ((from.note - 69.0) / 12.0);
    const int n = std::clamp ((int) (2.0 * host / hz), 32, (int) scratch.size());
    const double ra = reading (from), rb = reading (to);
    for (int i = 0; i < n; ++i)
        scratch[(size_t) i] = read (from.zone, ra + from.step * i, 0, from.looping, from.step);
    const double period = set->periods[(size_t) to.zone];
    auto corr = [&] (double d)
    {
        double ab = 0.0;
        for (int i = 0; i < n; i += 2)
            ab += (double) scratch[(size_t) i] * read (to.zone, rb + d + to.step * i, 0, to.looping, to.step);
        return ab;
    };
    const double half = 0.5 * period, coarse = std::max (1.0, period / 48.0);
    double best = 0.0, bestScore = -1.0e300;
    for (double d = -half; d <= half; d += coarse)
        if (const double c = corr (d); c > bestScore)
        {
            bestScore = c;
            best = d;
        }
    for (double d = best - coarse; d <= best + coarse; d += 0.5)
        if (const double c = corr (d); c > bestScore)
        {
            bestScore = c;
            best = d;
        }
    if (to.keep)
        to.grains[0].src += best;
    else
        to.pos += best;
    // the loudness correction: both voices rendered ahead over the fade (copies: as they will sound, gains, grains and
    // all), per block their powers Pa, Pb and how they add (Pab); the crossfade (cos a, sin b) sums to
    // a^2 Pa + b^2 Pb + 2ab Pab, which should be the level gliding from one to the other, (1 - x) Pa + x Pb
    const int frames = std::min (fadeFrames, (int) simFrom.size());
    std::fill (simFrom.begin(), simFrom.begin() + frames, 0.0f);
    std::fill (simTo.begin(), simTo.begin() + frames, 0.0f);
    {
        Voice a = from, b = to;
        a.fadeLeft = b.fadeLeft = a.fadeInLeft = b.fadeInLeft = -1;
        float* pa[] { simFrom.data() };
        float* pb[] { simTo.data() };
        renderVoice (a, pa, 1, 0, frames);
        renderVoice (b, pb, 1, 0, frames);
    }
    const int blocks = (int) to.xnorm.size() - 1;
    const int blk = std::max (1, frames / blocks), win = std::max (16, blk);
    for (int k = 0; k <= blocks; ++k)
    {
        const int c = k * blk;
        double pa = 0.0, pb = 0.0, pab = 0.0;
        for (int i = std::max (0, c - win / 2); i < std::min (frames, c + win / 2); ++i)
        {
            pa += (double) simFrom[(size_t) i] * simFrom[(size_t) i];
            pb += (double) simTo[(size_t) i] * simTo[(size_t) i];
            pab += (double) simFrom[(size_t) i] * simTo[(size_t) i];
        }
        const double x = std::clamp ((double) c / frames, 0.0, 1.0), th = xfadeShape (x) * 1.5707963267948966;
        const double ga = std::cos (th), gb = std::sin (th);
        const double sum = ga * ga * pa + gb * gb * pb + 2.0 * ga * gb * pab, wanted = (1.0 - x) * pa + x * pb;
        to.xnorm[(size_t) k] = sum > 1.0e-12 && wanted > 1.0e-12 ? (float) std::clamp (std::sqrt (wanted / sum), 0.5, 2.0) : 1.0f;
    }
    to.xnormBlock = blk;
}

void GeneralInstrument::switchTakes()
{
    if (zones == nullptr)
        return;
    const int fade = std::max (1, (int) (takeChangeSeconds * hostRate.load()));   // 1.8.0: 400 ms (was 150)
    for (int i = 0; i < (int) pool.size(); ++i)
    {
        auto& v = pool[(size_t) i];
        if (! v.active || ! v.dynamic || ! v.hasVibrato || v.fadeLeft >= 0 || v.fadeInLeft > 0 || v.releasing)
            continue;   // (1.8.0: a change still fading in finishes first; the pressure is read again then)
        const bool want = v.onVibrato ? v.pressure >= vibratoBelow : v.pressure >= vibratoFrom;
        if (want == v.onVibrato)
            continue;
        const int z = pick::byKind (*zones, v.note, want ? dynamicVibrato.load() : dynamicLong.load(), (v.order - 1) * 64);   // the same turn as at the press
        const int slot = freeSlot();
        if (z < 0 || slot < 0)
            continue;
        const int was = current;
        start (slot, z, v.key, v.note, v.velocity, v.elapsed, v.env);
        auto& n = pool[(size_t) slot];
        if (v.env)   // the envelope goes on where it is
        {
            n.env = true;
            n.envStage = v.envStage;
            n.envLevel = v.envLevel;
            n.envSustain = v.envSustain;
            n.envAttackStep = v.envAttackStep;
            n.envDecayCoeff = v.envDecayCoeff;
            n.envReleaseCoeff = v.envReleaseCoeff;
        }
        if (! n.looping && (n.keep ? n.t : n.pos) + 3 >= zones->zoneLength (z))
        {
            n.active = false;   // the other take has ended by now: stay
            current = was;
            continue;
        }
        if (was != i)
            current = was;      // not the newest key: the display stays on the newest
        n.order = v.order;      // as old as the key (stealing takes the oldest key)
        // the new take at the old one's level here (the takes were levelled on their first 300 ms only)
        const float la = levelAt (v.zone, v.keep ? v.t : v.pos, v.looping), lb = levelAt (z, n.keep ? n.t : n.pos, n.looping);
        n.gain = v.gain * (la > 0.0f && lb > 0.0f ? std::clamp (la / lb, 0.5f, 2.0f) : 1.0f);
        n.vibDepth = v.vibDepth;
        align (v, n, fade);
        n.dynamic = n.hasVibrato = true;
        n.onVibrato = want;
        n.pressure = v.pressure;
        n.target = v.target;
        n.vibPhase = v.vibPhase;
        n.fadeInLeft = n.fadeInLength = fade;
        v.powerFade = true;     // cos / sin, corrected by xnorm (the outgoing voice shares the curve)
        v.xnorm = n.xnorm;
        v.xnormBlock = n.xnormBlock;
        v.fadeLeft = v.fadeLength = fade;
    }
}

void GeneralInstrument::noteOff (int key)
{
    for (auto& v : pool)
        if (v.held() && v.key == key)
        {
            if (v.env)   // 1.9.0: the envelope's release
            {
                v.releasing = true;
                v.envStage = 3;
            }
            else
                fadeOut (v, 0.060);
        }
}

float GeneralInstrument::read (int z, double pos, int ch, bool looping, double step) const
{
    const auto& zs = *zones;
    const int a = zs.zoneStart (z), len = zs.zoneEnd (z) - a;
    const float* x = zs.channels[std::min (ch, zs.numChannels - 1)];
    const bool limited = bandLimited.load (std::memory_order_relaxed);
    auto at = [&] (double p)
    {
        if (limited)   // 1.21.0: band-limited (Sinc.h)
            return sinc::read ([&] (int k) { return x[a + k]; }, 0, len, p, step);
        const int k = (int) std::floor (p);
        if (k < 0 || k + 2 >= len)
            return 0.0f;
        const float t = (float) (p - k);
        const float xm1 = x[a + std::max (0, k - 1)], x0 = x[a + k], x1 = x[a + k + 1], x2 = x[a + k + 2];
        const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    };
    if (! looping)
        return at (pos);
    // the loop: past the end, back by whole loops; the last `fade` frames before the end fade into the same stretch
    // before the start, so the jump back to the start is continuous (each read evened out by the loop's gain curve,
    // so the level holds where the loop starts)
    const auto& lp = set->loops[(size_t) z];
    const double loopLen = lp.end - lp.start;
    if (pos >= lp.end)
        pos = lp.start + std::fmod (pos - lp.start, loopLen);
    if (pos >= lp.end - lp.fade)
    {
        float out = 0.0f, in = 0.0f;
        lp.fadeGains ((float) ((pos - (lp.end - lp.fade)) / lp.fade), out, in);
        return out * at (pos) * lp.gainAt (pos) + in * at (pos - loopLen) * lp.gainAt (pos - loopLen);
    }
    return at (pos) * lp.gainAt (pos);
}

void GeneralInstrument::renderVoices (float* const* out, int numOut, int from, int numFrames)
{
    if (zones == nullptr || numFrames <= 0)
        return;
    for (auto& v : pool)
        if (v.active)
            renderVoice (v, out, numOut, from, numFrames);
    showNewest();
}

void GeneralInstrument::renderVoice (Voice& v, float* const* out, int numOut, int from, int numFrames) const
{
    const auto& zs = *zones;
    // a single output channel: a stereo take folded to (L + R) / 2
    const bool fold = numOut == 1 && zs.numChannels >= 2;
    const double host = hostRate.load();
    const float pressureCoeff = 1.0f - (float) std::exp (-1.0 / (0.015 * host));   // ~15 ms (Mug Synth's)
    const double vibratoStep = 2.0 * 3.14159265358979323846 * playedVibratoHz / host;
    const double depthCoeff = 1.0 - std::exp (-1.0 / (0.15 * host));   // the played vibrato's depth glides (~150 ms)
    const double wheelCoeff = 1.0 - std::exp (-1.0 / (0.005 * host));  // 1.13.0: the pitch wheel, smoothed ~5 ms
    const double wheelTo = wheelSemis;
    auto xfade = [] (const Voice& w, int left, int length, bool incoming)   // cos / sin x the loudness correction
    {
        const float progress = 1.0f - (float) left / (float) length;
        const float th = (float) xfadeShape (progress) * 1.5707963f;
        const float at = (float) (length - left) / (float) w.xnormBlock;
        const int k = std::clamp ((int) at, 0, (int) w.xnorm.size() - 2);
        const float f = std::clamp (at - (float) k, 0.0f, 1.0f);
        const float norm = w.xnorm[(size_t) k] + f * (w.xnorm[(size_t) k + 1] - w.xnorm[(size_t) k]);
        return (incoming ? std::sin (th) : std::cos (th)) * norm;
    };
    {
        const int len = zs.zoneLength (v.zone);
        const int half = v.grainLength / 2;
        auto sample = [&] (int c, auto&& readAt)
        { return fold ? 0.5f * (readAt (0) + readAt (1)) : readAt (c); };
        for (int i = 0; i < numFrames; ++i)
        {
            const double where = v.keep ? v.t : v.pos;
            if ((! v.looping && where + 3 >= len) || v.fadeLeft == 0)
            {
                v.active = false;
                break;
            }
            float g = v.gain;
            if (v.env)   // 1.9.0: the ADSR
            {
                switch (v.envStage)
                {
                    case 0: v.envLevel += v.envAttackStep; if (v.envLevel >= 1.0f) { v.envLevel = 1.0f; v.envStage = 1; } break;
                    case 1: v.envLevel = v.envSustain + (v.envLevel - v.envSustain) * v.envDecayCoeff;
                            if (std::abs (v.envLevel - v.envSustain) < 1.0e-4f) { v.envLevel = v.envSustain; v.envStage = 2; } break;
                    case 2: break;
                    default: v.envLevel *= v.envReleaseCoeff; break;
                }
                if (v.envStage == 3 && v.envLevel < 1.0e-4f)   // -80 dB: done
                {
                    v.active = false;
                    break;
                }
                g *= v.envLevel;
            }
            double bendMul = 1.0;   // dynamic: the played vibrato
            if (v.dynamic)
            {
                v.pressure += (v.target - v.pressure) * pressureCoeff;
                const double wanted = playedVibratoDepth (v.pressure, v.hasVibrato);
                v.vibDepth += (wanted - v.vibDepth) * depthCoeff;
                if (v.vibDepth < 0.05)
                    v.vibPhase = 0.0;   // no vibrato: the next one starts from the note's own pitch
                else
                {
                    bendMul = std::exp2 (v.vibDepth * std::sin (v.vibPhase) / 1200.0);
                    v.vibPhase = std::fmod (v.vibPhase + vibratoStep, 2.0 * 3.14159265358979323846);
                }
                ++v.elapsed;
                if (v.fadeInLeft > 0)
                {
                    g *= xfade (v, v.fadeInLeft, v.fadeInLength, true);
                    --v.fadeInLeft;
                }
            }
            // 1.13.0: the pitch wheel (only while it is or was off centre: otherwise exactly as before)
            const bool wheelOn = v.wheel != 0.0 || wheelTo != 0.0;
            if (wheelOn)
            {
                v.wheel += (wheelTo - v.wheel) * wheelCoeff;
                if (std::abs (v.wheel - wheelTo) < 1.0e-7)
                    v.wheel = wheelTo;
                bendMul *= std::exp2 (v.wheel / 12.0);
            }
            if (v.fadeLeft > 0)
            {
                g *= v.powerFade ? xfade (v, v.fadeLeft, v.fadeLength, false) : (float) v.fadeLeft / (float) v.fadeLength;
                --v.fadeLeft;
            }
            if (! v.keep)
            {
                const double speed = v.dynamic || wheelOn ? v.step * bendMul : v.step;
                for (int c = 0; c < numOut; ++c)
                    out[c][from + i] += sample (c, [&] (int ch) { return read (v.zone, v.pos, ch, v.looping, speed); }) * g;
                v.pos += v.dynamic || wheelOn ? v.step * bendMul : v.step;
                continue;
            }
            // keep length: start a grain every half grain, in phase with the newest one, near the timeline (so its
            // middle reads where the timeline will be then)
            if (v.sinceGrain >= half)
            {
                const auto& prev = v.grains[v.newest];
                const double reading = prev.src + v.step * prev.age + prev.bend;
                const double target = v.t + (v.advance - v.step) * half;
                double s = reading + std::round ((target - reading) / v.period) * v.period;
                while (s < 0.0)
                    s += v.period;
                v.newest = 1 - v.newest;
                v.grains[v.newest] = { true, s, 0, 0.0 };
                v.sinceGrain = 0;
            }
            const double grainSpeed = v.dynamic || wheelOn ? v.step * bendMul : v.step;
            for (int c = 0; c < numOut; ++c)
            {
                float sum = 0.0f;
                for (const auto& gr : v.grains)
                    if (gr.active)
                    {
                        const float w = std::sin (3.14159265358979323846f * (float) gr.age / (float) v.grainLength);
                        sum += w * w * sample (c, [&] (int ch) { return read (v.zone, gr.src + v.step * gr.age + gr.bend, ch, v.looping, grainSpeed); });
                    }
                out[c][from + i] += sum * g;
            }
            for (auto& gr : v.grains)
            {
                if ((v.dynamic || wheelOn) && gr.active)
                    gr.bend += v.step * (bendMul - 1.0);
                if (gr.active && ++gr.age >= v.grainLength)
                    gr.active = false;
            }
            ++v.sinceGrain;
            v.t += v.advance;
        }
    }
}

void GeneralInstrument::showNewest()
{
    const auto& zs = *zones;
    // what is playing: the newest voice while it sounds, else any other still sounding, else nothing
    if (! pool[(size_t) current].active)
    {
        int other = -1;
        for (int i = 0; i < (int) pool.size(); ++i)
            if (pool[(size_t) i].active && (other < 0 || pool[(size_t) i].order > pool[(size_t) other].order))
                other = i;
        if (other < 0)
        {
            playing = -1;
            playingZoneIndex = -1;
        }
        else
        {
            current = other;
            playingZoneIndex = pool[(size_t) other].zone;
            playing = zs.noteIndex != nullptr ? zs.noteIndex[pool[(size_t) other].zone] : pool[(size_t) other].zone;
        }
    }
}

void GeneralInstrument::render (float* const* out, int numOut, int numFrames, const NoteEvent* events, int numEvents)
{
    if (lock.tryLock())
    {
        if (pending != nullptr)
        {
            retired = std::move (set);     // freed later, off the audio thread
            set = std::move (pending);
            zones = set != nullptr ? &set->view : nullptr;
            zoneCount = zones != nullptr ? zones->count : 0;
            for (auto& v : pool)
                v.active = false;          // its zone numbers belong to the old set
            playing = -1;
            playingZoneIndex = -1;
        }
        lock.unlock();
    }
    if (stopAll.exchange (false))
        for (auto& v : pool)
            fadeOut (v, 0.010);
    int done = 0;
    for (int e = 0; e < numEvents; ++e)
    {
        const auto& ev = events[e];
        const int at = std::clamp (ev.offset, done, numFrames);
        renderVoices (out, numOut, done, at - done);
        done = at;
        switchTakes();
        if (ev.type == NoteEvent::on)
            noteOn (ev.key, ev.velocity);
        else if (ev.type == NoteEvent::pressure)
            pressureFor (ev.key, ev.velocity);
        else if (ev.type == NoteEvent::off)
            noteOff (ev.key);
        else if (ev.type == NoteEvent::bend)   // 1.13.0
            wheelSemis = std::clamp (ev.velocity, -1.0f, 1.0f) * bendRange.load();
        else
            for (auto& v : pool)
                fadeOut (v, 0.010);
    }
    renderVoices (out, numOut, done, numFrames - done);
    switchTakes();
    const auto& newest = pool[(size_t) current];
    newestPressure = newest.active && newest.dynamic ? newest.pressure : 0.0f;
    envStageNow = newest.active && newest.env ? newest.envStage : -1;
    envLevelNow = newest.active && newest.env ? newest.envLevel : 0.0f;
    publishKeys();
}

void GeneralInstrument::publishKeys()
{
    // one entry per sounding key: its held voice (or, released, its fading one); a take change's outgoing voice is
    // left out (the same key's incoming voice stands for it)
    int n = 0;
    for (const auto& v : pool)
    {
        if (! v.active || v.powerFade || n >= (int) monitor.size())
            continue;
        bool seen = false;
        for (int i = 0; i < n && ! seen; ++i)
            seen = monitor[(size_t) i].key.load (std::memory_order_relaxed) == v.key;
        if (seen)
            continue;
        auto& m = monitor[(size_t) n++];
        m.key.store (v.key, std::memory_order_relaxed);
        m.tag.store (zones != nullptr && zones->tags != nullptr ? zones->tags[v.zone] : -1, std::memory_order_relaxed);
        m.pressure.store (v.dynamic ? v.pressure : 0.0f, std::memory_order_relaxed);
        m.vibrato.store ((float) v.vibDepth, std::memory_order_relaxed);
        m.held.store (v.held(), std::memory_order_relaxed);
        m.zone.store (v.zone, std::memory_order_relaxed);   // 1.14.0
        m.root.store (zones != nullptr && v.zone >= 0 && v.zone < zones->count ? zones->roots[v.zone] : -1, std::memory_order_relaxed);
        m.note.store (zones != nullptr && zones->noteIndex != nullptr && v.zone >= 0 && v.zone < zones->count ? zones->noteIndex[v.zone] : -1,
                      std::memory_order_relaxed);
    }
    for (int i = n; i < (int) monitor.size(); ++i)
        monitor[(size_t) i].key.store (-1, std::memory_order_relaxed);
}

int GeneralInstrument::keyViews (KeyView* out, int max) const
{
    int n = 0;
    for (const auto& m : monitor)
    {
        const int key = m.key.load (std::memory_order_relaxed);
        if (key < 0 || n >= max)
            continue;
        out[n++] = { key, m.pressure.load (std::memory_order_relaxed), m.held.load (std::memory_order_relaxed),
                     m.tag.load (std::memory_order_relaxed), m.vibrato.load (std::memory_order_relaxed),
                     m.zone.load (std::memory_order_relaxed), m.root.load (std::memory_order_relaxed), m.note.load (std::memory_order_relaxed) };
    }
    return n;
}
} // namespace sampleplay
