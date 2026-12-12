#pragma once
// The skip table: which Audio Units Wuv must never load (Resources/AudioUnitSkipList.txt, built in, plus the user's
// own file of the same format in Application Support). Plain matching; nothing here loads a plug-in. (0.44.0: no JUCE.)
#include <filesystem>
#include <string>
#include <vector>

namespace wuv
{
// What Wuv knows about an Audio Unit without opening it (from macOS's list and the bundle's Info.plist)
struct PluginInfo
{
    std::string identifier;   // "AudioUnit:Effects/aufx,dely,appl": how presets and chains name it (since 0.9.0)
    std::string name, maker;  // "AUDelay", "Apple"
    std::string type, subtype, makerCode;   // 4-letter codes
    std::string bundleId;     // from its Info.plist (may be empty, e.g. built into macOS)
    std::string version;
};

struct SkipRule
{
    std::string match, value, reason;
    std::string source;   // "built in" or the user's file
    int line = 0;
};

class SkipList
{
public:
    // Reads rules from text in the table's format; bad lines are reported in `problems`
    void addRules (const std::string& text, const std::string& source, std::vector<std::string>* problems = nullptr);
    // The first rule that matches, or null
    const SkipRule* find (const PluginInfo&) const;
    const std::vector<SkipRule>& rules() const { return list; }

private:
    std::vector<SkipRule> list;
};

// The table Wuv uses: the built-in rules plus the user's file (read once; reload() after the user file changes)
const SkipList& pluginSkipList();
std::filesystem::path userSkipListFile();
void setUserSkipListFile (const std::filesystem::path&);   // tests and --snapshot: never the real one
void reloadPluginSkipList();
// Adds a rule to the user's file (e.g. a plug-in that crashed Wuv) and reloads
void addUserSkipRule (const std::string& match, const std::string& value, const std::string& reason);
// The built-in table's text (for the tests)
std::string builtInSkipListText();
} // namespace wuv
