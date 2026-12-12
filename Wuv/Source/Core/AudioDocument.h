#pragma once
#include <filesystem>
// One open file: its audio in memory (32-bit float, any number of channels), the selection, and the undo history.
// Every change to the audio goes through apply(Edit), so it can be undone and redone. The audio thread reads the
// buffer under audioLock (a try-lock: it plays silence for one block rather than wait while an edit lands).
#include <functional>
#include "EditOps.h"
#include "Markers.h"
#include <optional>
#include <mutex>

namespace wuv
{
struct Selection
{
    std::int64_t start = 0, end = 0;   // [start, end); start == end: a cursor position, no range
    int channelMask = -1;       // bit i = channel i; -1 = all channels
    bool hasRange() const { return end > start; }
    std::int64_t length() const { return end - start; }
    bool allChannels (int numChannels) const { return channelMask == -1 || (channelMask & ((1 << numChannels) - 1)) == (1 << numChannels) - 1; }
    bool operator== (const Selection&) const = default;
};

// One undoable change: [start, start + removed.numFrames()) was replaced by inserted. If the format changed
// (channels or rate), start is 0 and both buffers are the whole file. A change to the markers only has no audio.
struct Edit
{
    std::string name;          // "Cut", "Normalize"...
    std::int64_t start = 0;
    bool audioChanged = true;
    Buffer removed, inserted;
    Markers markersBefore, markersAfter;
    double rateBefore = 0, rateAfter = 0;
    Selection selectionBefore, selectionAfter;
    int id = 0;
};

class AudioDocument
{
public:
    // Who wants to hear of changes (the window: it redraws, rebuilds peaks). Called right away, on the thread that
    // made the change - always the message thread in Wuv; the window coalesces them (UI/DocView). 0.43.0: no JUCE.
    int watch (std::function<void()> onChange);   // returns an id for unwatch
    void unwatch (int id);
    AudioDocument() = default;
    AudioDocument (Buffer audio, double sampleRate);

    // --- what it is ---
    const Buffer& audio() const { return buffer; }
    double sampleRate() const { return rate; }
    int numChannels() const { return buffer.numChannels(); }
    std::int64_t numSamples() const { return buffer.numFrames(); }
    double lengthSeconds() const { return rate > 0 ? (double) numSamples() / rate : 0.0; }

    std::filesystem::path file;   // empty for a new, unsaved document
    std::string formatName;       // "WAV", "AIFF", "FLAC", "MP3", "AAC", "CAF"
    int bitsPerSample = 24;       // of the file (saving keeps it unless changed)
    bool floatingPoint = false;
    std::string title() const;   // the file's name, or "Untitled N"
    std::string untitledName = "Untitled";

    // --- selection (not part of undo, but restored by it) ---
    Selection selection;
    void setSelection (Selection s);   // clamped; notifies
    // The range an operation works on: the selection, or the whole file if there is none
    Selection rangeOrAll() const;

    // --- several ranges at once (M8: Cmd-drag adds a range) ---
    // Ranges selected besides `selection` (each with a length). Not part of undo; dropped when an edit changes the
    // file's length (their places would be wrong), kept when it doesn't (processing).
    const std::vector<Selection>& extraRanges() const { return extras; }
    void setExtraRanges (std::vector<Selection>);
    // Every selected range (the selection and the extra ones), sorted, overlapping ones joined; empty if none
    std::vector<Selection> selectedRanges() const;
    bool hasSeveralRanges() const { return selectedRanges().size() > 1; }

    // --- changing the audio ---
    // Replace [start, start + length) of every channel with `with` (same channel count). Returns false if nothing.
    // Markers follow (scaleMarkers: ones inside are stretched with it, for time stretch / speed changes).
    bool replace (const std::string& name, std::int64_t start, std::int64_t length, Buffer with, Selection after, bool scaleMarkers = false,
                  std::optional<Markers> markersAfter = std::nullopt);
    // The whole file becomes `audio` at `newRate` (channel or rate changes, crop). Markers: as given, else scaled
    // with a rate change, else kept (dropped past the new end).
    void replaceAll (const std::string& name, Buffer audio, double newRate, Selection after,
                     std::optional<Markers> markersAfter = std::nullopt);

    // --- markers and regions ---
    const Markers& markers() const { return markerList; }
    // A change to the markers only (add, move, rename, delete): one undo step
    void setMarkers (const std::string& name, Markers);
    // When a file is opened: no undo step
    void loadMarkers (Markers);

    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    std::string undoName() const { return canUndo() ? undoStack.back().name : std::string(); }
    std::string redoName() const { return canRedo() ? redoStack.back().name : std::string(); }
    int undoDepth() const { return (int) undoStack.size(); }
    bool undo();
    bool redo();

    bool isDirty() const { return currentId() != savedId; }
    void markSaved() { savedId = currentId(); notifyChanged(); }

    // Bumped at every change of the audio; first sample that changed (for the peak cache)
    int changeCount() const { return changes; }
    std::int64_t firstChangedSample() const { return lastChangeStart; }

    std::recursive_mutex audioLock;   // (0.40.0: the standard library's; the player only try-locks it)

private:
    Buffer buffer;
    double rate = 44100.0;
    Markers markerList;
    std::vector<Selection> extras;
    std::vector<Edit> undoStack, redoStack;
    int nextId = 1, savedId = 0;
    int changes = 0;
    std::int64_t lastChangeStart = 0;
    size_t maxUndoBytes = (size_t) 4 << 30;   // older steps dropped past 4 GB of history

    std::vector<std::pair<int, std::function<void()>>> watchers;
    int nextWatcher = 1;
    void notifyChanged();

    int currentId() const { return undoStack.empty() ? 0 : undoStack.back().id; }
    void applyForward (const Edit&);
    void applyBackward (const Edit&);
    void trimHistory();
    Selection clamp (Selection) const;
};
} // namespace wuv
