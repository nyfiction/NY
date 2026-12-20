#include "Help.h"
#include <cstdlib>
#include <fstream>
#include <map>

namespace fuz
{
namespace fs = std::filesystem;

// (a line is at most ~42 letters: FuzTests checks that every one fits its balloon)
static const std::map<std::string, HelpText>& texts()
{
    static const std::map<std::string, HelpText> list {
        { "String", { "STRING", { "The bass coming in, and the note it plays.", "The synth plays one note at a time." } } },
        { "Notes", { "NOTES", { "The last 4 seconds, as in a MIDI editor:", "up = higher, bright = a hard pluck. Bars", "bend with the string; two notes, two bars." } } },
        { "String/Release", { "RELEASE", { "How slowly the gate closes. Longer: notes", "fade out. Shorter: silence sooner." } } },
        { "Gate meter", { "GATE", { "The string's level; the line is the gate.", "Lit = open. An outline = shut: silence." } } },
        { "Leveler meter", { "LEVELER", { "How far the leveler turns this note up", "(over the line) or down (under it)." } } },
        { "Clean wave", { "CLEAN", { "The bass itself: its lows, for weight.", "The bar: how loud this layer is." } } },
        { "Synth wave", { "SYNTH", { "A synth that plays your notes along,", "in step with the string.", "The bar: how loud this layer is." } } },
        { "Fuzz wave", { "FUZZ", { "The bass and the synth, distorted.", "The bar: how loud this layer is." } } },
        { "Mix wave", { "OUTPUT", { "All three layers together." } } },
        { "String/Input", { "INPUT", { "The level going in. Raise it for a quiet", "bass: the fuzz gets denser too." } } },
        { "String/Leveler", { "LEVELER", { "Brings soft and hard notes together, so", "the fuzz takes on every note.", "Each note still fades as you play it." } } },
        { "String/Gate", { "GATE", { "Silences everything under this level.", "Lower it if notes are cut off early." } } },
        { "Clean/Low cut", { "LOW CUT", { "Removes the lowest lows of this layer.", "A bass's low E is 41 Hz." } } },
        { "Clean/Top", { "TOP", { "Keeps this layer under this frequency:", "higher = more of the bass's own sound." } } },
        { "Clean/Even", { "EVEN", { "Makes loud and quiet notes alike", "in this layer." } } },
        { "Clean/Warmth", { "WARMTH", { "Adds harmonics to the lows, gently:", "for a bass that sounds thin or plain." } } },
        { "Clean/Level", { "CLEAN LEVEL", { "How much of the bass itself is heard." } } },
        { "Synth/Cutoff", { "CUTOFF", { "How bright the synth is.", "SWEEP moves it at every note." } } },
        { "Synth/Sweep", { "SWEEP", { "Opens the synth's filter at each note,", "then lets it close. Below 0: the opposite." } } },
        { "Synth/Sub", { "SUB", { "Adds a note an octave below.", "Best for notes high on the neck." } } },
        { "Synth/Level", { "SYNTH LEVEL", { "How much of the synth is heard directly.", "The fuzz gets it too: see SOURCE." } } },
        { "Fuzz/Sustain", { "SUSTAIN", { "How hard the fuzz is driven:", "higher = denser, and notes last longer." } } },
        { "Fuzz/Tone", { "TONE", { "Left: gritty mids. Right: a thin fizz", "over a hollow middle." } } },
        { "Fuzz/Swell", { "SWELL", { "The fuzz grows into every note", "instead of starting at once." } } },
        { "Fuzz/Source", { "SOURCE", { "What is distorted: the bass (left),", "the synth (right), or some of both." } } },
        { "Fuzz/Level", { "FUZZ LEVEL", { "How much of the fuzz is heard." } } },
        { "Output/Level", { "OUTPUT", { "The level, before a safety limiter that", "stops peaks over -1 dB." } } },
        { "Meters", { "METERS", { "The level in and out." } } },
        { "Match", { "MATCH", { "Sets OUTPUT: as loud as the bass alone.", "Click it and play 3 seconds.", "The number: how much louder it is now." } } },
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
    if (const wchar_t* appData = _wgetenv (L"APPDATA")) folder = fs::path (appData) / "NY" / "DeepFuzz";
#else
    if (const char* home = std::getenv ("HOME")) folder = fs::path (home) / "Library/Application Support/NY/DeepFuzz";
#endif
    load();
}

void Help::useFolder (const fs::path& f) { folder = f; load(); }

// "DeepFuzz help 1", then a line per control seen, "always" if HELP is on
void Help::load()
{
    seen.clear();
    on = false;
    std::ifstream in (folder / "help.txt");
    std::string line;
    if (! std::getline (in, line) || line.rfind ("DeepFuzz help", 0) != 0) return;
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
    out << "DeepFuzz help 1\n";
    if (on) out << "always\n";
    for (const auto& s : seen) out << s << "\n";
}

bool Help::wants (const std::string& control) const { return find (control) != nullptr && (on || seen.count (control) == 0); }
void Help::saw (const std::string& control) { if (seen.insert (control).second) store(); }
void Help::setAlways (bool b) { if (b == on) return; on = b; store(); }
} // namespace fuz
