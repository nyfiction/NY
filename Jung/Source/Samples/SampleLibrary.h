// The sample library on disk: where it is and what is in it.
//
// Location (first that exists):
//   1. $JUNG_SAMPLE_DIR                              (tests, development)
//   2. /Library/Application Support/NY/Jung/Samples  (what the installer writes, all users; Windows:
//      %PROGRAMDATA%\NY\Jung\Samples)
//   3. ~/Library/Application Support/NY/Jung/Samples (local development installs, no admin; Windows: %APPDATA%\NY\Jung)
//
// Layout:
//   <root>/library.json        optional index with extra info per file (see below)
//   <root>/<Category>/<Name>.wav|.aif|.aiff|.flac
//
// Every audio file under the root is in the library. Its stable ID is "factory:" plus its
// path relative to the root, without the extension: "factory:Breaks/DevBreak_170". Saved songs
// store this ID, never an absolute path, so they open on any machine with Jung installed.
//
// library.json (all fields optional except "file"):
//   { "version": 1,
//     "samples": [ { "file": "Breaks/DevBreak_170.wav", "bpm": 170, "bars": 2,
//                    "slices": [0, 8470, 16941, ...] } ] }      slice start frames
//   0.29.0, pitched samples (the bass): "roots": [36, 36]   the MIDI root note of each slice
//   ("zone"), or one root for a whole sample. The factory library retunes them exactly to it.
//
// 1.0.1: plain C++.
//
// Built on the message thread and read-only afterwards, so other threads may read it.

#pragma once

#include <SampleCore/Json.h>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>
#include <optional>
#include <atomic>
#include <array>

namespace jung
{
struct SampleInfo
{
    std::string id;           // "factory:Breaks/DevBreak_170"
    std::string name;         // "DevBreak_170"
    std::string category;     // "Breaks" (first folder), "" at the root
    std::filesystem::path file;
    double bpm = 0.0;
    int bars = 0;
    std::vector<int> markers; // slice start frames
    std::vector<int> roots;   // 0.29.0: root notes (MIDI) of a pitched sample's zones, one per marker
    std::vector<int> articulations;   // 0.63.0: "articulations": [0, 1, ...] per zone (0 plain, 1 vibrato), optional
    std::vector<float> strengths;     // 1.8.0: "strengths": how hard each slice was hit, 0..1, one per slice, optional
    float articulationReach = 0.0f;   // 0.72.0: "articulationReach" (semitones), optional
    // 0.89.0, zone scheme 2 (the owner's Sample Cutter, see Engine/ZoneKinds.h), all optional:
    int zoneScheme = 0;                          // "zoneScheme": 2
    std::vector<int> kinds;                      // "kinds": per zone, zonekind::longNote.. (-1 = a name Jung doesn't know)
    std::vector<std::array<int, 2>> chordNotes;  // "chordNotes": per zone [lower, upper] for a chord, else {-1, -1}
    int heldChoice = -1;                         // "heldChoice": zonekind::heldVibrato / heldPlain, -1 = not given
};

// 0.89.0: writes the zone-scheme-2 fields into a library.json entry (only those present), so a sample keeps them when
// Jung writes it again (the sample editor, bundles).
void writeZoneFields (samplecore::json::Value& entry, int zoneScheme, const std::vector<int>& kinds,
                      const std::vector<std::array<int, 2>>& chordNotes, int heldChoice);

// Replaces the entry for entry["file"] in <root>/library.json (keeping the others), writing the file again.
bool setLibraryEntry (const std::filesystem::path& root, const samplecore::json::Value& entry, std::string& error);

// 0.76.0: user samples. The same layout and library.json in Jung's own user folder
// (~/Library/Application Support/NY/Jung/User Samples, or $JUNG_USER_SAMPLE_DIR), with IDs "user:<path>". Jung writes
// them (the sample editor's Save; later the importer); it never plays a file from anywhere else.
class SampleLibrary
{
public:
    static constexpr const char* factoryPrefix = "factory:";
    static constexpr const char* userPrefix = "user:";

    static std::filesystem::path defaultRoot();
    static std::filesystem::path defaultUserRoot();

    explicit SampleLibrary (std::filesystem::path root = defaultRoot(), std::filesystem::path userRoot = defaultUserRoot());

    const std::filesystem::path& getRoot() const { return root; }
    const std::filesystem::path& getUserRoot() const { return userRoot; }
    // Message thread only (the thread that rescans). Factory samples first, then the user's (their IDs sort after).
    const std::vector<SampleInfo>& all() const { return samples; }
    // Any thread: a copy, under the lock (the loader thread asks while the message thread may rescan).
    std::optional<SampleInfo> find (const std::string& id) const;
    // Message thread: reads the user folder again (after a save). Returns the new revision.
    int rescanUser();
    int getRevision() const { return revision.load(); }

    // Reads one folder (files + its library.json) with the given ID prefix.
    static std::vector<SampleInfo> scan (const std::filesystem::path& dir, const std::string& prefix);

private:
    std::filesystem::path root, userRoot;
    std::vector<SampleInfo> samples;
    size_t numFactory = 0;
    mutable std::mutex lock;
    std::atomic<int> revision { 0 };
};
} // namespace jung
