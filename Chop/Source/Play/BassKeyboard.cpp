#include "BassKeyboard.h"
#include <algorithm>
#include <cmath>

namespace sc
{
void BassKeyboard::prepare (double rate)
{
    if (rate > 0.0)
        hostRate = rate;
}

void BassKeyboard::setSample (std::shared_ptr<const sampleplay::PreparedBass> s)
{
    lock.lock();
    pending = std::move (s);
    hasPending = true;
    lock.unlock();
}

void BassKeyboard::releaseRetired()
{
    std::shared_ptr<const sampleplay::PreparedBass> old;
    lock.lock();
    old = std::move (retired);
    lock.unlock();
}

void BassKeyboard::noteOn (int key, float velocity)
{
    if (sample == nullptr)
        return;
    const int k = kind.load();
    const bool sustained = k == sampleplay::zonekind::longNote || k == sampleplay::zonekind::vibrato;   // (the same numbers as allKinds)
    const int special = sampleplay::zonekind::isSpecial (k) ? k : sampleplay::zonekind::none;
    const double rate = hostRate.load();
    const sampleplay::Timeline when { song, (double) song / rate * 2.0, 120.0, rate };
    settings.loop = loop.load();   // 0.32.0
    bass.noteOn ((float) (key + octave.load()), velocity, 1 << 30, false, when, sustained, -1, special);
    heldKey = key;
    soundingKey = key;
    // the played vibrato starts from the note's own pitch, with the pressure the key starts with (the last channel
    // pressure), as a general-instrument voice
    pressure = target = sharedPressure;
    vibDepth = 0.0;
    vibPhase = 0.0;
    bass.setPitchBend ((float) wheel);   // 0.33.0: the wheel where it is
}

void BassKeyboard::renderBass (float* const* out, int numOut, int from, int numFrames)
{
    const double rate = hostRate.load();
    // 0.30.0: while the played vibrato is (or may become) active, 16 frames at a time, the bend set before each;
    // otherwise in large blocks as before (the bass renders the same whatever the block size)
    const bool vibrating = target > 0.0f || pressure > 1.0e-4f || vibDepth > 1.0e-3 || wheel != 0.0 || wheelTarget != 0.0;
    if (vibrating)
    {
        const float pressureCoeff = 1.0f - (float) std::exp (-1.0 / (0.015 * rate));   // the general instrument's
        const double depthCoeff = 1.0 - std::exp (-1.0 / (0.15 * rate));
        const double step = 2.0 * 3.14159265358979323846 * sampleplay::GeneralInstrument::playedVibratoHz / rate;
        const double wheelCoeff = 1.0 - std::exp (-1.0 / (0.005 * rate));   // 0.33.0: as the general instrument's
        while (numFrames > 0)
        {
            const int n = std::min (numFrames, 16);
            double bend = 0.0;
            for (int i = 0; i < n; ++i)   // the same per-frame recurrences as a general-instrument voice
            {
                pressure += (target - pressure) * pressureCoeff;
                const double wanted = sampleplay::GeneralInstrument::playedVibratoDepth (pressure, false);
                vibDepth += (wanted - vibDepth) * depthCoeff;
                if (vibDepth < 0.05)
                    vibPhase = 0.0;
                else
                    vibPhase = std::fmod (vibPhase + step, 2.0 * 3.14159265358979323846);
                wheel += (wheelTarget - wheel) * wheelCoeff;
                if (std::abs (wheel - wheelTarget) < 1.0e-7)
                    wheel = wheelTarget;
                if (i == 0)
                    bend = (vibDepth < 0.05 ? 0.0 : vibDepth * std::sin (vibPhase) / 100.0) + wheel;   // semitones
            }
            bass.setPitchBend ((float) bend);
            renderChunk (out, numOut, from, n);
            from += n;
            numFrames -= n;
        }
        if (vibDepth < 1.0e-3 && target <= 0.0f && pressure < 1.0e-4f && wheel == 0.0 && wheelTarget == 0.0)
        {
            vibDepth = 0.0;
            pressure = 0.0f;
            bass.setPitchBend (0.0f);
        }
    }
    else
        renderChunk (out, numOut, from, numFrames);
    shownPressure = heldKey >= 0 ? pressure : releasedPressure;
    const int z = bass.currentZone();
    playingZoneIndex = z;
    // 0.31.0: for the aftertouch display (a releasing note shows its last pressure, greyed)
    shownKey = z >= 0 ? soundingKey : -1;
    shownHeld = heldKey >= 0;
    shownVibrato = vibDepth < 0.05 ? 0.0f : (float) vibDepth;
    shownTag = z >= 0 && sample != nullptr && (size_t) z < sample->zones->kinds.size() ? sample->zones->kinds[(size_t) z] : -1;
    if (heldKey >= 0 || z < 0)
        releasedPressure = pressure;
    playing = z >= 0 && sample != nullptr && (size_t) z < sample->zones->noteIndex.size() ? sample->zones->noteIndex[(size_t) z] : -1;
}

void BassKeyboard::renderChunk (float* const* out, int numOut, int from, int numFrames)
{
    const double rate = hostRate.load();
    while (numFrames > 0)
    {
        const int n = std::min (numFrames, (int) mono.size());
        std::fill (mono.begin(), mono.begin() + n, 0.0f);
        bass.render (mono.data(), n, { song, (double) song / rate * 2.0, 120.0, rate });
        for (int c = 0; c < numOut; ++c)
            for (int i = 0; i < n; ++i)
                out[c][from + i] += mono[(size_t) i];
        song += n;
        from += n;
        numFrames -= n;
    }
}

void BassKeyboard::render (float* const* out, int numOut, int numFrames, const sampleplay::NoteEvent* events, int numEvents)
{
    const double rate = hostRate.load();
    if (std::abs (rate - preparedRate) > 0.5)
    {
        bass.prepare ((float) rate);
        preparedRate = rate;
    }
    if (hasPending.load() && lock.tryLock())
    {
        retired = std::move (sample);   // freed later on the message thread
        sample = std::move (pending);
        hasPending = false;
        lock.unlock();
        bass.prepare ((float) rate);    // stops the note (its zone numbers belong to the old sample)
        bass.setSample (sample != nullptr ? &sample->sample : nullptr);
        ready = sample != nullptr && ! sample->sample.markers.empty();
        heldKey = -1;
    }
    int done = 0;
    for (int e = 0; e < numEvents; ++e)
    {
        const auto& ev = events[e];
        const int at = std::clamp (ev.offset, done, numFrames);
        renderBass (out, numOut, done, at - done);
        done = at;
        if (ev.type == sampleplay::NoteEvent::on)
            noteOn (ev.key, ev.velocity);
        else if (ev.type == sampleplay::NoteEvent::off)
        {
            if (ev.key == heldKey)
            {
                bass.release();   // (the vibrato goes on through the release, as a releasing general voice's)
                heldKey = -1;
            }
        }
        else if (ev.type == sampleplay::NoteEvent::pressure)   // 0.30.0: the held key's (or every key's) pressure
        {
            const float v = std::clamp (ev.velocity, 0.0f, 1.0f);
            if (ev.key < 0)
                sharedPressure = v;
            if (heldKey >= 0 && (ev.key < 0 || ev.key == heldKey))
                target = v;
        }
        else if (ev.type == sampleplay::NoteEvent::bend)   // 0.33.0: the pitch wheel, +-2 semitones
            wheelTarget = 2.0 * std::clamp ((double) ev.velocity, -1.0, 1.0);
        else if (ev.type == sampleplay::NoteEvent::allOff)
        {
            bass.stopNow();
            heldKey = -1;
        }
    }
    renderBass (out, numOut, done, numFrames - done);
}
int BassKeyboard::keyViews (sampleplay::GeneralInstrument::KeyView* out, int max) const
{
    const int key = shownKey.load();
    if (key < 0 || max < 1)
        return 0;
    out[0].key = key;
    out[0].pressure = shownPressure.load();
    out[0].held = shownHeld.load();
    out[0].tag = shownTag.load();
    out[0].vibratoCents = shownVibrato.load();
    return 1;
}
} // namespace sc
