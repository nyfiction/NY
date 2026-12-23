// Jung's factory sample library: what the installer ships. Every sound is generated here with
// Jung's own engine plus offline processing, so there is nothing to license.
//
//   Classic/   the default kit (a new Jung plays these): classic-break-style drums built by
//              layering synthesized parts, then tape-style saturation, band-limiting and room
//              ambience, so they sound recorded rather than synthesized
//   Breaks/    original 2-bar breaks played with those drums, swung and humanized, with a bus
//              "recording" chain, and patterns rendered with the synth kit (M10)
//   Names (0.47.0): "<Instrument> <Type> <Character> [Number]", see SampleNames.h
//   Kicks/ Snares/ Hats/ Percussion/   synth-designed one-shots (M10)
//   Acoustic/ Jungle94_Acoustic/ Pushy/   made from private samples, not in the public builds (0.4.0, optional)
//
// Used by JungTool (factory-library) and by the tests; not compiled into the plugin.

#pragma once
#include "OfflineDsp.h"
#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace jung
{
// Writes the library into `root` (replacing only the folders and file it writes). Returns the
// number of files written, or -1 on an error.
// `importDir` (optional) is the project's Content/Imported folder: private samples, not in the public builds, from
// which the Acoustic, Jungle94_Acoustic and Pushy kits and breaks are made.
int writeFactoryLibrary (const std::filesystem::path& root, std::string& log, const std::filesystem::path& importDir = {});

// 1.7.0 (the owner): the downloads' library holds only what they play: the samples (and fallbacks) of this build's kits
// and bass kits, and what Jung's own engine makes (the Classic / Jungle94 one-shots and loose synth one-shots, the breaks
// rendered from them). In those builds (JUNG_LOCAL_PRESETS 0) writeFactoryLibrary leaves out every other sample.
bool libraryAllows (const std::string& relativePathWithoutExtension);
// The samples (".wav", relative, with extension) under a library folder that libraryAllows refuses (the installer's check).
std::vector<std::string> samplesNotAllowed (const std::filesystem::path& root);

// 0.81.0: the swing a factory break was played with ("Breaks/<name>" or its library ID), -1 if it isn't one.
// Inside each slice its 16ths keep it, so a preset's break should swing like the preset (tested).
float factoryBreakSwing (const std::string& nameOrId);

// 0.107.0: an add-on pack of breaks (NOT part of the factory library or its installer; its builder is private, 1.7.0),
// cut to whole bars, pitched up to jungle tempo (sped up, as a sampler did), 8th-note markers, written as
// <outRoot>/JungleOG/<name>.wav plus <outRoot>/library-jungle-og.json (read by SampleLibrary beside library.json).
// Returns the files written, -1 on error (always, in builds without the private builder).
struct JungleOGBreak
{
    const char* file;         // the download's file name
    const char* name;         // the pack's sample name; its id is factory:JungleOG/<name>
    double start;             // seconds: the loop's first frame in the download
    double originalBpm;       // measured
    int bars;
    double bpm;               // the tempo it is pitched up to (its Groove's)
    // 0.108.0: seconds kept before `start` (a drummer's early downbeat; the first slice starts there), the name of its
    // cymbal stem ("Hats" / "Ride"), and its hits: "<K|S|C><position in 16ths from the downbeat>" separated by spaces
    // (K kick, S snare, C cymbals only), measured from the pack (see splitBreakStems).
    double lead = 0.0;
    const char* cymbal = "Hats";
    const char* hits = "";
};

// 0.108.0: a break split into three stems that add up to it exactly (Multi-Output: kick, snare and cymbals on their own
// channels). hits: (frame, kind) with kind 0 kick, 1 snare, 2 cymbals only. Below 100 Hz everything goes to the kick
// stem; 100 Hz-5 kHz to the stem of the hit that started that stretch (a cymbal-only hit leaves it with the drum still
// ringing); above 5 kHz to the snare stem during a snare's stretch, else to the cymbal stem. The filters run forwards and
// backwards (no phase shift), the loop padded with silence; the seams are 1.5 ms crossfades ending 1 ms before each hit.
struct BreakHit { int frame; int kind; };
// markers (the slice starts): a hit just after one (within 8 ms) has its seam start AT the marker and end by the hit, so
// no stem ends a slice with another's sound.
std::array<offline::Sound, 3> splitBreakStems (const offline::Sound& loop, double sampleRate,
                                                         std::vector<BreakHit> hits, const std::vector<int>& markers = {});
const std::vector<JungleOGBreak>& jungleOGBreaks();
int writeJungleOGPack (const std::filesystem::path& originals, const std::filesystem::path& outRoot, std::string& log);

// The owner's private add-on packs (their builder lives in Content/Private, never in the repository): written into a
// library folder from the sources in <privateDir>. Returns the files written, -1 on error (always, in other builds).
int writePrivatePacks (const std::filesystem::path& privateDir, const std::filesystem::path& outRoot, std::string& log);

// The default kit: the sample each voice plays in a new Jung (see JungEngine).
inline const char* defaultKitSample (int voice)
{
    static const char* ids[] { "factory:Classic/Drum Kick Classic", "factory:Classic/Drum Snare Classic", "factory:Classic/Drum Hihat Closed Classic",
                               "factory:Classic/Drum Hihat Open Classic", "factory:Classic/Drum Snare Ghost Classic", "factory:Classic/Drum Tom Classic",
                               "factory:Classic/Drum Ride Classic", "factory:Breaks/Drum Break Two-Step 2" };
    return ids[voice & 7];
}
} // namespace jung
