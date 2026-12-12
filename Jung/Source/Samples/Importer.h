// Importing the user's own recordings (0.78.0, phase 3 of the sample editor).
//
// The user's rule: Jung processes the file and saves the result in its own user folder; it never plays the original.
//   0.93.0: the bass path below is replaced by SampleCore (analyseBassRecording, at the end). Kept for the record:
//   Bass:  a WAV (or AIFF / FLAC) of one or more notes. Each note is found by its attack (a 5 ms level that at least
//          doubles over 15-25 ms, above -36 dB of the file's peak), starts 2 ms before its -30 dB point and ends where
//          it falls 40 dB under its own peak or the next note begins. Its pitch (YIN while it is loud) gives the root
//          and a tune correction (written into the audio). If the file has short and long notes (0.6 s or more), they are
//          tagged: long = a take for held notes. Every note is set to the same loudness (its first 300 ms), then the
//          whole sample to a -1 dBFS peak. A note with no clear pitch is left out (the report says so).
//   Drums: one hit = trimmed (from 2 ms before its attack to 60 dB under its peak), -1 dBFS; several hits = a loop with
//          a slice at every hit (contiguous, so it still plays straight through), -1 dBFS.
// The result is a user sample ("Bass/<name>", "Drums/<name>" or "Breaks/<name>") the editor then opens for checking.

#pragma once

#include "ZoneEdit.h"
#include <SampleCore/SampleCore.h>
#include <filesystem>
#include <string>
#include <vector>
#include <functional>

namespace jung::importer
{
// The attacks found in a file (frames), and each one's end (where it decays or the next begins).
struct Note { int start = 0, end = 0, attack = 0; float peak = 0.0f; };
std::vector<Note> findNotes (const SampleData&, double minGapSeconds);

struct Result
{
    EditState state;
    std::vector<std::string> report;   // a line per note / what was left out
    std::string category;              // "Bass", "Drums", "Breaks"
};

Result analyseDrums (const SampleData&);

// Reads `file`, analyses it, renders and saves a user sample named after the file (made unique). id = its ID.
bool importFile (const std::filesystem::path& file, bool bass, const std::filesystem::path& userRoot, std::string& id,
                 std::vector<std::string>& report, std::string& error);
// 0.89.0: a zone file from the owner's Sample Cutter app ("<name> Multi.json" + "<name> Multi.wav", one library.json
// entry, zone scheme 2): `file` is the .json, or the .wav with a .json of the same name beside it. Imported AS IT IS: the
// WAV copied unchanged into userRoot/Bass/ as "<the WAV's name>.wav" (made unique), its entry with every field written
// to library.json; no analysis. False (error empty) when `file` isn't such a pair; false with an error when it is one
// but can't be used.
bool isZonePair (const std::filesystem::path& file, std::filesystem::path& json, std::filesystem::path& wav);
bool importZonePair (const std::filesystem::path& file, const std::filesystem::path& userRoot, std::string& id,
                     std::vector<std::string>& report, std::string& error);

// 0.93.0: a bass recording (one WAV of many notes: long, short, vibrato, slides, double stops...) analysed by SampleCore,
// exactly as the owner's Sample Cutter does (DEV/Libs/SampleCore): notes found, measured, sorted into kinds, unclear and
// too-quiet ones left out; the takes tuned, levelled and put into one multi-zone sample (zone scheme 2, slides whole).
struct BassRecording
{
    samplecore::Audio audio;
    samplecore::Analysis analysis;
    samplecore::ZoneSet zones;
    std::vector<std::string> summary, leftOut, warnings;   // for the import panel
};
// The analysis (~1 s for a 150 s file: call it off the message thread). `progress` 0..1; returning false cancels.
bool analyseBassRecording (const std::filesystem::path&, BassRecording&, std::string& error, const std::function<bool (float)>& progress = {});
// The zones in memory, as the engine plays them (the import panel's audition, before anything is written).
std::unique_ptr<SampleData> sampleDataOf (const BassRecording&, const std::string& id);
// Writes the zones as the user sample "Bass/<name>" (made unique) with its library.json entry. id = "user:Bass/<name>".
bool writeBassRecording (const BassRecording&, const std::string& name, const std::filesystem::path& userRoot, std::string& id,
                         std::string& error);
} // namespace jung::importer
