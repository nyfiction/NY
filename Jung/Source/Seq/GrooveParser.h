// Reads Grooves from JSON, and lists the factory Grooves compiled into the plugin.
//
// Format (one file per Groove, Grooves/<id>.json):
//
//   { "id": "twostep", "name": "Two-Step", "bpm": 174,
//     "meter": [4, 4],          optional, default 4/4
//     "resolution": 16,         optional: steps per bar, default 16
//     "patterns": [             exactly 12 (fewer: the rest are silent)
//       { "name": "Verse 1", "bars": 1,
//         "pressure": "busy",       optional: busy (default), rolls or double (see Groove.h)
//         "rollVoices": [2, 5, 6, 8],   optional: the voices "rolls" repeats
//         "lanes": { "1": "X...x.....X.....",          voice 1..8 -> hits
//                    "3": "x.o.x.o.x.o.x.o.",
//                    "3+": ".g.g.g.g.g.g.g.g",         "+" = density layer 1, "++" = layer 2
//                    "8s": "0...........4...",         "s" = slice numbers for voice 8's hits
//                    "B":  "X---..x-S-......",         0.29.0, the bass line: notes (X x o g,
//                    "Bn": "1.....5.3.......",         S s = slide), holds (-); degrees 1..7;
//                    "Bo": "......-........." },       octaves _ - . + ^; "Ba": b / # accidentals
//         "bassScale": "minor", "bassLow": 28 },   optional: the line's scale and register (see
//                                                  GrooveParser.cpp parseBass)
//       ... ],
//     "meters": [               optional (0.25.0): the same 12 patterns written for other meters;
//       { "meter": [3, 4], "resolution": 12, "patterns": [ ... ] },   the host's meter picks the
//       ... ] }                 set, a meter without one plays the main set fitted to the bar
//
// Hit strings: one character per step, bars * resolution of them. '|' and spaces are ignored.
//   X = accent (velocity 1.0, the groove's backbone)   x = 0.8   o = 0.6   g = ghost 0.35
//   . = rest
// Slice strings: '.' = the voice's own slice, 0-9 then a-v = slice 0..31 (for that step's hit).

#pragma once

#include <string>
#include <vector>
#include <memory>
#include "Groove.h"

namespace jung
{
// Parses one Groove. On failure returns nullptr and a readable error.
std::unique_ptr<Groove> parseGroove (const std::string& json, std::string& error);

struct FactoryGroove
{
    std::string id, name;
    std::string json;
};

// The Grooves compiled into the plugin (Grooves/*.json), in display order.
const std::vector<FactoryGroove>& factoryGrooves();
const FactoryGroove* findFactoryGroove (const std::string& id);

// 0.106.0: true when two Groove files are the same but for their top-level "name" (a factory Groove renamed: a song's
// copy from before the rename is not an edit). Both must parse as JSON objects.
bool sameGrooveButName (const std::string& a, const std::string& b);
} // namespace jung
