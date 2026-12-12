#include "ChordKeyboard.h"
#include <algorithm>
#include <cstdlib>

namespace sc
{
std::shared_ptr<const PreparedChords> chordSampleOf (const Audio& audio, const Analysis& analysis, const std::function<void (float)>& progress)
{
    auto p = std::make_shared<PreparedChords>();
    Analysis only = analysis;   // the chord takes alone
    for (auto& n : only.notes)
        if (! n.chord.valid())
            n.excluded = true;
    auto zs = std::make_shared<ZoneSet> (renderTakes (audio, only));
    for (int z = 0; z < zs->zones(); ++z)
    {
        zs->tags[(size_t) z] = z;   // each take its own tag: the keyboard asks for one take
        const int k = zs->noteIndex[(size_t) z];
        p->chords.push_back (k >= 0 && k < (int) only.notes.size() ? only.notes[(size_t) k].chord : ChordInfo {});
        p->noteIndex.push_back (k);
    }
    p->zones = sampleplay::prepareZones (std::move (zs), ChordKeyboard::chordLoops(), progress);   // 0.44.0: chord loops
    return p;
}

int ChordKeyboard::shiftFor (int exact)
{
    if (exact >= -maxShiftDown && exact <= maxShiftUp)
        return exact;
    const int folded = ((exact % 12) + 12) % 12;   // the chord's own pitch, in the octave nearest the take
    return folded > 6 ? folded - 12 : folded;
}

int ChordKeyboard::pick (const PreparedChords& t, const ChordInfo& wanted, int64_t turn, int& transpose)
{
    transpose = 0;
    if (! wanted.valid())
        return -1;
    // 0.39.0 (the owner): the closest chord type first; among those, a take within 5 semitones down / 8 up of the keys'
    // pitch (the nearest); if none is, the take moved the least once the chord is put in the octave nearest it
    int bestQuality = 1 << 20, bestOutside = 2, bestDistance = 1 << 20;
    std::array<int, 64> ties {};
    int count = 0;
    for (int z = 0; z < (int) t.chords.size(); ++z)
    {
        const auto& c = t.chords[(size_t) z];
        if (! c.valid())
            continue;
        const int q = chordQualityDistance (wanted.quality, c.quality);
        const int exact = wanted.rootNote - c.rootNote;
        const int outside = shiftFor (exact) != exact ? 1 : 0;
        const int d = std::abs (shiftFor (exact));
        const bool better = q < bestQuality || (q == bestQuality && (outside < bestOutside || (outside == bestOutside && d < bestDistance)));
        if (better)
        {
            bestQuality = q;
            bestOutside = outside;
            bestDistance = d;
            count = 0;
        }
        if (q == bestQuality && outside == bestOutside && d == bestDistance && count < (int) ties.size())
            ties[(size_t) count++] = z;
    }
    if (count == 0)
        return -1;
    const int z = ties[(size_t) sampleplay::turnIndex (turn, count)];
    transpose = shiftFor (wanted.rootNote - t.chords[(size_t) z].rootNote);
    return z;
}

void ChordKeyboard::prepare (double rate)
{
    if (rate > 0.0)
        hostRate = rate;
    sound.prepare (rate);
    sound.bendRange = bendSemitones;   // 0.44.0: the wheel (+-2) + the played vibrato (+-1)
}

void ChordKeyboard::setChords (std::shared_ptr<const PreparedChords> c)
{
    // the instrument's zones first (it hands them over itself), then the table that names them
    sound.setZones (c != nullptr ? c->zones : nullptr);
    lock.lock();
    pending = std::move (c);
    hasPending = true;
    lock.unlock();
}

void ChordKeyboard::releaseRetired()
{
    std::shared_ptr<const PreparedChords> old;
    lock.lock();
    old = std::move (retired);
    lock.unlock();
    sound.releaseRetired();
}

float ChordKeyboard::target() const
{
    float t = sharedPressure;
    for (int k = 0; k < 128; ++k)
        if (held[(size_t) k])
            t = std::max (t, keyPressure[(size_t) k]);
    return heldCount > 0 ? t : 0.0f;
}

void ChordKeyboard::renderWithVibrato (float* const* out, int numOut, int from, int numFrames)
{
    // 0.44.0: the played vibrato (+ the wheel) on the pitch-bend input, set every 32 frames (the instrument smooths it)
    const double rate = hostRate.load();
    const float goal = target();
    const bool active = goal > 0.0f || pressure > 1.0e-4f || vibDepth > 1.0e-3;
    if (! active)
    {
        renderSound (out, numOut, from, numFrames);
        return;
    }
    const float pressureCoeff = 1.0f - (float) std::exp (-1.0 / (0.015 * rate));
    const double depthCoeff = 1.0 - std::exp (-1.0 / (0.15 * rate));
    const double step = 2.0 * 3.14159265358979323846 * sampleplay::GeneralInstrument::playedVibratoHz / rate;
    int done = 0;
    while (done < numFrames)
    {
        const int n = std::min (32, numFrames - done);
        for (int i = 0; i < n; ++i)
        {
            pressure += (goal - pressure) * pressureCoeff;
            vibDepth += (sampleplay::GeneralInstrument::playedVibratoDepth (pressure, false) - vibDepth) * depthCoeff;
            vibPhase = vibDepth < 0.05 ? 0.0 : std::fmod (vibPhase + step, 2.0 * 3.14159265358979323846);
        }
        const double semis = (vibDepth < 0.05 ? 0.0 : vibDepth * std::sin (vibPhase) / 100.0) + wheel;
        if (queued < (int) queue.size())
            queue[(size_t) queued++] = { 0, sampleplay::NoteEvent::bend, 0, (float) std::clamp (semis / bendSemitones, -1.0, 1.0) };
        renderSound (out, numOut, from + done, n);
        done += n;
    }
    if (goal <= 0.0f && pressure < 1.0e-4f && vibDepth < 1.0e-3)
    {
        pressure = 0.0f;
        vibDepth = 0.0;
        vibPhase = 0.0;
    }
}

int ChordKeyboard::keyViews (sampleplay::GeneralInstrument::KeyView* out, int max) const
{
    if (max <= 0 || shownKey.load() < 0)
        return 0;
    out[0] = {};
    out[0].key = shownKey.load();
    out[0].pressure = shownPressure.load();
    out[0].held = shownHeld.load();
    out[0].tag = 7;   // allKinds' "chord"
    out[0].vibratoCents = shownVibrato.load();
    return 1;
}

void ChordKeyboard::renderSound (float* const* out, int numOut, int from, int numFrames)
{
    if (numFrames <= 0 && queued == 0)
        return;
    float* o[64];
    for (int c = 0; c < numOut && c < 64; ++c)
        o[c] = out[c] + from;
    sound.render (o, std::min (numOut, 64), std::max (0, numFrames), queue.data(), queued);
    queued = 0;
}

void ChordKeyboard::trigger()
{
    std::array<int, 128> keys {};   // (no allocation: the audio thread)
    int count = 0;
    for (int k = 0; k < 128; ++k)
        if (held[(size_t) k] || gathered[(size_t) k])
            keys[(size_t) count++] = k;
    gathered.fill (false);
    ChordInfo want;
    if (table == nullptr || ! identifyChord (keys.data(), count, want.root, want.quality, want.rootNote, want.bass))
        return;
    want.rootNote += octave.load();
    int transpose = 0;
    const int z = pick (*table, want, 64 * turns++, transpose);
    asked = want.root * 32 + want.quality;
    if (z < 0)
        return;
    sound.kind = z;      // read at the key press below (this segment starts with it)
    sound.octave = 0;
    sound.voices = 1;
    const int key = std::clamp (table->chords[(size_t) z].rootNote + transpose, 0, 127);   // 0.39.0: within the take's range
    if (queued < (int) queue.size())
        queue[(size_t) queued++] = { 0, sampleplay::NoteEvent::on, key, velocity };
    sounding = key;
    soundingKey = key;
    moved = transpose;
    vibDepth = 0.0;   // 0.44.0: a new chord starts from its own pitch
    vibPhase = 0.0;
    pressure = target();
    playing = z < (int) table->noteIndex.size() ? table->noteIndex[(size_t) z] : -1;
    if (heldCount == 0 && ! pedal && queued < (int) queue.size())   // a tap shorter than the gathering: played, then let go
    {
        queue[(size_t) queued++] = { 0, sampleplay::NoteEvent::off, key, 0.0f };
        sounding = -1;
    }
}

void ChordKeyboard::render (float* const* out, int numOut, int numFrames, const sampleplay::NoteEvent* events, int numEvents)
{
    if (hasPending.load() && lock.tryLock())
    {
        retired = std::move (table);
        table = std::move (pending);
        hasPending = false;
        lock.unlock();
        ready = table != nullptr && ! table->chords.empty();
        sounding = -1;
        waiting = -1;
        gathered.fill (false);
    }
    const int gather = std::max (1, (int) (gatherSeconds * hostRate.load()));
    int done = 0;
    // renders up to `upTo`, playing the gathered keys when their time comes
    auto renderTo = [&] (int upTo)
    {
        while (done < upTo)
        {
            const int n = waiting >= 0 ? std::min (waiting, upTo - done) : upTo - done;
            renderWithVibrato (out, numOut, done, n);
            done += n;
            if (waiting >= 0 && (waiting -= n) == 0)
            {
                waiting = -1;
                trigger();
            }
        }
        if (waiting == 0)
        {
            waiting = -1;
            trigger();
        }
    };
    for (int e = 0; e < numEvents; ++e)
    {
        const auto& ev = events[e];
        renderTo (std::clamp (ev.offset, done, numFrames));
        if (ev.type == sampleplay::NoteEvent::on && ev.key >= 0 && ev.key < 128)
        {
            if (! held[(size_t) ev.key])
                ++heldCount;
            held[(size_t) ev.key] = gathered[(size_t) ev.key] = true;
            velocity = ev.velocity;
            if (waiting < 0)
                waiting = gather;
        }
        else if (ev.type == sampleplay::NoteEvent::off && ev.key >= 0 && ev.key < 128)
        {
            if (held[(size_t) ev.key])
                --heldCount;
            held[(size_t) ev.key] = false;
            keyPressure[(size_t) ev.key] = 0.0f;
            if (heldCount == 0 && ! pedal && waiting < 0 && sounding >= 0 && queued < (int) queue.size())
            {
                queue[(size_t) queued++] = { 0, sampleplay::NoteEvent::off, sounding, 0.0f };
                sounding = -1;
            }
        }
        else if (ev.type == sampleplay::NoteEvent::off && (ev.key == pedalDownKey || ev.key == pedalUpKey))   // 2.19.0
        {
            pedal = ev.key == pedalDownKey;
            if (! pedal && heldCount == 0 && waiting < 0 && sounding >= 0 && queued < (int) queue.size())
            {
                queue[(size_t) queued++] = { 0, sampleplay::NoteEvent::off, sounding, 0.0f };
                sounding = -1;
            }
        }
        else if (ev.type == sampleplay::NoteEvent::allOff)
        {
            held.fill (false);
            gathered.fill (false);
            heldCount = 0;
            waiting = -1;
            sounding = -1;
            if (queued < (int) queue.size())
                queue[(size_t) queued++] = { 0, sampleplay::NoteEvent::allOff, 0, 0.0f };
            asked = -1;
        }
        else if (ev.type == sampleplay::NoteEvent::bend)   // the wheel: +-2 semitones, added to the vibrato
        {
            wheel = 2.0 * std::clamp ((double) ev.velocity, -1.0, 1.0);
            if (vibDepth < 1.0e-3 && pressure < 1.0e-4f && queued < (int) queue.size())
                queue[(size_t) queued++] = { 0, sampleplay::NoteEvent::bend, 0, (float) (wheel / bendSemitones) };
        }
        else if (ev.type == sampleplay::NoteEvent::pressure)   // 0.44.0: a key's, or every key's
        {
            if (ev.key >= 0 && ev.key < 128)
                keyPressure[(size_t) ev.key] = ev.velocity;
            else
                sharedPressure = ev.velocity;
        }
    }
    renderTo (numFrames);
    if (queued > 0)   // events at the very end of the block: given to the instrument now (no frames)
        renderSound (out, numOut, numFrames, 0);
    if (sounding < 0 && sound.playingNote() < 0)
        playing = -1;
    // 0.44.0: for Keys & Aftertouch
    shownKey = sound.playingNote() >= 0 ? soundingKey : -1;
    shownHeld = sounding >= 0;
    shownPressure = pressure;
    shownVibrato = vibDepth < 0.05 ? 0.0f : (float) vibDepth;
}
} // namespace sc
