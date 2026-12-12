#pragma once
// Audio Units (M7): the list of installed effect Audio Units, read from macOS without opening any of them (so a
// misbehaving plug-in can't hang or crash the scan), filtered by the skip table (PluginSkipList); and an Effect that
// wraps a loaded Audio Unit, so presets, chains, Preview, Apply, undo and Repeat treat it like a built-in effect.
// Since 0.44.0 the plug-ins are hosted through makeasound (DEV/Libs/makeasound, its Hosting library), not JUCE.
//
// Only Audio Units v2 for now (most installed effects); v3 ones are left out of the list.
#include "PluginSkipList.h"
#include "Effects.h"
#include <filesystem>
#include <optional>

namespace MakeASound::Hosting { class HostedPlugin; }

namespace wuv
{
struct AudioUnitCatalog
{
    std::vector<PluginInfo> usable;                        // sorted by maker, then name
    std::vector<std::pair<PluginInfo, SkipRule>> skipped;  // and why
    int version3Count = 0;                                 // left out (not supported yet)
};
// The installed effect Audio Units (types aufx and aumf), read once; rescan = read again (after installing some,
// or after the skip table changed)
const AudioUnitCatalog& audioUnitCatalog (bool rescan = false);
// What macOS says about one identifier (empty name if it isn't installed)
PluginInfo audioUnitInfo (const std::string& identifier);

// Loads an Audio Unit as an Effect (named "AU:" + identifier). Refuses one the skip table matches, without opening
// it. While it loads, the crash guard file (if set) holds its identifier: if Wuv crashes there, the next start finds
// it and adds the plug-in to the user's skip table.
std::unique_ptr<Effect> createAudioUnitEffect (const std::string& identifier, std::string& error);
void setAudioUnitCrashGuardFile (const std::filesystem::path&);
// At start: a plug-in that crashed Wuv last time (empty if none); it is added to the user's skip table here
std::string takeCrashedAudioUnit();

// The plug-in inside an Audio Unit effect (null for other effects): its factory presets, parameters and own window
MakeASound::Hosting::HostedPlugin* hostedPluginOf (Effect&);
bool isAudioUnitEffect (const Effect&);

// A plug-in's settings as text, for presets and chains: standard base64 of its state (an Audio Unit's ClassInfo
// property list). Reading also takes the form Wuv 0.43 and earlier wrote ("<byte count>." then JUCE's own 6-bit
// code), so presets saved by them still load. Nothing on text that is neither.
std::string encodeAudioUnitState (const std::string& bytes);
std::optional<std::string> decodeAudioUnitState (const std::string& text);
} // namespace wuv
