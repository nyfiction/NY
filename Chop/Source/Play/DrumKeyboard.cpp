#include "DrumKeyboard.h"
#include <algorithm>
#include <numeric>

namespace sc
{
std::shared_ptr<const PreparedDrums> drumSampleOf (const ZoneSet& takes)
{
    auto p = std::make_shared<PreparedDrums>();
    // the takes in recording order (their analysis notes' order)
    std::vector<int> order ((size_t) takes.zones());
    std::iota (order.begin(), order.end(), 0);
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return takes.noteIndex[(size_t) a] < takes.noteIndex[(size_t) b]; });
    p->channels.assign (takes.channels.size(), {});
    for (int z : order)
    {
        p->sample.markers.push_back ((int) (p->channels.empty() ? 0 : p->channels[0].size()));
        p->noteIndex.push_back (takes.noteIndex[(size_t) z]);
        for (size_t c = 0; c < takes.channels.size(); ++c)
            p->channels[c].insert (p->channels[c].end(), takes.channels[c].begin() + takes.slices[(size_t) z],
                                   takes.channels[c].begin() + takes.zoneEnd (z));
    }
    auto& s = p->sample;
    s.numChannels = std::min (2, (int) p->channels.size());
    for (int c = 0; c < s.numChannels; ++c)
        s.channels[c] = p->channels[(size_t) c].data();
    s.numFrames = p->channels.empty() ? 0 : (int) p->channels[0].size();
    s.sampleRate = takes.rate;
    return p;
}

DrumKeyboard::DrumKeyboard()
{
    settings.sliceCount = -1;   // the takes (the markers)
    drum.setSettings (settings);
}

void DrumKeyboard::prepare (double rate)
{
    if (rate > 0.0)
        hostRate = rate;
}

void DrumKeyboard::setSample (std::shared_ptr<const PreparedDrums> s)
{
    lock.lock();
    pending = std::move (s);
    hasPending = true;
    lock.unlock();
}

void DrumKeyboard::releaseRetired()
{
    std::shared_ptr<const PreparedDrums> old;
    lock.lock();
    old = std::move (retired);
    lock.unlock();
}

void DrumKeyboard::renderDrum (float* const* out, int numOut, int from, int numFrames)
{
    const double rate = hostRate.load();
    while (numFrames > 0)
    {
        const int n = std::min (numFrames, (int) left.size());
        std::fill (left.begin(), left.begin() + n, 0.0f);
        std::fill (right.begin(), right.begin() + n, 0.0f);
        drum.render (left.data(), right.data(), n, { song, (double) song / rate * 2.0, 120.0, rate });
        for (int i = 0; i < n; ++i)
        {
            if (numOut == 1)
                out[0][from + i] += 0.5f * (left[(size_t) i] + right[(size_t) i]);
            else
            {
                out[0][from + i] += left[(size_t) i];
                out[1][from + i] += right[(size_t) i];
            }
        }
        song += n;
        from += n;
        numFrames -= n;
    }
    playing = drum.isActive() && sample != nullptr && lastSlice >= 0 && lastSlice < (int) sample->noteIndex.size()
                  ? sample->noteIndex[(size_t) lastSlice] : -1;
}

void DrumKeyboard::render (float* const* out, int numOut, int numFrames, const sampleplay::NoteEvent* events, int numEvents)
{
    const double rate = hostRate.load();
    if (std::abs (rate - preparedRate) > 0.5)
    {
        drum.prepare ((float) rate, 0);
        preparedRate = rate;
    }
    if (hasPending.load() && lock.tryLock())
    {
        retired = std::move (sample);
        sample = std::move (pending);
        hasPending = false;
        lock.unlock();
        drum.prepare ((float) rate, 0);   // stops the hit (its slice numbers belong to the old sample)
        drum.setSample (sample != nullptr ? &sample->sample : nullptr);
        ready = sample != nullptr && ! sample->sample.markers.empty();
        lastSlice = -1;
    }
    int done = 0;
    for (int e = 0; e < numEvents; ++e)
    {
        const auto& ev = events[e];
        const int at = std::clamp (ev.offset, done, numFrames);
        renderDrum (out, numOut, done, at - done);
        done = at;
        if (ev.type == sampleplay::NoteEvent::on && sample != nullptr && ! sample->noteIndex.empty())
        {
            const int n = (int) sample->noteIndex.size();
            lastSlice = (((ev.key - firstKey) % n) + n) % n;
            drum.trigger (ev.velocity, lastSlice, { song, (double) song / rate * 2.0, 120.0, rate });
        }
        else if (ev.type == sampleplay::NoteEvent::bend)   // 0.33.0: the pitch wheel, +-2 semitones (Jung's drum voice's own input)
            drum.setPitchBend (2.0f * std::clamp (ev.velocity, -1.0f, 1.0f));
        else if (ev.type == sampleplay::NoteEvent::allOff)
            drum.choke();   // (a key up does nothing: a drum hit plays to its end)
    }
    renderDrum (out, numOut, done, numFrames - done);
}
} // namespace sc
