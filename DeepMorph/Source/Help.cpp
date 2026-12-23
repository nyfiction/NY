#include "Help.h"
#include <cstdlib>
#include <fstream>
#include <map>

namespace deepmorph
{
namespace fs = std::filesystem;

// (a line is at most ~42 letters: DeepMorphTests checks that every one fits its balloon)
static const std::map<std::string, HelpText>& texts()
{
    static const std::map<std::string, HelpText> list {
        { "The cycles", { "THE CYCLES", { "Above: the sound coming in, live.", "Below: what it is turned into.", "Dashed lines: where each cycle begins." } } },
        { "Cycles/Listen for", { "LISTEN FOR", { "How low or high the part is:", "LOW for bass, MID for most others,", "HIGH for flute, violin, high voices." } } },
        { "Cycles/Gate", { "GATE", { "Sounds quieter than this are silenced.", "Turn it up if noise gets in." } } },
        { "Shape/Shape", { "SHAPE", { "What every cycle is redrawn as.", "VOICE keeps the sound's own shape." } } },
        { "Shape/Width", { "WIDTH", { "Where the middle of the cycle falls:", "a thin or wide pulse, a bent sine.", "Works with every shape but VOICE." } } },
        { "Shape/Dynamics", { "DYNAMICS", { "100%: each cycle as loud as it was.", "0%: all of them equally loud." } } },
        { "Shape/Consonants", { "CONSONANTS", { "Sounds without cycles: s, t, breath,", "bow, pick. They are not redrawn, only", "turned up or down here." } } },
        { "Every 2nd cycle/Octave", { "EVERY 2ND CYCLE", { "KEEP: every cycle is drawn.", "OCTAVE DOWN: two cycles become one.", "Their pictures: what SHAPE and BLEND do." } } },
        { "Every 2nd cycle/Blend", { "BLEND", { "Left: every 2nd cycle is removed, gritty.", "Right: one shape is stretched over two,", "full and low. In between: both.", "Works with OCTAVE DOWN only." } } },
        { "Every 2nd cycle/How much", { "HOW MUCH", { "All the way: only the lower octave.", "Less: the note itself comes back.", "Works with OCTAVE DOWN only." } } },
        { "Filter/Cutoff", { "CUTOFF", { "Takes away the brightness above this.", "All the way up: no filter." } } },
        { "Filter/Emphasis", { "EMPHASIS", { "A peak at the cutoff." } } },
        { "Filter/Follow", { "FOLLOW", { "The cutoff goes up and down with the", "note. 100%: exactly as far." } } },
        { "Filter/Open", { "OPEN", { "Louder sounds open the filter, by up to", "this many octaves." } } },
        { "Output/Mix", { "MIX", { "The original sound (0%) against the", "redrawn one (100%)." } } },
        { "Output/Output", { "OUTPUT", { "The level going out." } } },
        { "Meters", { "METERS", { "The level in and out." } } },
        { "Match", { "MATCH", { "Sets OUTPUT: as loud as the original.", "Click it and play for 3 seconds.", "The number: how much louder it is now." } } },
        { "Presets", { "PRESETS", { "Click the name for the list; < > step.", "SAVE keeps the settings you have now." } } },
        { "Help", { "HELP", { "On: these balloons show every time.", "Off: each shows only the first time." } } },
    };
    return list;
}

const HelpText* Help::find (const std::string& control)
{
    const auto it = texts().find (control);
    return it == texts().end() ? nullptr : &it->second;
}
std::vector<std::string> Help::controls()
{
    std::vector<std::string> names;
    for (const auto& [name, text] : texts()) names.push_back (name);
    return names;
}

Help& Help::shared() { static Help help; return help; }

Help::Help()
{
#if defined (_WIN32)
    if (const wchar_t* appData = _wgetenv (L"APPDATA")) folder = fs::path (appData) / "NY" / "DeepMorph";
#else
    if (const char* home = std::getenv ("HOME")) folder = fs::path (home) / "Library/Application Support/NY/DeepMorph";
#endif
    load();
}

void Help::useFolder (const fs::path& f) { folder = f; load(); }

// "DeepMorph help 1", then a line per control seen, "always" if HELP is on
void Help::load()
{
    seen.clear();
    on = false;
    std::ifstream in (folder / "help.txt");
    std::string line;
    if (! std::getline (in, line) || line.rfind ("DeepMorph help", 0) != 0) return;
    while (std::getline (in, line))
        if (line == "always") on = true;
        else if (find (line) != nullptr) seen.insert (line);
}
void Help::store() const   // (a folder that can't be written: remembered until the music app closes)
{
    if (folder.empty()) return;
    std::error_code ec;
    fs::create_directories (folder, ec);
    std::ofstream out (folder / "help.txt", std::ios::trunc);
    out << "DeepMorph help 1\n";
    if (on) out << "always\n";
    for (const auto& s : seen) out << s << "\n";
}

bool Help::wants (const std::string& control) const { return find (control) != nullptr && (on || seen.count (control) == 0); }
void Help::saw (const std::string& control) { if (seen.insert (control).second) store(); }
void Help::setAlways (bool b) { if (b == on) return; on = b; store(); }
} // namespace deepmorph
