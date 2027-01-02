// Add-on packs (1.7.1): a pack installed beside the factory library brings presets, kits and Grooves of its own, so the
// code knows nothing about any particular pack. A pack puts its samples and their index (library-<name>.json, read by
// SampleLibrary) into the library folder, plus one definition file, addon-<name>.json:
//
//   { "format": "jung-addon", "version": 1, "name": "...", "group": "<preset menu group>",
//     "grooves": [ <a whole factory-format Groove object>, ... ],
//     "kits":    [ { "id": "...", "name": "...", "bassKit": "<factory bass kit id>", "bassFrom": "<its factoryKitBass key>",
//                    "voices": [ { "sample": "factory:...", "fallback": "factory:...", "settings": { "level": -9.5, ... } } x8 ] } ],
//     "presets": [ { "name": "...", "groove": "...", "kit": "...", "bassKit": "...", "showoff": "...",
//                    "globals": { "varAmount": 0.3, ... }, "bassSettings": { "bass_level": -11.6, ... } } ] }
//
// The packs are read once, from the library folder Jung reads (or $JUNG_ADDON_DIR), the first time the presets, kits or
// Grooves are asked for, and only where allowed() is on: Jung itself turns it on, the tools that make the factory
// library and the installers never do (their catalog must be Jung's own). Removing a pack's files removes it from the
// next Jung opened. A song naming a pack's preset or kit opens without it as with any unknown one.

#pragma once

#include "Sounds.h"
#include <array>
#include <string>
#include <utility>
#include <vector>

namespace jung::addons
{
struct VoiceDef
{
    std::string sample, fallback;   // "" = none (an empty sample: a synth voice)
    std::vector<std::pair<std::string, float>> settings;
};

struct KitDef
{
    std::string id, name, bassKit, bassFrom;
    std::array<VoiceDef, 8> voices;
    std::vector<Sound> sounds;   // 1.12.0 (each voice's "sounds")
};

struct PresetDef
{
    std::string name, groove, kit, bassKit, showoff;
    std::vector<std::pair<std::string, float>> globals, bassSettings, voiceSettings;   // voiceSettings (1.8.0): "v2_push": -20, ...
};

struct GrooveDef
{
    std::string id, name, json;
};

struct Pack
{
    std::string name, group;
    std::vector<GrooveDef> grooves;
    std::vector<KitDef> kits;
    std::vector<PresetDef> presets;
};

// On in Jung itself (the plug-in); off by default, so tools and tests see only the built-in catalog.
bool& allowed();

// The packs installed (empty when not allowed), read once; their order: by file name.
const std::vector<Pack>& installed();

// Reading and writing a pack's definition file (the pack builder writes it; installed() reads it).
bool parse (const std::string& text, Pack& pack, std::string& error);
std::string toJson (const Pack& pack);

// Helpers for the catalog: a pack's kit by id; the pack showoff line of a preset ("" if none).
const KitDef* findKit (const std::string& id);
std::string showoffOf (const std::string& preset);
} // namespace jung::addons
