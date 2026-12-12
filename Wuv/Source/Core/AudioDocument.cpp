#include "AudioDocument.h"

namespace wuv
{
AudioDocument::AudioDocument (Buffer audio, double sampleRate) : buffer (std::move (audio)), rate (sampleRate) {}

std::string AudioDocument::title() const
{
    return file.empty() ? untitledName : file.filename().string();
}

Selection AudioDocument::clamp (Selection s) const
{
    const std::int64_t n = numSamples();
    s.start = std::clamp<std::int64_t> (s.start, 0, n);
    s.end = std::clamp<std::int64_t> (s.end, 0, n);
    if (s.end < s.start) std::swap (s.start, s.end);
    const int all = (1 << numChannels()) - 1;
    if (s.channelMask != -1 && ((s.channelMask & all) == all || (s.channelMask & all) == 0))
        s.channelMask = -1;
    return s;
}

void AudioDocument::setSelection (Selection s)
{
    s = clamp (s);
    if (s == selection) return;
    selection = s;
    notifyChanged();
}

Selection AudioDocument::rangeOrAll() const
{
    if (selection.hasRange()) return selection;
    Selection all;
    all.start = 0;
    all.end = numSamples();
    all.channelMask = selection.channelMask;
    return all;
}

void AudioDocument::setExtraRanges (std::vector<Selection> r)
{
    std::vector<Selection> clean;
    for (auto x : r)
    {
        x = clamp (x);
        if (x.hasRange()) clean.push_back (x);
    }
    if (clean == extras) return;
    extras = std::move (clean);
    notifyChanged();
}

std::vector<Selection> AudioDocument::selectedRanges() const
{
    std::vector<Selection> all;
    if (selection.hasRange()) all.push_back (selection);
    for (const auto& x : extras) all.push_back (x);
    std::sort (all.begin(), all.end(), [] (const Selection& a, const Selection& b) { return a.start < b.start; });
    std::vector<Selection> merged;
    for (const auto& x : all)
    {
        if (! merged.empty() && x.start <= merged.back().end)
        {
            auto& m = merged.back();
            m.end = std::max (m.end, x.end);
            if (m.channelMask != x.channelMask) m.channelMask = -1;   // joined: both channels
        }
        else merged.push_back (x);
    }
    return merged;
}

bool AudioDocument::replace (const std::string& name, std::int64_t start, std::int64_t length, Buffer with, Selection after, bool scaleMarkers,
                             std::optional<Markers> markersAfter)
{
    start = std::clamp<std::int64_t> (start, 0, numSamples());
    length = std::clamp<std::int64_t> (length, 0, numSamples() - start);
    if (length == 0 && with.numFrames() == 0)
        return false;
    if (with.numFrames() > 0 && with.numChannels() != numChannels())
        with = conformChannels (with, numChannels());
    if (with.numFrames() == 0)
        with.resize (numChannels(), 0);
    Edit e;
    e.name = name;
    e.start = start;
    e.removed = copyRange (buffer, start, length);
    e.inserted = std::move (with);
    e.markersBefore = markerList;
    e.markersAfter = markersAfter.has_value() ? *markersAfter : markersAfterEdit (markerList, start, length, e.inserted.numFrames(), scaleMarkers);
    e.rateBefore = e.rateAfter = rate;
    e.selectionBefore = selection;
    e.selectionAfter = after;
    e.id = nextId++;
    applyForward (e);
    undoStack.push_back (std::move (e));
    redoStack.clear();
    trimHistory();
    notifyChanged();
    return true;
}

void AudioDocument::replaceAll (const std::string& name, Buffer audio, double newRate, Selection after, std::optional<Markers> markersAfter)
{
    Edit e;
    e.name = name;
    e.start = 0;
    e.removed = buffer;
    e.inserted = std::move (audio);
    e.markersBefore = markerList;
    if (markersAfter.has_value()) e.markersAfter = *markersAfter;
    else if (std::abs (newRate - rate) > 1e-9) e.markersAfter = markersScaled (markerList, newRate / rate);
    else e.markersAfter = markersAfterCrop (markerList, 0, e.inserted.numFrames());
    e.rateBefore = rate;
    e.rateAfter = newRate;
    e.selectionBefore = selection;
    e.selectionAfter = after;
    e.id = nextId++;
    applyForward (e);
    undoStack.push_back (std::move (e));
    redoStack.clear();
    trimHistory();
    notifyChanged();
}

void AudioDocument::setMarkers (const std::string& name, Markers m)
{
    sortMarkers (m);
    if (m == markerList) return;
    Edit e;
    e.name = name;
    e.audioChanged = false;
    e.markersBefore = markerList;
    e.markersAfter = std::move (m);
    e.rateBefore = e.rateAfter = rate;
    e.selectionBefore = e.selectionAfter = selection;
    e.id = nextId++;
    applyForward (e);
    undoStack.push_back (std::move (e));
    redoStack.clear();
    notifyChanged();
}

void AudioDocument::loadMarkers (Markers m)
{
    sortMarkers (m);
    markerList = std::move (m);
    notifyChanged();
}

void AudioDocument::applyForward (const Edit& e)
{
    markerList = e.markersAfter;
    if (! e.audioChanged) { selection = clamp (e.selectionAfter); return; }
    if (e.inserted.numFrames() != e.removed.numFrames() || e.rateAfter != e.rateBefore) extras.clear();
    {
        const std::lock_guard<std::recursive_mutex> sl (audioLock);
        if (e.inserted.numChannels() != buffer.numChannels() || e.rateAfter != e.rateBefore)
            buffer = e.inserted;   // a whole-file change
        else
            splice (buffer, e.start, e.removed.numFrames(), e.inserted);
        rate = e.rateAfter;
    }
    ++changes;
    lastChangeStart = e.start;
    selection = clamp (e.selectionAfter);
}

void AudioDocument::applyBackward (const Edit& e)
{
    markerList = e.markersBefore;
    extras.clear();
    if (! e.audioChanged) { selection = clamp (e.selectionBefore); return; }
    {
        const std::lock_guard<std::recursive_mutex> sl (audioLock);
        if (e.inserted.numChannels() != e.removed.numChannels() || e.rateAfter != e.rateBefore)
            buffer = e.removed;
        else
            splice (buffer, e.start, e.inserted.numFrames(), e.removed);
        rate = e.rateBefore;
    }
    ++changes;
    lastChangeStart = e.start;
    selection = clamp (e.selectionBefore);
}

bool AudioDocument::undo()
{
    if (undoStack.empty()) return false;
    auto e = std::move (undoStack.back());
    undoStack.pop_back();
    applyBackward (e);
    redoStack.push_back (std::move (e));
    notifyChanged();
    return true;
}

bool AudioDocument::redo()
{
    if (redoStack.empty()) return false;
    auto e = std::move (redoStack.back());
    redoStack.pop_back();
    applyForward (e);
    undoStack.push_back (std::move (e));
    notifyChanged();
    return true;
}

void AudioDocument::trimHistory()
{
    auto bytes = [] (const Edit& e)
    {
        return (size_t) (e.removed.numChannels() * e.removed.numFrames()
                         + e.inserted.numChannels() * e.inserted.numFrames()) * sizeof (float);
    };
    size_t total = 0;
    for (const auto& e : undoStack) total += bytes (e);
    while (undoStack.size() > 1 && total > maxUndoBytes)
    {
        total -= bytes (undoStack.front());
        // the state before the oldest step is "everything undone" (id 0): the saved state moves with it
        if (undoStack.front().id == savedId)
            savedId = 0;
        else if (savedId == 0)
            savedId = -1;   // saved before the dropped step: no longer reachable

        undoStack.erase (undoStack.begin());
    }
}
int AudioDocument::watch (std::function<void()> onChange)
{
    watchers.emplace_back (nextWatcher, std::move (onChange));
    return nextWatcher++;
}

void AudioDocument::unwatch (int id)
{
    watchers.erase (std::remove_if (watchers.begin(), watchers.end(), [id] (const auto& w) { return w.first == id; }), watchers.end());
}

void AudioDocument::notifyChanged()
{
    const auto now = watchers;   // (a watcher may unwatch itself, or add another, while being told)
    for (const auto& w : now) if (w.second) w.second();
}
} // namespace wuv
