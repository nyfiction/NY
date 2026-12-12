// The owner's review (decision 9): relabels, long / short changes and exclusions on top of the analysis, kept next
// to the source as "<source file name>.chop.json" (before 0.35.0 ".samplecutter.json", still read) so reopening the file keeps them.
//
// Edits are keyed by the note's onset frame (matched within 10 ms), not its number: if a later version of the
// analysis finds one more or one fewer note, the others keep their edits. The file also holds the held choice.
// No UI code: the app and the tests both use it.

#pragma once

#include "../Core.h"
#include "../Export/Writer.h"
#include <map>
#include <optional>

namespace sc
{
struct NoteEdit
{
    std::optional<Label> label;
    std::optional<bool> excluded;
    std::optional<bool> isLong;
    bool empty() const { return ! label && ! excluded && ! isLong; }
};

class Review
{
public:
    static std::filesystem::path sidecarFor (const std::filesystem::path& source);      // "<recording>.chop.json" (0.35.0)
    static std::filesystem::path oldSidecarFor (const std::filesystem::path& source);   // "<recording>.samplecutter.json" (read only)

    void clear() { edits.clear(); held = HeldChoice::vibratoElseLongPlain; }

    // The edit of the note with this onset (an empty one if none).
    NoteEdit editOf (int onset, double rate) const;
    void setLabel (int onset, double rate, Label);
    void setExcluded (int onset, double rate, bool);
    void setLong (int onset, double rate, bool);
    void resetNote (int onset, double rate);
    // Drops the parts of a note's edit that equal what the analysis says (an edit undone by hand leaves no mark).
    void tidy (const Note& analysed, double rate);
    int count() const { return (int) edits.size(); }

    // The analysis with the edits applied. Including a note whose pitch couldn't be read uses its guessed pitch,
    // untuned (no guess = it stays excluded); its label becomes plain unless relabelled.
    Analysis apply (const Analysis& original) const;

    // `frames` / `rate`: the source's, stored so a sidecar of a changed recording is ignored.
    bool save (const std::filesystem::path& source, int frames, double rate, std::string& error) const;
    // False (and nothing changed) if there's no sidecar or it belongs to another version of the recording.
    bool load (const std::filesystem::path& source, int frames, double rate);

    HeldChoice held = HeldChoice::vibratoElseLongPlain;

private:
    std::map<int, NoteEdit> edits;   // onset frame -> edit
    std::map<int, NoteEdit>::iterator find (int onset, double rate);
    std::map<int, NoteEdit>::const_iterator find (int onset, double rate) const;
    NoteEdit& editFor (int onset, double rate);
    void dropIfEmpty (int onset, double rate);
};
} // namespace sc
