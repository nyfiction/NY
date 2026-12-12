// Saved plugin state (what the host stores in the song file, and in Logic's own presets).
//
//   <JungState schemaVersion="1" savedBy="0.0.1">
//     <PARAMS .../>          the parameters: <JungParams><PARAM id value/>...</JungParams>
//     <VOICES>
//       <VOICE index="0" sample="factory:Breaks/DevBreak_170"/>   library ID, never a path
//       ...
//     </VOICES>
//     <GROOVE id="twostep" json="{...}"/>   the selected Groove, with a full copy
//     <VARIATIONS seed generations data/>   stored pattern variations (Seq/VariationState.h)
//     <BASS sample="factory:Bass/Bass Fretless Flats Extra"/> 0.29.0: the bass voice's sample
//     <PRESETKEYS>                          0.27.0: which preset each preset key loads
//       <KEY index="0" preset="Pushy"/>     by preset name ("" = none); presets may move in the list
//     </PRESETKEYS>
//   </JungState>
//
// Versions (M8):
//   - schemaVersion is raised only when the meaning of something saved changes. Adding a new
//     parameter or a new child does NOT need a new version: missing parts get their defaults.
//   - migrate() upgrades older trees step by step (v0 = a tree without schemaVersion, or a bare
//     parameter tree, is read as v1). Each future step goes there, with a test.
//   - A tree from a NEWER Jung is read as far as this version understands it, and the load
//     report says so.
// Restoring is forgiving: unknown children and parameter IDs are ignored, missing ones keep their
// defaults, out-of-range or non-numeric values are clamped/ignored, and problems are reported in
// Content::warnings (shown in the window) instead of failing.
//
// Plain C++ since 1.0.2 (StateXml.h reads and writes the same bytes JUCE did).

#pragma once

#include "Engine/ParamPort.h"
#include "Engine/VoiceSettings.h"
#include "StateXml.h"
#include <array>
#include <optional>
#include <string>
#include <vector>

namespace jung::state
{
inline constexpr int schemaVersion = 1;

inline constexpr const char* rootTag        = "JungState";
inline constexpr const char* versionAttr    = "schemaVersion";
inline constexpr const char* savedByAttr    = "savedBy";
inline constexpr const char* presetAttr     = "preset";
inline constexpr const char* kitAttr        = "kit";
inline constexpr const char* bassKitAttr    = "bassKit";      // 0.93.0
inline constexpr const char* kitBassKitAttr = "kitBassKit";
inline constexpr const char* presetNameAttr = "presetName";   // 0.15.0
inline constexpr const char* outputsAttr    = "outputs";      // 0.21.0: "stereo" or "multi"
inline constexpr const char* paramsTag      = "PARAMS";
inline constexpr const char* paramsTreeTag  = "JungParams";   // the parameters inside PARAMS
inline constexpr const char* paramTag       = "PARAM";
inline constexpr const char* voicesTag      = "VOICES";
inline constexpr const char* voiceTag       = "VOICE";
inline constexpr const char* indexAttr      = "index";
inline constexpr const char* sampleAttr     = "sample";
inline constexpr const char* grooveTag      = "GROOVE";
inline constexpr const char* idAttr         = "id";
inline constexpr const char* jsonAttr       = "json";
inline constexpr const char* jsonGzAttr     = "jsonGz";       // 0.25.0: the Groove copy, zlib + packed text
inline constexpr const char* presetKeysTag  = "PRESETKEYS";   // 0.27.0
inline constexpr const char* bassTag        = "BASS";         // 0.29.0: <BASS sample="factory:..."/>
inline constexpr const char* keyTag         = "KEY";
inline constexpr int numPresetKeys = 12;

// The Groove copy's packing (0.25.0): zlib, then the packed text form. unpackText returns "" for anything else.
std::string packText (const std::string& text);
std::string unpackText (std::string_view packed);

// Per-voice sample IDs ("" = none).
using SampleIds = std::array<std::string, numVoices>;

// Everything in the state besides the parameters.
struct Content
{
    SampleIds samples;
    std::string grooveId;     // e.g. "twostep"
    std::string grooveJson;   // the whole Groove, so the song sounds as saved even if the
                              // factory Groove changes in a later version
    std::optional<xml::Element> variations; // <VARIATIONS> (see Seq/VariationState.h); none = none
    int preset = -1;            // the factory preset it started from (-1 = unknown)
    std::string presetName;     // its name (0.15.0): presets may move in the list, the name finds it
    std::string kit;            // the kit its voices came from ("" = unknown); for display only
    std::string bassKit, kitBassKit;   // 0.93.0: the bass kit applied, and the drum kit's own; display only
    bool hasBassKit = false;            // restore: the song has them (0.93.0 or later)
    int outputMode = -1;        // 0.21.0-0.22.0: saved by a stereo (0) or multi-output (1) instance; -1 = unknown
    bool hadOutputMode = false; // the song has the OUTPUTS parameter (0.23.0)
    bool hadEndOnOne = false;   // the song has "1st" (0.61.0)
    std::string bassSample;     // 0.29.0: the bass voice's sample ID ("" = none)
    // Preset keys (0.27.0): the preset name on each key C3..B3 since 0.29.0 ("" = none).
    std::array<std::string, numPresetKeys> presetKeys;
    bool hadPresetKeys = false; // the song has a key table (songs before 0.27.0 don't)

    // Filled by restore(): what the song was saved with, and anything worth telling the user.
    int loadedVersion = 0;
    std::string savedBy;
    std::vector<std::string> warnings;
};

// Builds the full state document. Message thread (or whatever thread the host uses for saving), never the audio thread.
xml::Element build (const ParamPort& params, const Content& content);

// Upgrades an older document to the current schema (a copy; the input is untouched). nullopt if it isn't a Jung state.
std::optional<xml::Element> migrate (const xml::Element& saved, Content& report);

// Applies a saved document (after migrate()). Returns false (and changes nothing) if it isn't a Jung state.
// `content` receives the saved sample IDs, Groove, variations and warnings.
bool restore (const xml::Element& saved, ParamPort& params, Content& content);

// A sample ID a song may carry: "factory:<relative path>" or "user:<id>", with no absolute path or "..". Anything
// else is ignored with a warning.
bool isValidSampleId (std::string_view id);
} // namespace jung::state
