#pragma once
// Audio Unit effects in the mixer's channels (the owner, 2026-12-15: plug-in slots in the big mixer; effects only,
// never instruments). Taken from Wuv's (Wuv/Source/Core/AudioUnits, PluginSkipList; hosted through makeasound's
// Hosting library): the list of installed effects, read from macOS without opening any (a misbehaving plug-in can't
// hang or crash the scan), filtered by a skip table; and an fx::Effect wrapping a loaded Audio Unit.
//
// The skip table: rules built in (below in AudioUnits.cpp) plus the user's own file of the same format,
// ~/Library/Application Support/Wuvi/AudioUnitSkipList.txt. A plug-in that crashes Wuvi while loading is added
// there by itself (a crash guard file names it while it loads), so it can't happen twice.
//
// Only Audio Units v2 for now (most installed effects); v3 ones are left out of the list, as in Wuv.
#include <EffectsCore/Effect.h>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace MakeASound::Hosting { class HostedPlugin; }

namespace wuvi
{
// What Wuvi knows about an Audio Unit without opening it (from macOS's list and the bundle's Info.plist)
struct PluginInfo
{
    std::string identifier;   // "AudioUnit:Effects/aufx,dely,appl" (Wuv's spelling: the same in both apps)
    std::string name, maker;  // as macOS lists it ("Maker: Name")
    std::string type, subtype, makerCode;   // 4-letter codes
    std::string bundleId;     // from its Info.plist (may be empty, e.g. built into macOS)
    std::string version;
    std::string fullName() const { return maker.empty() ? name : maker + " " + name; }
};

struct SkipRule
{
    std::string match, value, reason;   // match: maker-code, maker, bundle or plugin
    std::string source;                 // "built in" or the user's file
    int line = 0;
};

class SkipList
{
public:
    void addRules (const std::string& text, const std::string& source, std::vector<std::string>* problems = nullptr);
    const SkipRule* find (const PluginInfo&) const;   // the first rule that matches, or null
    const std::vector<SkipRule>& rules() const { return list; }
private:
    std::vector<SkipRule> list;
};

const SkipList& pluginSkipList();
std::string builtInSkipListText();
std::filesystem::path userSkipListFile();
void setUserSkipListFile (const std::filesystem::path&);   // tests and --snapshot: never the real one
void addUserSkipRule (const std::string& match, const std::string& value, const std::string& reason);

struct AudioUnitCatalog
{
    std::vector<PluginInfo> usable;                        // sorted by maker, then name
    std::vector<std::pair<PluginInfo, SkipRule>> skipped;  // and why
    int version3Count = 0;                                 // left out (not supported yet)
};
// The installed effect Audio Units (types aufx and aumf), read once; rescan = read again
const AudioUnitCatalog& audioUnitCatalog (bool rescan = false);
PluginInfo audioUnitInfo (const std::string& identifier);

// Loads an Audio Unit as an effect. Refuses one the skip table matches (without opening it) and one that takes no
// sound in (an instrument). Main thread.
std::unique_ptr<fx::Effect> createAudioUnitEffect (const std::string& identifier, std::string& error);
void setAudioUnitCrashGuardFile (const std::filesystem::path&);
std::string takeCrashedAudioUnit();   // at start: a plug-in that crashed Wuvi last time (now skipped); "" if none

// The plug-in inside an Audio Unit effect (null for other effects): its parameters and own window
MakeASound::Hosting::HostedPlugin* hostedPluginOf (fx::Effect&);
// Every parameter of `from` that differs, set on `to` (two copies of one plug-in: the Master's for monitoring and its
// copy for the file)
void copyPluginParameters (fx::Effect& from, fx::Effect& to);

std::string encodeAudioUnitState (const std::string& bytes);
std::optional<std::string> decodeAudioUnitState (const std::string& text);
} // namespace wuvi
