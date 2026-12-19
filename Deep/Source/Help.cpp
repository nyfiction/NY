#include "Help.h"
#include <cstdlib>
#include <fstream>
#include <map>

namespace deep
{
namespace fs = std::filesystem;

// (a line is at most ~42 letters: DeepTests checks that every one fits its balloon)
static const std::map<std::string, HelpText>& texts()
{
    static const std::map<std::string, HelpText> list {
        { "The note", { "THE NOTE", { "The note being played, its 12 harmonics.", "White line: before. Bar: after.", "Dashed: the even fall of a plucked string." } } },
        { "Spectrum", { "SPECTRUM", { "On top: what BASS and TONE do now.", "Below: the sound, before (line) and after.", "Hold a knob: its part lights up." } } },
        { "Bass/Sub", { "SUB", { "Lifts a weak fundamental, note by note.", "Notes that have enough are left alone.", "Nothing is added below a bass's low E." } } },
        { "Bass/Boom", { "BOOM", { "Holds down low notes that are too boomy.", "Higher = held down more." } } },
        { "Bass/Harmonics", { "HARMONICS", { "Brings out harmonics 2-4: more body, and", "the bass is heard on small speakers." } } },
        { "Bass/Smooth", { "SMOOTH", { "Takes away a hard, synth-like buzz:", "fills gaps and trims bumps in the mids.", "The balance of bass and mids stays." } } },
        { "Bass/Octave", { "OCTAVE", { "Adds a note an octave below high notes.", "FROM sets where it starts." } } },
        { "Bass/Octave from", { "OCTAVE FROM", { "The lowest note that gets an octave.", "Works while OCTAVE is on." } } },
        { "Tone/Tone", { "TONE", { "The balance of bass and mids.", "Left: more bass. Right: more mids." } } },
        { "Tone/Low cut", { "LOW CUT", { "Removes rumble below this frequency.", "A bass's low E is 41 Hz." } } },
        { "Tone/Mud", { "MUD", { "Turns the boxy range around 420 Hz", "down or up." } } },
        { "Tone/Highs", { "HIGHS", { "Turns string noise, breath (over 2 kHz)", "down or up." } } },
        { "Level/Even notes", { "EVEN NOTES", { "Makes loud and quiet notes alike in", "loudness. Higher = more alike." } } },
        { "Level/Output", { "OUTPUT", { "The level, before a safety limiter that", "stops peaks over -1 dB." } } },
        { "Meters", { "METERS", { "The level in and out. GR: how far EVEN", "NOTES turns the sound down now." } } },
        { "Match", { "MATCH", { "Sets OUTPUT so Deep is as loud as the", "original. Click it and play 3 seconds.", "The number: how much louder it is now." } } },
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
    if (const wchar_t* appData = _wgetenv (L"APPDATA")) folder = fs::path (appData) / "NY" / "Deep";
#else
    if (const char* home = std::getenv ("HOME")) folder = fs::path (home) / "Library/Application Support/NY/Deep";
#endif
    load();
}

void Help::useFolder (const fs::path& f) { folder = f; load(); }

// "Deep help 1", then a line per control seen, "always" if HELP is on
void Help::load()
{
    seen.clear();
    on = false;
    std::ifstream in (folder / "help.txt");
    std::string line;
    if (! std::getline (in, line) || line.rfind ("Deep help", 0) != 0) return;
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
    out << "Deep help 1\n";
    if (on) out << "always\n";
    for (const auto& s : seen) out << s << "\n";
}

bool Help::wants (const std::string& control) const { return find (control) != nullptr && (on || seen.count (control) == 0); }
void Help::saw (const std::string& control) { if (seen.insert (control).second) store(); }
void Help::setAlways (bool b) { if (b == on) return; on = b; store(); }
} // namespace deep
