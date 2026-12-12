// Writing the results (the owner's spec, step 4; decisions 1-8 in CLAUDE.md). Everything goes into ONE folder per
// recording, "Sample Cut N" (0.28.0; the folder the Record panel saved the take in, else a new one in Downloads). The
// source is only read.
//
//   <recording>.wav                                        the recording itself (copied in unless it is already there)
//   <base> Multi.wav + <base> Multi.json                   the zone file, made by SampleCore (renderZones +
//                                                          writeZoneFile: every included take tuned and levelled,
//                                                          falls trimmed, slides whole; zone scheme 2)
//   log.txt                                                what was found, written, left out (with its guessed pitch
//                                                          and type) and the warnings
//   Cut Notes/                                             0.28.0 (the owner): the single notes, in a folder of their own:
//     <base> <note><octave> <long|short> <label> <take>.wav  one per included note: from 4 ms before its onset to its
//                                                          end, 1 ms fade-in, 20 ms fade-out, the source's format
//     notes.json                                           every note written there: what Jung needs to use the folder
//
// <base> = the source's name without its extension and a trailing " Samples" ("Fretless Fingers NEW Samples.wav" ->
// "Fretless Fingers NEW", as the hand-made Cut Notes were named).

#pragma once

#include "../Core.h"
#include <filesystem>
#include <string>
#include <vector>

namespace sc
{
struct WriteOptions
{
    HeldChoice held = HeldChoice::vibratoElseLongPlain;
    bool zoneFile = true;
    std::string appVersion;   // for notes.json / the log
    bool longTakeWarnings = true;   // 0.38.0: "no usable long take" (not for Drums: hits have no long takes)
    std::vector<Note> leftOut;      // 0.49.0: notes the analysis left out and the window no longer lists: in the log too
    std::string mode;               // 0.55.0: "General" / "Bass" / "Drums" / "Chords" (the instrument written in): in the
                                    // cut notes' names ("Foo Bass E1 long 1"); empty = as before (the tool, old tests)
    int recordedFrames = 0;         // 2.16.0: where the recording ends in the audio given (generated notes' audio after it);
                                    // 0 = all of it is the recording
};

struct WriteResult
{
    std::filesystem::path folder;
    std::vector<std::string> noteFiles;   // the per-note WAVs written (file names)
    std::filesystem::path zoneWav, zoneJson, notesJson, log;
    std::filesystem::path sourceCopy;     // 0.22.0: the original recording, copied in (the owner)
    int zones = 0;
    std::string error;            // empty = all written
};

std::string baseNameOf (const std::filesystem::path& source);
// A file name macOS accepts, changing as little as possible ("/" and ":" -> "-"): note names keep their "#".
std::string safeFileName (const std::string&);

// Output folders (0.23.0, the owner; 0.28.0: "Sample Cut N", "SampleCut N" still recognised): a serial number, the first free one, so nothing is ever
// overwritten - in Downloads by default. Save and Process (recording) saves the take into a new one; Write then puts
// the cut files beside it ("its own folder"). A recording opened from elsewhere gets a new one, with a copy of it.
std::filesystem::path downloadsFolder();
bool isSampleCutFolder (const std::filesystem::path& dir);                  // "Chop 12" (0.35.1), or the older "Sample Cut 12" / "SampleCut 12"
inline const char* cutNotesFolderName = "Cut Notes";              // the single notes' folder inside it
// 0.28.0 (the owner): the files in "Sample Cut N" are named "Rec N" + what they are: "Rec 1 Original.wav" (the
// recording), "Rec 1 Multi.wav" / ".json", "Rec 1 E1 long 1.wav" (in Cut Notes). "" for any other folder (the tool's).
std::string recNameFor (const std::filesystem::path& folder);
std::filesystem::path originalFileIn (const std::filesystem::path& folder, const std::filesystem::path& source);   // where the recording goes / is
std::filesystem::path nextSampleCutFolder (const std::filesystem::path& parent = {});  // the first "Chop N" (N = 1, 2...) not there yet (0.35.1)
std::filesystem::path ownSampleCutFolder (const std::filesystem::path& source);        // the recording's folder if it is its own one (any of the
                                                                 // kinds here), else {}
// 0.55.0 (the owner): new names, by what the folder holds; the older folders keep theirs ("Rec N" in "Chop N").
// - A recording made in Chop: "Chop <Mode> Notes N" (the mode it is written in; N the first free for that name), holding
//   "Chop Bass Notes 1 Original.wav", "Chop Bass Notes 1 Multi.wav" / ".json", log.txt and Cut Notes/"Chop Bass 1 E1
//   long 1.wav" (the folder's name without " Notes").
// - Any other recording (dragged in, opened): "<its name> Notes" (then "<its name> Notes 2"...), holding the recording
//   under its own name, "<its name> Multi.wav" / ".json", log.txt and Cut Notes/"<its first word> <Mode> E1 long 1.wav".
const std::vector<std::string>& modeNames();                            // General, Bass, Drums, Chords (the instruments' order)
bool isRecordingFolder (const std::filesystem::path& dir, std::string* mode = nullptr);   // "Chop Bass Notes 3"
std::filesystem::path nextRecordingFolder (const std::filesystem::path& parent, const std::string& mode);   // the first free "Chop <Mode> Notes N"
bool isNotesFolderOf (const std::filesystem::path& dir, const std::filesystem::path& source);   // "<source's name> Notes" or "... Notes N"
std::filesystem::path nextNotesFolder (const std::filesystem::path& parent, const std::filesystem::path& source);   // the first free "<name> Notes [N]"
// The names a Write into `folder` uses: the top files' ("Rec 1", "Chop Bass Notes 1", "Foo Bar") and the cut notes'
// ("Rec 1", "Chop Bass 1", "Foo Bass"); `mode` empty = before 0.55.0 (the base name for both, " Samples" dropped)
struct WriteNames { std::string top, notes; };
WriteNames writeNamesFor (const std::filesystem::path& folder, const std::filesystem::path& source, const std::string& mode);
// What a Write made in `folder`: files and folders (Cut Notes) but the recording, its review sidecar and hidden ones.
std::vector<std::filesystem::path> cutFilesIn (const std::filesystem::path& folder, const std::filesystem::path& source);
bool trashCutFiles (const std::filesystem::path& folder, const std::filesystem::path& source, bool toTrash = true);   // to the Trash (tests: deleted)

// Writes everything into `folder` (created if missing) and copies the recording in (unless it is already there).
// Refuses a folder that already holds cut files (cutFilesIn) unless `replace`:
// then only the files this writes are replaced (via temp files), nothing else there is touched.
WriteResult writeAll (const Audio& source, const Analysis&, const std::filesystem::path& sourceFile, const std::filesystem::path& folder,
                      const WriteOptions&, bool replace = false);

// The cut file's name for note `index` ("E1 short plain 3" after the base), or empty if it isn't written.
std::vector<std::string> noteFileNames (const Analysis&, const std::string& base);

} // namespace sc
