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
        { "The cycles", { "THE CYCLES", { "Top: the sound coming in, live.", "Middle: voice 1 and voice 2, by themselves.", "Bottom: what goes out, both together.", "Dashed lines: where each cycle begins." } } },
        { "Cycles/Listen for", { "LISTEN FOR", { "How low or high the part is:", "LOW for bass, MID for most others,", "HIGH for flute, violin, high voices." } } },
        { "Cycles/Gate", { "GATE", { "Sounds quieter than this are silenced.", "Turn it up if noise gets in." } } },
        { "Shape/Shape", { "SHAPE", { "What every cycle is redrawn as.", "VOICE keeps the sound's own shape." } } },
        { "Shape/Width", { "WIDTH", { "Where the middle of the cycle falls:", "a thin or wide pulse, a bent sine.", "Works with every shape but VOICE." } } },
        { "Shape/Dynamics", { "DYNAMICS", { "100%: each cycle as loud as it was.", "0%: all of them equally loud." } } },
        { "Shape/Consonants", { "CONSONANTS", { "Sounds without cycles: s, t, breath,", "bow, pick. They are not redrawn, only", "turned up or down here." } } },
        { "Every 2nd cycle/Octave", { "EVERY 2ND CYCLE", { "KEEP: every cycle is drawn.", "OCTAVE DOWN: two cycles become one.", "Their pictures: what SHAPE and BLEND do." } } },
        { "Every 2nd cycle/Blend", { "BLEND", { "Left: every 2nd cycle is removed, gritty.", "Right: one shape is stretched over two,", "full and low. In between: both.", "Works with OCTAVE DOWN only." } } },
        { "Every 2nd cycle/How much", { "HOW MUCH", { "All the way: only the lower octave.", "Less: the note itself comes back.", "Works with OCTAVE DOWN only." } } },
        { "Shape 2/Shape", { "SHAPE", { "What voice 2 redraws every cycle as.", "It draws the same cycles as voice 1." } } },
        { "Shape 2/Width", { "WIDTH", { "As voice 1's WIDTH, for voice 2." } } },
        { "Shape 2/Phase", { "PHASE", { "How much later (+) or earlier voice 2's", "cycles begin. 90 degrees: a quarter of", "the sound's own cycle." } } },
        { "Every 2nd cycle, shape 2/Octave", { "EVERY 2ND CYCLE", { "The same for voice 2 alone: it can be", "an octave below voice 1." } } },
        { "Every 2nd cycle, shape 2/Blend", { "BLEND", { "As voice 1's BLEND, for voice 2.", "Works with OCTAVE DOWN only." } } },
        { "Every 2nd cycle, shape 2/How much", { "HOW MUCH", { "As voice 1's HOW MUCH, for voice 2.", "Works with OCTAVE DOWN only." } } },
        { "Shapes/Balance", { "BALANCE", { "How much of each voice is heard. Left:", "only 1. Middle: both alike. Right: only 2.", "Double-click: the middle." } } },
        { "Filter/Cutoff", { "CUTOFF", { "Takes away the brightness above this.", "All the way up: no filter." } } },
        { "Filter/Emphasis", { "EMPHASIS", { "A peak at the cutoff." } } },
        { "Filter/Follow", { "FOLLOW", { "The cutoff goes up and down with the", "note. 100%: exactly as far." } } },
        { "Filter/Open", { "DEPTH", { "How far each note opens the filter,", "in octaves over CUTOFF. 0: not at all." } } },
        { "Filter/Touch", { "TOUCH", { "How much your playing opens the filter.", "0: every note the same. 50%: louder is", "more open. 100%: it follows every move,", "like an auto-wah (with S all the way up)." } } },
        { "Filter envelope", { "FILTER ENVELOPE", { "How each note opens the filter and lets", "it close: from CUTOFF up by DEPTH.", "White line: how far it really opened", "in the last 3 seconds." } } },
        { "Filter/Attack", { "ATTACK", { "How fast each note opens the filter.", "It always starts from closed, also when", "a note follows straight on another." } } },
        { "Filter/Decay", { "DECAY", { "How fast it then falls to SUSTAIN." } } },
        { "Filter/Sustain", { "SUSTAIN", { "How open it stays while the note sounds,", "as a share of DEPTH." } } },
        { "Filter/Release", { "RELEASE", { "How slowly it closes after the note", "has ended. A new note cuts it short." } } },
        { "LFO/Shape", { "LFO", { "A slow wave that moves WIDTH or PHASE", "by itself. Every note starts it again,", "always at the wave's beginning." } } },
        { "LFO/Rate", { "RATE", { "How fast the wave goes round." } } },
        { "LFO/Delay", { "DELAY", { "How long after a note's start the", "wave takes to reach its full RATE:", "it speeds up gently. 0: at once." } } },
        { "LFO/Amount", { "AMOUNT", { "How far it moves the knobs, to both sides", "of where they are set: the amber arc", "round them. 0: no LFO." } } },
        { "LFO/Width 1", { "WIDTH 1", { "The LFO moves voice 1's WIDTH.", "(It does nothing to VOICE.)" } } },
        { "LFO/Width 2", { "WIDTH 2", { "The LFO moves voice 2's WIDTH. Heard", "while voice 2 is on." } } },
        { "LFO/Phase 2", { "PHASE 2", { "The LFO moves voice 2's PHASE. Heard", "while voice 2 is on." } } },
        { "Output/Mix", { "MIX", { "The original sound (0%) against the", "redrawn one (100%)." } } },
        { "Output/Output", { "OUTPUT", { "The level going out." } } },
        { "Meters", { "METERS", { "The level in and out." } } },
        { "Voice 1 on", { "VOICE 1", { "Is it heard? A click moves BALANCE: all", "the way to voice 2, or back to both.", "One of the two is always on." } } },
        { "Voice 2 on", { "VOICE 2", { "Is it heard? A click moves BALANCE: back", "to both, or all the way to voice 1.", "Off, its controls are faded." } } },
        { "Voice 1 level", { "LEVEL", { "How loud voice 1 is heard, after BALANCE." } } },
        { "Voice 2 level", { "LEVEL", { "How loud voice 2 is heard, after BALANCE." } } },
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
