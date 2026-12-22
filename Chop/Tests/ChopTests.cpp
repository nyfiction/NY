// Unit tests for Chop's own core (the Cut Notes writer, the review, the keyboards, presets, recording's choices, the
// effects), without a window. 1.3.0: plain C++ with Chop's own runner (Check.h), no JUCE.
// The keyboard's playing is SamplePlay's: tested there (DEV/Libs/SamplePlay/tests/run_tests.sh).
// The analysis and the zone set are SampleCore's: tested there (DEV/Libs/SampleCore/tests/run_tests.sh).
//
//   ChopTests [outputDir]
//     outputDir (optional): where tests write their files (default <build>/test-output), e.g. the generated test
//     recording, to listen to. Tests never write next to the owner's recordings: SAMPLES ALL is read-only.
//   CHOP_TEST="<group name>": that group only.
// Exit code 0 = all tests passed. Also registered with ctest.

#include <iostream>
#include <map>
#include <random>
#include <set>
#include "../Source/Core.h"
#include "../Source/Export/Writer.h"
#include "../Source/Review/Review.h"
#include "../Source/Record/AudioInputs.h"
#include "../Source/Play/BassKeyboard.h"
#include "../Source/Play/DrumKeyboard.h"
#include "../Source/Play/ChordKeyboard.h"
#include "../Source/Detect/TypeGuess.h"
#include "../Source/Detect/BestTakes.h"
#include "../Source/Record/NoteSpectrum.h"
#include "../Source/Play/Limiter.h"
#include "../Source/Play/Effects.h"
#include "../Source/Presets/Presets.h"
#include "../Source/Presets/ZoneDocument.h"
#include "../Source/Engine/Timeline.h"
#include "../Source/Engine/Engine.h"
#include "../Source/Gui/TypingKeys.h"
#include "../Source/AppFolders.h"
#include "../Source/BuildPaths.h"
#include "../Source/Text.h"
#include <MakeASound/MIDI/MIDI.h>
#include <SampleCore/Json.h>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <thread>

namespace
{
// The tests point CHOP_DATA_DIR at a scratch folder (never the real NY/Chop); Windows has no setenv (2.20.0)
void setDataDir (const std::filesystem::path& p)
{
#if defined (_WIN32)
    ::_wputenv_s (L"CHOP_DATA_DIR", p.wstring().c_str());
#else
    ::setenv ("CHOP_DATA_DIR", p.string().c_str(), 1);
#endif
}
void clearDataDir()
{
#if defined (_WIN32)
    ::_wputenv_s (L"CHOP_DATA_DIR", L"");
#else
    clearDataDir();
#endif
}
}
#include <chrono>
#include "TestRecording.h"   // SampleCore/tests: the generated recording
#include "Check.h"

namespace
{
namespace fs = std::filesystem;
namespace json = samplecore::json;
using check::that;
using check::same;
using check::near;
using check::section;

fs::path outputDir;
const double pi = 3.14159265358979323846;

// --- files ---
std::string bytes (const fs::path& f)
{
    std::ifstream in (f, std::ios::binary);
    return std::string ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>());
}
void writeTextFile (const fs::path& f, const std::string& t) { std::ofstream (f, std::ios::binary) << t; }
void fresh (const fs::path& dir)
{
    std::error_code ec;
    fs::remove_all (dir, ec);
    fs::create_directories (dir, ec);
}
bool isFile (const fs::path& f) { std::error_code ec; return fs::is_regular_file (f, ec); }
// "*" and "?" as the shell has them
bool matches (const std::string& name, const std::string& pattern)
{
    size_t n = 0, p = 0, star = std::string::npos, mark = 0;
    while (n < name.size())
    {
        if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == name[n])) { ++n; ++p; }
        else if (p < pattern.size() && pattern[p] == '*') { star = p++; mark = n; }
        else if (star != std::string::npos) { p = star + 1; n = ++mark; }
        else return false;
    }
    while (p < pattern.size() && pattern[p] == '*')
        ++p;
    return p == pattern.size();
}
std::vector<std::string> filesIn (const fs::path& dir, const std::string& pattern = "*")
{
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator (dir, ec))
        if (e.is_regular_file() && matches (e.path().filename().string(), pattern))
            out.push_back (e.path().filename().string());
    std::sort (out.begin(), out.end());
    return out;
}
std::vector<std::string> foldersIn (const fs::path& dir)
{
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator (dir, ec))
        if (e.is_directory())
            out.push_back (e.path().filename().string());
    return out;
}
json::Value readJson (const fs::path& f)
{
    const auto v = json::parse (bytes (f));
    return v ? *v : json::Value();
}
bool readWav (const fs::path& f, sc::Audio& a)
{
    std::string error;
    return sc::loadAudio (f, a, error);
}
std::string join (const std::vector<std::string>& v, const std::string& by)
{
    std::string s;
    for (const auto& x : v)
        s += (s.empty() ? "" : by) + x;
    return s;
}
bool contains (const std::vector<std::string>& v, const std::string& s) { return std::find (v.begin(), v.end(), s) != v.end(); }
bool has (const std::string& text, const std::string& part) { return text.find (part) != std::string::npos; }
std::string fixed (double v, int places) { return sc::text::fixed (v, places); }
float magnitude (const std::vector<float>& c, int from, int count)
{
    float p = 0.0f;
    for (int i = from; i < from + count && i < (int) c.size(); ++i)
        p = std::max (p, std::abs (c[(size_t) i]));
    return p;
}
// a text between two marks (from the first's start to the second's)
std::string part (const std::string& t, const std::string& from, const std::string& upTo)
{
    const auto a = t.find (from);
    if (a == std::string::npos)
        return {};
    const auto b = t.find (upTo, a);
    return t.substr (a, b == std::string::npos ? std::string::npos : b - a);
}
float random01 (std::mt19937& r) { return std::uniform_real_distribution<float> (0.0f, 1.0f) (r); }

// --- Writing ---
check::Group writerTests ("Writing Cut Notes and the zone file", []
{
    std::vector<sctest::Tone> tones;
    section ("The generated recording");
    std::vector<sctest::Expect> expects;
    const auto generated = sctest::testRecording (tones, expects);
    const auto dir = outputDir / "writer";
    fresh (dir);
    const auto src = dir / "Test Tones Samples.wav";
    sctest::writeTestWav (generated, src);
    const auto before = bytes (src);
    sc::Audio in;
    std::string error;
    that (sc::loadAudio (src, in, error), error);
    const auto an = sc::analyse (in);
    same ((int) an.notes.size(), 14);

    section ("Output folders \"Chop N\" (0.35.1): the first free number; the recording copied in; the notes in \"Cut Notes\"");
    that (sc::nextSampleCutFolder (dir) == dir / "Chop 1");
    that (sc::nextSampleCutFolder().parent_path() == sc::downloadsFolder(), "Downloads by default");
    that (sc::isSampleCutFolder (dir / "Chop 4") && sc::isSampleCutFolder (dir / "Sample Cut 12") && sc::isSampleCutFolder (dir / "SampleCut 3")
          && ! sc::isSampleCutFolder (dir / "Chop x") && ! sc::isSampleCutFolder (dir / "Chop ") && ! sc::isSampleCutFolder (dir / "Chopin 2"));
    that (sc::ownSampleCutFolder (src).empty(), "a recording elsewhere has no folder of its own");
    const auto folder = sc::nextSampleCutFolder (dir);
    sc::WriteOptions opt;
    opt.appVersion = "test";
    const auto r = sc::writeAll (in, an, src, folder, opt);
    that (r.error.empty(), r.error);
    that (r.sourceCopy == folder / "Rec 1 Original.wav", "the recording, as \"Rec 1 Original.wav\"");
    same (sc::recNameFor (folder), std::string ("Rec 1"));
    that (bytes (r.sourceCopy) == before, "byte for byte");
    that (filesIn (folder, ".*.copying").empty(), "no temp file left");

    section ("0.49.0: the unusable notes removed from the list: the same files, the log still names them");
    {
        sc::Analysis kept = an;
        sc::WriteOptions opt2 = opt;
        kept.notes.clear();
        for (const auto& n : an.notes)
            (n.excluded || n.root < 0 ? opt2.leftOut : kept.notes).push_back (n);
        that (! opt2.leftOut.empty() && kept.notes.size() < an.notes.size(), "the generated set has an unusable note");
        const auto folder2 = dir / "unusable removed" / "Chop 1";
        fs::create_directories (folder2.parent_path());
        const auto r2 = sc::writeAll (in, kept, src, folder2, opt2);
        that (r2.error.empty(), r2.error);
        const auto z1 = bytes (r.zoneWav), z2 = bytes (r2.zoneWav);
        that (! z1.empty() && z1 == z2, "the same zone file");
        that (sc::text::replaced (join (r.noteFiles, "|"), "Rec 1", "Rec") == sc::text::replaced (join (r2.noteFiles, "|"), "Rec 1", "Rec"), "the same notes written");
        auto logPart = [] (const fs::path& f)
        {
            const auto t = bytes (f);
            return part (t, "Notes found", "Zone file") + part (t, "Left out", "Warnings");
        };
        same (logPart (r2.log), logPart (r.log));
    }

    section ("One WAV per included note, named <base> <note> <kind> <take>");
    const std::vector<std::string> names { "E1 long 1", "A1 short 1", "D2 short 1", "G2 vibrato 1", "C3 short fall 1", "E2 long slide 1",
                                           "G4 long harmonic 1", "C2 short 1", "C2 short 2", "E1 long 2", "E1 short 1", "E1 short 2", "E1 short 3" };
    same (r.noteFiles.size(), names.size());
    const auto notesDir = folder / "Cut Notes";
    that (fs::is_directory (notesDir), "the Cut Notes folder");
    that (isFile (folder / "log.txt") && isFile (folder / "Rec 1 Multi.wav") && isFile (notesDir / "notes.json"),
          "log and zone file beside the recording, notes.json with the notes");
    that (filesIn (folder, "Rec 1 E*.wav").empty(), "no single note outside Cut Notes");
    for (const auto& n : names)
        that (isFile (notesDir / ("Rec 1 " + n + ".wav")), n);
    same (filesIn (folder, "*.tmp*").size() + filesIn (notesDir, "*.tmp*").size(), (size_t) 0, "no temp files left");

    section ("A cut: 4 ms before the onset to the end, 1 ms in / 20 ms out, the source's format and samples");
    {
        sc::Audio b;
        that (readWav (notesDir / "Rec 1 E1 long 1.wav", b));
        const auto& n = an.notes[0];
        const int from = n.onset - 192;
        same (b.rate, 48000.0);
        same (b.bits, 24);
        same (b.numChannels(), 2);
        same (b.frames(), n.end - from);
        if (b.numChannels() == 2 && b.frames() > 20000)
        {
            same (b.channels[0][0], 0.0f);
            same (b.channels[1][(size_t) b.frames() - 1], 0.0f);
            for (int i : { 600, 5000, 20000 })
                for (int c = 0; c < 2; ++c)
                    near (b.channels[(size_t) c][(size_t) i], in.channels[(size_t) c][(size_t) (from + i)], 2.0e-7);
            near (b.channels[0][24], 0.5f * in.channels[0][(size_t) (from + 24)], 1.0e-6);
        }
    }

    section ("notes.json: every note written, with what Jung needs");
    {
        const auto j = readJson (notesDir / "notes.json");
        same (j.get ("format").text(), std::string ("sample-cutter-notes"));
        same (j.get ("source").text(), src.filename().string());
        same (j.get ("sampleRate").asInt(), 48000);
        const auto& notes = j.get ("notes");
        that (notes.isList() && notes.size() == 13);
        if (notes.size() == 13)
        {
            const auto& e1 = notes.at (0);
            same (e1.get ("file").text(), std::string ("Rec 1 E1 long 1.wav"));
            same (e1.get ("name").text(), std::string ("E1"));
            same (e1.get ("note").text(), std::string ("E"));
            same (e1.get ("octave").asInt(), 1);
            same (e1.get ("midi").asInt(), 28);
            same (e1.get ("type").text(), std::string ("long"));
            same (e1.get ("kind").text(), std::string ("long"));
            same (notes.at (3).get ("kind").text(), std::string ("vibrato"));
            same (e1.get ("take").asInt(), 1);
            same (e1.get ("onsetFrame").asInt(), 192);
            that (e1.get ("attackFrame").asInt() >= 192);
            that (e1.has ("zone"));
            same (e1.get ("zoneTag").asInt(), 1);
            that (notes.at (3).has ("vibratoDepthCents"));
            that (notes.at (4).has ("departureFrame"));
            same (notes.at (5).get ("slideTo").text(), std::string ("F2"));
            near (notes.at (1).get ("cents").number(), 20.0, 3.0);
        }
    }

    section ("log.txt: counts, the left-out note with its guess and reason, the warnings");
    {
        const auto log = bytes (folder / "log.txt");
        that (has (log, "Notes found: 14, written: 13, left out: 1"));
        that (has (log, "long unclear: pitch can't be read"));
        that (has (log, "A1: no usable long take"));
        that (has (log, "Rec 1 Multi.wav"));
    }

    section ("Zone file: Jung's entry, every zone in tune, equal loudness, -1 dBFS");
    [&]
    {
        const auto entry = readJson (folder / "Rec 1 Multi.json");
        same (entry.get ("file").text(), std::string ("Rec 1 Multi.wav"));
        const auto& slices = entry.get ("slices");
        const auto& roots = entry.get ("roots");
        const auto& arts = entry.get ("articulations");
        that (slices.isList() && roots.isList() && arts.isList());
        if (! slices.isList() || ! roots.isList() || ! arts.isList())
            return;
        same (slices.size(), (size_t) 13);
        same (roots.size(), (size_t) 13);
        same (arts.size(), (size_t) 13);
        same (r.zones, 13);
        std::vector<std::string> order;
        for (size_t z = 0; z < roots.size(); ++z)
            order.push_back (std::to_string (roots.at (z).asInt()) + "/" + std::to_string (arts.at (z).asInt()));
        same (join (order, " "), std::string ("28/1 28/1 28/0 28/0 28/0 33/0 36/0 36/0 38/0 40/0 43/1 48/0 67/0"));
        same (entry.get ("zoneScheme").asInt(), 2);
        same (entry.get ("heldChoice").text(), std::string ("vibrato"));
        std::vector<std::string> kinds;
        for (const auto& v : entry.get ("kinds").items())
            kinds.push_back (v.text());
        same (join (kinds, " "), std::string ("long long short short short short short short short slide vibrato fall harmonic"));
        that (entry.get ("chordNotes").isList() && entry.get ("chordNotes").size() == 13);

        sc::Audio b;
        that (readWav (r.zoneWav, b));
        same (b.bits, 24);
        if (b.numChannels() != 2)
            return;
        const float peak = std::max (magnitude (b.channels[0], 0, b.frames()), magnitude (b.channels[1], 0, b.frames()));
        near (20.0f * std::log10 (peak), -1.0, 0.01);
        std::vector<float> mono ((size_t) b.frames());
        for (int i = 0; i < b.frames(); ++i)
            mono[(size_t) i] = 0.5f * (b.channels[0][(size_t) i] + b.channels[1][(size_t) i]);
        std::vector<double> levels;
        const double rate = b.rate;
        for (size_t z = 0; z < slices.size(); ++z)
        {
            const int a = slices.at (z).asInt(), e = z + 1 < slices.size() ? slices.at (z + 1).asInt() : b.frames();
            const int root = roots.at (z).asInt();
            same (mono[(size_t) a], 0.0f, "zone " + std::to_string (z) + " starts at silence (fade-in)");
            const double hz = sc::pitch::midiToHz (root);
            const auto kind = entry.get ("kinds").at (z).text();
            const bool moves = kind == "slide" || kind == "rise" || kind == "fall";
            const double note = sc::pitch::medianNoteOrShort (mono.data(), a, std::min (e, a + (int) ((moves ? 0.15 : 0.6) * rate)), rate,
                                                              std::max (25.0, hz / 2.5), hz * 1.5);
            that (note > 0.0, "zone " + std::to_string (z) + " has a pitch");
            if (note > 0.0)
            {
                const double folded = note - 12.0 * std::round ((note - root) / 12.0);
                near ((folded - root) * 100.0, 0.0, 5.0, "zone " + std::to_string (z) + " in tune");
            }
            double ss = 0.0;
            const int m = std::min (e - a, (int) (0.3 * rate));
            for (int c = 0; c < 2; ++c)
                for (int i = a; i < a + m; ++i)
                    ss += (double) b.channels[(size_t) c][(size_t) i] * b.channels[(size_t) c][(size_t) i];
            levels.push_back (10.0 * std::log10 (ss / (2.0 * m)));
        }
        for (double l : levels)
            near (l, levels[0], 0.5, "equal loudness");
        const int fallLen = slices.at (12).asInt() - slices.at (11).asInt();   // the C3 fall (zone 11) is kept whole
        that (fallLen > (int) ((an.notes[4].seconds - 0.03) * rate), "the fall is whole");
    }();

    section ("Held choice: long plain only keeps a vibrato where a note has no long plain take");
    {
        const auto vib = sc::zoneTags (an, sc::HeldChoice::vibratoElseLongPlain);
        const auto plain = sc::zoneTags (an, sc::HeldChoice::longPlainOnly);
        same (vib[3], 1);
        same (plain[3], 1);
        same (vib[0], 1);
        same (plain[0], 1);
        same (vib[6], -1);   // the unclear clang
        same (vib[1], 0);
        sc::Review edits;
        edits.setLabel (an.notes[0].onset, in.rate, sc::Label::vibrato);   // E1: now a vibrato (note 1) and a long (note 11)
        const auto both = edits.apply (an);
        const auto v2 = sc::zoneTags (both, sc::HeldChoice::vibratoElseLongPlain);
        const auto p2 = sc::zoneTags (both, sc::HeldChoice::longPlainOnly);
        same (v2[0], 1);
        same (v2[10], 0);
        same (p2[0], 0);
        same (p2[10], 1);
        same (sc::renderZones (in, both, sc::HeldChoice::vibratoElseLongPlain).zones(), 13, "both stay in the zone file");
    }

    section ("A folder with cut files: refused, the next number is free; replace overwrites in place");
    {
        that (sc::nextSampleCutFolder (dir) == dir / "Chop 2");
        that (! sc::writeAll (in, an, src, folder, opt).error.empty());
        const auto again = sc::writeAll (in, an, src, folder, opt, true);
        that (again.error.empty(), again.error);
        same (again.noteFiles.size(), (size_t) 13);
    }

    section ("A recording in its own SampleCut folder (Save and Process): written beside it, not copied; again: earlier cut files to the Trash");
    {
        const auto own = dir / "Sample Cut 7";
        fs::create_directories (own);
        const auto rec = own / "Recording 2026-12-02 14.00.00.wav";
        fs::copy_file (src, rec, fs::copy_options::overwrite_existing);
        const auto sidecar = own / (rec.filename().string() + ".chop.json");
        writeTextFile (sidecar, "{}");   // its review
        that (sc::ownSampleCutFolder (rec) == own);
        that (sc::cutFilesIn (own, rec).empty(), "the recording and its review aren't cut files");
        const auto first = sc::writeAll (in, an, rec, own, opt);
        that (first.error.empty(), first.error);
        that (first.sourceCopy == rec, "the recording is already there");
        same (filesIn (own, "Recording*.wav").size(), (size_t) 1, "the recording, untouched");
        that (isFile (own / "Rec 7 Multi.wav"), "the zone file named by the folder");
        same (filesIn (own / "Cut Notes", "*.wav").size(), first.noteFiles.size());
        that (! sc::cutFilesIn (own, rec).empty());
        that (! sc::writeAll (in, an, rec, own, opt).error.empty(), "a second write is refused without replacing");
        const auto cut = sc::cutFilesIn (own, rec).size();
        that (sc::trashCutFiles (own, rec, false));   // (deleted here: the tests leave nothing in the Trash)
        that (sc::cutFilesIn (own, rec).empty());
        that (isFile (rec) && isFile (sidecar), "the recording and its review stay");
        const auto again = sc::writeAll (in, an, rec, own, opt);
        that (again.error.empty(), again.error);
        same (sc::cutFilesIn (own, rec).size(), cut);
        that (bytes (rec) == before, "the recording untouched");
    }

    section ("0.55.0: a recording's folder \"Chop <Mode> Notes N\"; its files named by the folder");
    {
        that (sc::nextRecordingFolder (dir, "Bass") == dir / "Chop Bass Notes 1");
        std::string m;
        that (sc::isRecordingFolder (dir / "Chop Bass Notes 12", &m) && m == "Bass");
        that (! sc::isRecordingFolder (dir / "Chop Piano Notes 1") && ! sc::isRecordingFolder (dir / "Chop Bass Notes")
              && ! sc::isRecordingFolder (dir / "Chop Bass Notes x") && ! sc::isRecordingFolder (dir / "Chop 3"));
        const auto own = sc::nextRecordingFolder (dir, "Bass");
        fs::create_directories (own);
        that (sc::nextRecordingFolder (dir, "Bass") == dir / "Chop Bass Notes 2", "the next free number");
        that (sc::nextRecordingFolder (dir, "General") == dir / "Chop General Notes 1", "numbered per mode");
        const auto rec = own / "Chop Bass Notes 1 Original.wav";
        fs::copy_file (src, rec, fs::copy_options::overwrite_existing);
        that (sc::ownSampleCutFolder (rec) == own);
        auto o = opt;
        o.mode = "Bass";
        const auto rr = sc::writeAll (in, an, rec, own, o);
        that (rr.error.empty(), rr.error);
        that (rr.sourceCopy == rec, "the take is already there, never renamed");
        that (rr.zoneWav == own / "Chop Bass Notes 1 Multi.wav" && isFile (own / "Chop Bass Notes 1 Multi.json"));
        that (sc::isZoneFile (rr.zoneWav) && ! sc::isZoneFile (rec), "the zone file opens as one; the take as a recording");
        that (contains (rr.noteFiles, "Chop Bass 1 E1 long 1.wav"), join (rr.noteFiles, ", "));
        that (isFile (own / "log.txt"));
    }

    section ("0.55.0: a dragged file: \"<name> Notes\", the file under its own name, cut notes \"<first word> <Mode> ...\"");
    {
        const auto dragged = dir / "Foo Bar.wav";
        fs::copy_file (src, dragged, fs::copy_options::overwrite_existing);
        that (sc::ownSampleCutFolder (dragged).empty(), "loose in a folder: none of its own");
        const auto f = sc::nextNotesFolder (dir, dragged);
        that (f == dir / "Foo Bar Notes");
        auto o = opt;
        o.mode = "Chords";
        const auto rr = sc::writeAll (in, an, dragged, f, o);
        that (rr.error.empty(), rr.error);
        that (rr.sourceCopy == f / "Foo Bar.wav", "the original under its own name");
        that (rr.zoneWav == f / "Foo Bar Multi.wav" && isFile (f / "Foo Bar Multi.json"));
        that (sc::isZoneFile (rr.zoneWav) && ! sc::isZoneFile (rr.sourceCopy));
        that (contains (rr.noteFiles, "Foo Chords E1 long 1.wav"), join (rr.noteFiles, ", "));
        that (isFile (f / "Cut Notes" / "Foo Chords E1 long 1.wav"));
        that (sc::nextNotesFolder (dir, dragged) == dir / "Foo Bar Notes 2", "nothing overwritten");
        that (sc::ownSampleCutFolder (rr.sourceCopy) == f, "the copy, opened again, writes beside itself");
        that (sc::isNotesFolderOf (dir / "Foo Bar Notes 3", dragged) && ! sc::isNotesFolderOf (dir / "Foo Notes", dragged));
        that (sc::cutFilesIn (f, rr.sourceCopy).size() == 4, "the cut files: Multi.wav / .json, log.txt, Cut Notes");
        const auto wn = sc::writeNamesFor (dir / "Chop 4", dragged, "Bass");
        that (wn.top == "Rec 4" && wn.notes == "Rec 4", "an older \"Chop N\" keeps \"Rec N\"");
    }

    section ("No end clicks in clean notes; a click near the end is found and cut off");
    {
        for (const auto& n : an.notes)
            same (n.endClick, -1, "clean note at " + fixed (n.onset / in.rate, 2) + " s");
        auto clicky = sctest::silence (2.5);
        sctest::render (clicky, { 0.5, 1.2, 28 });
        const int at = (int) (1.6 * clicky.rate);   // 1.1 s into the note, a 0.2 ms finger click
        for (int i = 0; i < 10; ++i)
            for (auto& c : clicky.channels)
                c[(size_t) (at + i)] += (i % 2 == 0 ? 0.25f : -0.25f);
        const auto clickSrc = dir / "Clicky Samples.wav";
        sctest::writeTestWav (clicky, clickSrc);
        sc::Audio ci;
        that (sc::loadAudio (clickSrc, ci, error));
        const auto ca = sc::analyse (ci);
        same ((int) ca.notes.size(), 1);
        if (ca.notes.size() == 1)
        {
            const auto& n = ca.notes[0];
            that (n.endClick > at - (int) (0.004 * ci.rate) && n.endClick <= at, "click found at " + std::to_string (n.endClick - at));
            const auto out = dir / "Clicky Cut Notes";
            const auto cr = sc::writeAll (ci, ca, clickSrc, out, opt);
            that (cr.error.empty(), cr.error);
            sc::Audio b;
            that (readWav (out / "Cut Notes" / "Clicky E1 long 1.wav", b));
            const int from = n.onset - 192;
            same (b.frames(), n.endClick - from, "the cut ends before the click");
            that (b.numChannels() > 0 && magnitude (b.channels[0], b.frames() - 96, 96) < 0.05f, "and fades out to it");
        }
    }

    section ("File names keep sharps (\"A#1\"), only / and : are replaced");
    {
        same (sc::safeFileName (std::string ("PBass Fingers A#1 short plain 1.wav")), std::string ("PBass Fingers A#1 short plain 1.wav"));
        same (sc::safeFileName (std::string ("a/b:c")), std::string ("a-b-c"));
        auto sharp = sctest::silence (2.0);
        sctest::render (sharp, { 0.5, 0.3, 37 });   // C#2
        const auto sharpSrc = dir / "Sharp Samples.wav";
        sctest::writeTestWav (sharp, sharpSrc);
        sc::Audio si;
        that (sc::loadAudio (sharpSrc, si, error));
        const auto sr = sc::writeAll (si, sc::analyse (si), sharpSrc, sc::nextSampleCutFolder (dir), opt);
        that (sr.error.empty(), sr.error);
        that (isFile (sr.folder / "Cut Notes" / (sc::recNameFor (sr.folder) + " C#2 short 1.wav")), "C#2 keeps its #");
    }

    section ("The source is untouched");
    that (bytes (src) == before);
});

// --- the review ---
check::Group reviewTests ("Review edits and the sidecar", []
{
    std::vector<sctest::Tone> tones;
    std::vector<sctest::Expect> expects;
    const auto audio = sctest::testRecording (tones, expects);
    const auto an = sc::analyse (audio);
    const double rate = audio.rate;
    const auto dir = outputDir / "review";
    fresh (dir);
    const auto src = dir / "Review Samples.wav";
    writeTextFile (src, "stands in for the recording");   // only the sidecar's name and place matter here

    section ("Relabel, exclude, long/short; an unclear note included = its guess, untuned");
    sc::Review r;
    r.setLabel (an.notes[0].onset, rate, sc::Label::vibrato);
    r.setExcluded (an.notes[1].onset + 100, rate, true);   // matched within 10 ms
    r.setLong (an.notes[2].onset, rate, true);
    r.setExcluded (an.notes[6].onset, rate, false);        // the unclear clang
    r.held = sc::HeldChoice::longPlainOnly;
    const auto edited = r.apply (an);
    that (edited.notes[0].label == sc::Label::vibrato);
    that (edited.notes[1].excluded && edited.notes[1].reason.empty());
    that (edited.notes[2].isLong);
    const auto& clang = edited.notes[6];
    that (an.notes[6].guessRoot >= 0, "the clang has a guess");
    that (! clang.excluded && clang.root == an.notes[6].guessRoot && clang.cents == 0.0f && clang.label == sc::Label::plain);
    that (an.notes[0].label == sc::Label::plain, "the original is unchanged");
    same (r.count(), 4);

    section ("Saved next to the source and loaded back");
    std::string error;
    that (r.save (src, audio.frames(), rate, error), error);
    that (isFile (sc::Review::sidecarFor (src)));
    same (sc::Review::sidecarFor (src).filename().string(), std::string ("Review Samples.wav.chop.json"));
    sc::Review back;
    that (back.load (src, audio.frames(), rate));
    that (back.held == sc::HeldChoice::longPlainOnly);
    const auto again = back.apply (an);
    for (size_t k = 0; k < an.notes.size(); ++k)
    {
        that (again.notes[k].label == edited.notes[k].label);
        that (again.notes[k].excluded == edited.notes[k].excluded);
        that (again.notes[k].isLong == edited.notes[k].isLong);
        same (again.notes[k].root, edited.notes[k].root);
    }

    section ("An edit set back to the analysis's value leaves no mark");
    {
        sc::Review t;
        t.setExcluded (an.notes[3].onset, rate, true);
        t.setExcluded (an.notes[3].onset, rate, false);
        t.tidy (an.notes[3], rate);
        same (t.count(), 0);
        t.setLabel (an.notes[3].onset, rate, sc::Label::plain);   // note 4 is a vibrato: a real edit
        t.tidy (an.notes[3], rate);
        same (t.count(), 1);
    }

    section ("A sidecar of another version of the recording is ignored; reset drops an edit");
    sc::Review other;
    that (! other.load (src, audio.frames() + 1, rate));
    same (other.count(), 0);
    back.resetNote (an.notes[0].onset, rate);
    that (back.apply (an).notes[0].label == sc::Label::plain);
    same (back.count(), 3);
});

// --- the Bass keyboard ---
check::Group bassKeyboardTests ("The keyboard on the Bass instrument", []
{
    std::vector<sctest::Tone> tones;
    std::vector<sctest::Expect> expects;
    const auto audio = sctest::testRecording (tones, expects);
    const auto an = sc::analyse (audio);
    auto zs = std::make_shared<const sc::ZoneSet> (sc::renderZones (audio, an, sc::HeldChoice::vibratoElseLongPlain));
    const double rate = zs->rate;
    sc::BassKeyboard keys;
    keys.prepare (rate);
    keys.setSample (sampleplay::bassSampleOf (zs, sc::HeldChoice::vibratoElseLongPlain));
    auto run = [&] (std::vector<sampleplay::NoteEvent> events, double seconds)
    {
        std::vector<float> l ((size_t) (seconds * rate), 0.0f), r (l.size(), 0.0f);
        float* out[] { l.data(), r.data() };
        int done = 0;   // the events in one block each, as they come
        for (auto e : events)
        {
            const int at = e.offset;
            keys.render (out, 2, at - done, nullptr, 0);
            for (auto& p : out)
                p += at - done;
            e.offset = 0;
            keys.render (out, 2, 0, &e, 1);
            done = at;
        }
        keys.render (out, 2, (int) l.size() - done, nullptr, 0);
        return l;
    };
    auto on = [&] (int key, double at) { sampleplay::NoteEvent e; e.offset = (int) (at * rate); e.key = key; return e; };
    auto off = [&] (int key, double at) { auto e = on (key, at); e.type = sampleplay::NoteEvent::off; return e; };
    auto level = [&] (const std::vector<float>& m, double from, double to)
    {
        float p = 0.0f;
        for (int i = (int) (from * rate); i < std::min ((int) m.size(), (int) (to * rate)); ++i)
            p = std::max (p, std::abs (m[(size_t) i]));
        return p;
    };

    section ("Long: E2 plays the held E1 take until the key is let go, then releases");
    keys.kind = 0;
    {
        const auto m = run ({ on (40, 0.0) }, 0.3);
        that (keys.playingZone() >= 0 && zs->roots[(size_t) keys.playingZone()] == 28, "the E1 take");
        that (zs->tags[(size_t) keys.playingZone()] == 1, "a held one");
        that (level (m, 0.1, 0.3) > 0.01f, "sounding while held");
        const auto rel = run ({ off (40, 0.0) }, 0.3);
        that (level (rel, 0.0, 0.005) > 0.0f, "still sounding just after the key");
        same (level (rel, 0.12, 0.3), 0.0f, "released (60 ms to -60 dB, then off)");
        same (keys.playingZone(), -1);
    }

    section ("Short: a short take; a new key restarts the note (mono)");
    keys.kind = 1;
    {
        run ({ on (40, 0.0) }, 0.05);
        that (keys.playingZone() >= 0 && zs->kinds[(size_t) keys.playingZone()] == 1, "a short take");
        run ({ on (50, 0.0) }, 0.05);
        const int z = keys.playingZone();
        that (z >= 0 && zs->roots[(size_t) z] == 38, "D3 (key) -> D2: the D2 short take");
        run ({ off (40, 0.0) }, 0.05);
        same (keys.playingZone(), z, "letting go of the old key doesn't stop the new note");
        run ({ off (50, 0.0) }, 0.3);
    }

    section ("A special kind is asked for as a Groove note would: Fall plays the fall take");
    keys.kind = 3;
    {
        run ({ on (52, 0.0) }, 0.05);
        const int z = keys.playingZone();
        that (z >= 0 && zs->kinds[(size_t) z] == 3 && zs->roots[(size_t) z] == 48, "the C3 fall");
        run ({ off (52, 0.0) }, 0.3);
    }

    section ("Loop (0.32.0): with Loop a held E1 sounds past its take until let go; without, it ends with the take");
    {
        sc::BassKeyboard looped;
        looped.prepare (rate);
        looped.setSample (sampleplay::bassSampleOf (zs, sc::HeldChoice::vibratoElseLongPlain, true));
        auto held = [&] (bool loopOn)
        {
            looped.loop = loopOn;
            std::vector<float> l ((size_t) (4.0 * rate), 0.0f), r (l.size(), 0.0f);
            float* out[] { l.data(), r.data() };
            auto e = on (40, 0.0);
            looped.render (out, 2, 0, &e, 1);
            looped.render (out, 2, (int) l.size(), nullptr, 0);
            auto e2 = off (40, 0.0);
            std::vector<float> t (4800, 0.0f), t2 (4800, 0.0f);
            float* o2[] { t.data(), t2.data() };
            looped.render (o2, 2, 0, &e2, 1);
            looped.render (o2, 2, 4800, nullptr, 0);
            return l;
        };
        const auto single = held (false), loopy = held (true);
        that (level (single, 3.0, 4.0) < 1.0e-4f, "single: silent after the take");
        that (level (loopy, 3.0, 4.0) > 0.01f, "loop: still sounding at 3-4 s");
    }

    section ("The pitch wheel (0.33.0): up a whole tone at full; centred = as before");
    keys.kind = 0;
    {
        auto bendAt = [&] (double at, float v) { auto e = on (-1, at); e.type = sampleplay::NoteEvent::bend; e.velocity = v; return e; };
        const auto bent = run ({ on (40, 0.0), bendAt (0.45, 1.0f) }, 0.9);
        run ({ bendAt (0.0, 0.0f), off (40, 0.0) }, 0.3);
        const double before = sc::pitch::medianNote (bent.data(), (int) (0.1 * rate), (int) (0.42 * rate), rate, 25.0, 200.0);
        const double after = sc::pitch::medianNote (bent.data(), (int) (0.5 * rate), (int) (0.85 * rate), rate, 25.0, 200.0);
        near (before, 28.0, 0.15, "E1 before");
        near (after, 30.0, 0.15, "F#1 with the wheel up");
        const auto plain = run ({ on (55, 0.0) }, 0.5);
        run ({ off (55, 0.0) }, 0.3);
        const auto centred = run ({ bendAt (0.0, 0.0f), on (55, 0.0) }, 0.5);
        run ({ off (55, 0.0) }, 0.3);
        that (plain == centred, "centred: bit for bit");
    }

    section ("Aftertouch (0.30.0): the played vibrato, as General's; none without pressure");
    keys.kind = 0;
    {
        auto press = [&] (double at, float v) { auto e = on (-1, at); e.type = sampleplay::NoteEvent::pressure; e.velocity = v; return e; };
        const auto without = run ({ on (55, 0.0) }, 0.6);
        run ({ off (55, 0.0) }, 0.3);
        const auto zero = run ({ on (55, 0.0), press (0.1, 0.0f), press (0.2, 0.0f) }, 0.6);
        run ({ off (55, 0.0) }, 0.3);
        const auto withG = run ({ on (55, 0.0), press (0.1, 0.8f) }, 0.6);
        that (keys.pressureNow() > 0.79f, "the pressure shown");
        {
            sampleplay::GeneralInstrument::KeyView v[4];
            same (keys.keyViews (v, 4), 1, "the aftertouch display sees the bass note (0.31.0)");
            that (v[0].key == 55 && v[0].held && v[0].pressure > 0.79f && v[0].vibratoCents > 30.0f, "its key, pressure and vibrato");
        }
        run ({ press (0.0, 0.0f), off (55, 0.0) }, 0.5);
        const auto after = run ({ on (55, 0.0) }, 0.6);
        run ({ off (55, 0.0) }, 0.3);
        const auto with = run ({ on (40, 0.0), press (0.1, 0.8f) }, 0.6);
        run ({ press (0.0, 0.0f), off (40, 0.0) }, 0.5);
        auto maxDiff = [&] (const std::vector<float>& a, const std::vector<float>& b, double from, double to)
        {
            float d = 0.0f;
            for (int i = (int) (from * rate); i < (int) (to * rate); ++i)
                d = std::max (d, std::abs (a[(size_t) i] - b[(size_t) i]));
            return d;
        };
        same (maxDiff (zero, without, 0.0, 0.6), 0.0f, "pressure 0: bit for bit the bass as before");
        same (maxDiff (withG, without, 0.0, 0.1), 0.0f, "unchanged before the pressure");
        that (maxDiff (withG, without, 0.3, 0.6) > 0.01f, "the pitch swings after it");
        that (level (withG, 0.4, 0.6) > 0.01f, "still sounding");
        same (maxDiff (after, without, 0.0, 0.6), 0.0f, "the next note starts from its own pitch again");
        std::vector<double> ups;   // the vibrato's period from the upward zero crossings (E1 take on E2)
        for (int i = (int) (0.25 * rate); i < (int) (0.6 * rate); ++i)
            if (with[(size_t) i - 1] < 0.0f && with[(size_t) i] >= 0.0f)
                ups.push_back ((double) i / rate);
        double lo = 1.0e9, hi = 0.0;
        for (size_t i = 1; i < ups.size(); ++i)
        {
            const double f = 1.0 / (ups[i] - ups[i - 1]);
            if (f > 40.0 && f < 200.0) { lo = std::min (lo, f); hi = std::max (hi, f); }
        }
        const double cents = 1200.0 * std::log2 (hi / lo);
        check::note ("bass vibrato at 80 %: " + fixed (cents, 0) + " c peak to peak");
        that (cents > 100.0 && cents < 220.0, "about +-75 c (" + fixed (cents, 0) + " c peak to peak)");
    }
});

// --- 2.2.0: the processed takes on the recording's timeline (what the window draws and the preview plays) ---
check::Group takeTimelineTests ("The takes on the timeline: shown and previewed, never the recording", []
{
    std::vector<sctest::Tone> tones;
    std::vector<sctest::Expect> expects;
    const auto audio = sctest::testRecording (tones, expects);
    auto an = sc::analyse (audio);
    int leftOut = -1;   // leave one clear note out, as the review does
    for (size_t k = 0; k < an.notes.size() && leftOut < 0; ++k)
        if (! an.notes[k].excluded && an.notes[k].root >= 0)
        {
            an.notes[k].excluded = true;
            leftOut = (int) k;
        }
    const auto takes = sc::renderTakes (audio, an);
    const auto t = sc::layOutTakes (takes, an, audio);

    section ("Every take, sample for sample, where its note is");
    same (t->audio->frames(), audio.frames(), "the recording's length");
    same (t->audio->numChannels(), audio.numChannels(), "its channels");
    same ((int) t->places.size(), takes.zones(), "a place per take");
    int exact = 0;
    for (int z = 0; z < takes.zones(); ++z)
    {
        const auto& n = an.notes[(size_t) takes.noteIndex[(size_t) z]];
        const auto* p = t->of (n);
        if (p == nullptr)
            continue;
        bool equal = p->length == takes.zoneEnd (z) - takes.slices[(size_t) z];
        for (size_t c = 0; c < takes.channels.size() && equal; ++c)
            for (int i = 0; i < p->length && equal; ++i)
            {
                // a later take may start over a lengthened one's last frames
                const auto* next = p + 1 < t->places.data() + t->places.size() ? p + 1 : nullptr;
                if (next != nullptr && p->from + i >= next->from)
                    break;
                equal = t->audio->channels[c][(size_t) (p->from + i)] == takes.channels[c][(size_t) (takes.slices[(size_t) z] + i)];
            }
        exact += equal ? 1 : 0;
        that (std::abs (p->from - (n.attack - (int) std::lround (0.002 * audio.rate))) <= 1 || n.attack < 96, "starts 2 ms before its attack");
    }
    same (exact, takes.zones(), "every take copied exactly");

    section ("A left-out note: no take, silence where it was");
    that (leftOut >= 0 && t->of (an.notes[(size_t) leftOut]) == nullptr, "no place");
    float most = 0.0f;
    const auto& lo = an.notes[(size_t) leftOut];
    for (const auto& c : t->audio->channels)
        for (int i = lo.attack; i < lo.end; ++i)
        {
            bool inOther = false;
            for (const auto& p : t->places)
                inOther = inOther || (i >= p.from && i < p.end());
            if (! inOther)
                most = std::max (most, std::abs (c[(size_t) i]));
        }
    same (most, 0.0f, "nothing of the recording");

    section ("Nothing of the recording between the takes");
    float between = 0.0f;
    for (const auto& c : t->audio->channels)
        for (int i = 0; i < t->audio->frames(); ++i)
        {
            bool in = false;
            for (const auto& p : t->places)
                in = in || (i >= p.from && i < p.end());
            if (! in)
                between = std::max (between, std::abs (c[(size_t) i]));
        }
    same (between, 0.0f, "silence");

    section ("The preview plays a take as it is (at the recording's rate)");
    sampleplay::RegionPlayer preview;
    preview.prepare (audio.rate);
    preview.setRecording (sampleplay::recordingOf (t->audio));
    const auto& p = t->places[1];
    preview.play (p.from, p.end());
    std::vector<float> l ((size_t) p.length + 512, 0.0f), r ((size_t) p.length + 512, 0.0f);
    float* outs[] { l.data(), r.data() };
    preview.render (outs, 2, 256);   // takes the recording over
    std::fill (l.begin(), l.end(), 0.0f);
    std::fill (r.begin(), r.end(), 0.0f);
    preview.play (p.from, p.end());
    preview.render (outs, 2, (int) l.size());
    double diff = 0.0;
    const int mid0 = (int) (0.01 * audio.rate), mid1 = p.length - (int) (0.01 * audio.rate);
    for (int i = mid0; i < mid1; ++i)
        diff = std::max (diff, (double) std::abs (l[(size_t) i] - t->audio->channels[0][(size_t) (p.from + i)]));
    check::note ("largest difference inside the take: " + std::to_string (diff));
    that (diff < 1.0e-4, "the take's own samples");
});

// --- 2.6.0: each instrument's own Reverb amount (the owner's defaults) ---
namespace
{
    struct TestEngineHost final : sc::Engine::Host
    {
        std::map<int, float> values;
        TestEngineHost() { for (int p = 0; p < sc::params::count; ++p) values[p] = sc::params::info ((sc::params::Id) p).def; }
        float param (sc::params::Id p) const override { return values.at ((int) p); }
        void setParam (sc::params::Id p, float v) override { values[(int) p] = v; }
        void post (std::function<void()>) override {}
        bool onMessageThread() const override { return true; }
    };
}

check::Group reverbDefaultsTests ("The Reverb knob: each instrument's own amount, the owner's defaults", []
{
    using E = sc::Engine;
    TestEngineHost host;
    auto reverb = [&] { return host.param (sc::params::fxReverb); };
    auto choose = [&] (E::Choice c) { host.setParam (sc::params::instrument, (float) c); };
    {
        E engine (host);
        section ("A fresh start: General's default (mild)");
        engine.followInstrument();
        check::near (reverb(), 0.08f, 1e-6f, "General");
        section ("Each instrument's default when chosen: Bass none, Chords mild, Drums very light");
        choose (E::bassInstrument); engine.followInstrument(); check::near (reverb(), 0.0f, 1e-6f, "Bass");
        choose (E::chordInstrument); engine.followInstrument(); check::near (reverb(), 0.15f, 1e-6f, "Chords");
        choose (E::drumInstrument); engine.followInstrument(); check::near (reverb(), 0.10f, 1e-6f, "Drums");
        section ("A change stays with its instrument");
        choose (E::bassInstrument); engine.followInstrument();
        host.setParam (sc::params::fxReverb, 0.5f); engine.followInstrument();
        choose (E::generalInstrument); engine.followInstrument(); check::near (reverb(), 0.08f, 1e-6f, "General untouched");
        choose (E::bassInstrument); engine.followInstrument(); check::near (reverb(), 0.5f, 1e-6f, "Bass kept its 50 %");
        section ("The song saves all four, and reopens with them");
        const auto st = engine.state();
        that (st.count ("reverbByInstrument") == 1, "saved: " + (st.count ("reverbByInstrument") ? st.at ("reverbByInstrument") : std::string()));
        TestEngineHost host2;
        E other (host2);
        other.restore (st);
        other.followInstrument();
        check::near (host2.param (sc::params::fxReverb), 0.5f, 1e-6f, "Bass's 50 % back");
        host2.setParam (sc::params::instrument, (float) E::generalInstrument);
        other.followInstrument();
        check::near (host2.param (sc::params::fxReverb), 0.08f, 1e-6f, "General's");
        section ("An old song without a reverb: none");
        TestEngineHost host3;
        E old (host3);
        old.followInstrument();   // a fresh start first (the host restores a little later)
        old.restore ({ { "instrument", "0" } });
        old.followInstrument();
        check::near (host3.param (sc::params::fxReverb), 0.0f, 1e-6f, "as it was saved");
        section ("Clear: the defaults again");
        engine.clearDocument();
        check::near (reverb(), 0.0f, 1e-6f, "Bass: none");
        choose (E::generalInstrument); engine.followInstrument(); check::near (reverb(), 0.08f, 1e-6f, "General: mild");
    }
});

// --- 2.13.1 (the owner: after another preset, a key played the new preset AND the old one) ---
check::Group switchDocumentTests ("Another recording: the keys play only the new one", []
{
    using E = sc::Engine;
    std::vector<sctest::Tone> tones;
    std::vector<sctest::Expect> expects;
    auto audio = std::make_shared<const sc::Audio> (sctest::testRecording (tones, expects));
    const auto an = sc::analyse (*audio);
    auto onlyFirst = an;   // "another recording": the same audio, only its first note kept
    for (size_t i = 1; i < onlyFirst.notes.size(); ++i)
        onlyFirst.notes[i].excluded = true;
    const double rate = 48000.0;
    constexpr int block = 256;
    auto wait = [] (E& e) { for (int i = 0; i < 3000 && ! e.takesReady(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (5)); };
    auto render = [&] (E& e, std::vector<E::Midi> at0, int blocks)
    {
        std::vector<float> l (block), r (block), all;
        float* out[2] { l.data(), r.data() };
        for (int b = 0; b < blocks; ++b)
        {
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            e.process (out, 2, block, b == 0 ? at0.data() : nullptr, b == 0 ? (int) at0.size() : 0);
            all.insert (all.end(), l.begin(), l.end());
        }
        return all;
    };
    auto on = [] (int key) { E::Midi m; m.bytes[0] = 0x90; m.bytes[1] = (unsigned char) key; m.bytes[2] = 100; m.size = 3; return m; };
    auto off = [] (int key) { E::Midi m; m.bytes[0] = 0x80; m.bytes[1] = (unsigned char) key; m.size = 3; return m; };
    for (int from = 0; from < 4; ++from)
        for (int to = 0; to < 4; ++to)
        {
            if (from == E::chordInstrument || to == E::chordInstrument)
                continue;   // no chord takes in the generated recording
            section (std::string ("from ") + std::to_string (from) + " to " + std::to_string (to));
            TestEngineHost host;
            host.setParam (sc::params::instrument, (float) from);
            E engine (host);
            engine.prepare (rate, block);
            engine.rebuild (audio, sc::Engine::labelledFor ((E::Choice) from, *audio, an), sc::HeldChoice::vibratoElseLongPlain);
            wait (engine);
            render (engine, { on (52) }, 40);   // a key held, then let go
            render (engine, { off (52) }, 4);
            host.setParam (sc::params::instrument, (float) to);
            engine.rebuild (audio, sc::Engine::labelledFor ((E::Choice) to, *audio, onlyFirst), sc::HeldChoice::vibratoElseLongPlain);
            wait (engine);
            render (engine, {}, 400);   // the old notes' tails gone (8 s at most... 2 s here, released)
            const auto heard = render (engine, { on (64) }, 60);
            TestEngineHost refHost;
            refHost.setParam (sc::params::instrument, (float) to);
            E ref (refHost);
            ref.prepare (rate, block);
            ref.rebuild (audio, sc::Engine::labelledFor ((E::Choice) to, *audio, onlyFirst), sc::HeldChoice::vibratoElseLongPlain);
            wait (ref);
            render (ref, {}, 444);
            const auto want = render (ref, { on (64) }, 60);
            double diff = 0.0, peak = 0.0;
            for (size_t i = 0; i < want.size(); ++i)
            {
                diff = std::max (diff, (double) std::abs (heard[i] - want[i]));
                peak = std::max (peak, (double) std::abs (want[i]));
            }
            check::note ("largest difference " + std::to_string (diff) + " (peak " + std::to_string (peak) + ")");
            that (peak > 0.01, "the key sounds");
            that (diff < 1.0e-3 * std::max (peak, 0.01), "only the new recording's take");
        }
});

// --- 2.19.0 (the owner: "Chop needs to recognize sustain pedal midi signals and work accordingly") ---
check::Group sustainPedalTests ("The sustain pedal: keys let go keep sounding until it lifts", []
{
    using E = sc::Engine;
    std::vector<sctest::Tone> tones;
    std::vector<sctest::Expect> expects;
    auto audio = std::make_shared<const sc::Audio> (sctest::testRecording (tones, expects));
    const auto an = sc::analyse (*audio);
    const double rate = 48000.0;
    constexpr int block = 256;
    auto wait = [] (E& e) { for (int i = 0; i < 3000 && ! e.takesReady(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (5)); };
    auto render = [&] (E& e, std::vector<E::Midi> at0, double seconds)
    {
        std::vector<float> l (block), r (block), all;
        float* out[2] { l.data(), r.data() };
        for (int b = 0; b < (int) (seconds * rate / block); ++b)
        {
            e.process (out, 2, block, b == 0 ? at0.data() : nullptr, b == 0 ? (int) at0.size() : 0);
            all.insert (all.end(), l.begin(), l.end());
        }
        return all;
    };
    auto loudestFrom = [&] (const std::vector<float>& x, double from)
    {
        float lv = 0.0f;
        for (size_t i = (size_t) (from * rate); i < x.size(); ++i)
            lv = std::max (lv, std::abs (x[i]));
        return lv;
    };
    auto msg = [] (int status, int a, int b) { E::Midi m; m.bytes[0] = (unsigned char) status; m.bytes[1] = (unsigned char) a; m.bytes[2] = (unsigned char) b; m.size = 3; return m; };
    auto on = [&] (int k) { return msg (0x90, k, 100); };
    auto off = [&] (int k) { return msg (0x80, k, 0); };
    auto pedal = [&] (bool down, int ch = 0) { return msg (0xB0 | ch, 64, down ? 127 : 0); };
    for (int inst : { (int) E::generalInstrument, (int) E::bassInstrument })
    {
        const std::string name = inst == E::generalInstrument ? "General" : "Bass";
        TestEngineHost host;
        host.setParam (sc::params::instrument, (float) inst);
        host.setParam (sc::params::loop, 1.0f);   // a held key sounds for as long as it is held
        E engine (host);
        engine.prepare (rate, block);
        engine.rebuild (audio, E::labelledFor ((E::Choice) inst, *audio, an), sc::HeldChoice::vibratoElseLongPlain);
        wait (engine);
        render (engine, {}, 0.1);
        section (name + ": without the pedal, a key let go is released");
        render (engine, { on (40) }, 0.5);
        that (loudestFrom (render (engine, { off (40) }, 1.0), 0.8) < 1.0e-4f, "silent");
        section (name + ": with the pedal down, it keeps sounding; lifting it releases it");
        render (engine, { pedal (true), on (40) }, 0.5);
        that (loudestFrom (render (engine, { off (40) }, 1.5), 1.2) > 0.01f, "still sounding 1.2 s after the key-up");
        that (loudestFrom (render (engine, { pedal (false) }, 1.0), 0.8) < 1.0e-4f, "silent once the pedal lifts");
        section (name + ": pressed before the pedal, let go after: held too; the pedal on another channel counts");
        render (engine, { on (40) }, 0.3);
        render (engine, { pedal (true, 3) }, 0.1);
        that (loudestFrom (render (engine, { off (40) }, 1.0), 0.8) > 0.01f, "held");
        that (loudestFrom (render (engine, { pedal (false, 3) }, 1.0), 0.8) < 1.0e-4f, "released");
        section (name + ": a key struck again while the pedal holds it, then the pedal lifted: nothing left sounding");
        render (engine, { pedal (true), on (40) }, 0.3);
        render (engine, { off (40) }, 0.3);
        render (engine, { on (40) }, 0.3);
        render (engine, { off (40), on (43) }, 0.3);
        render (engine, { off (43) }, 0.3);
        that (loudestFrom (render (engine, { pedal (false) }, 1.0), 0.8) < 1.0e-4f, "silent");
        section (name + ": a key still held when the pedal lifts keeps sounding");
        render (engine, { pedal (true), on (40) }, 0.3);
        that (loudestFrom (render (engine, { pedal (false) }, 1.0), 0.8) > 0.01f, "held by the finger");
        that (loudestFrom (render (engine, { off (40) }, 1.0), 0.8) < 1.0e-4f, "then released");
    }
});

// 2.16.0: generated samples - where (a key never more than 5 semitones from a take; one 5 below the lowest, one above
// the highest), how (the pitch exact, the length kept), and in the files as if recorded
check::Group generatedTests ("Generated samples: the fewest, at the right pitch, written as recorded", []
{
    namespace G = sc::generate;
    section ("Where: E1, B2, D#4 (Specta's long takes) -> B0, D2, G3, G#4");
    {
        sc::Analysis a;
        a.rate = 48000.0;
        for (int root : { 28, 47, 63 })
        {
            sc::Note n;
            n.root = root;
            n.label = sc::Label::plain;
            n.isLong = true;
            n.tunedNote = root;
            a.notes.push_back (n);
        }
        const auto p = G::plan (a);
        std::vector<int> keys;
        for (const auto& t : p)
            keys.push_back (a.notes[t.source].root + t.shift);
        that (keys == std::vector<int> { 23, 38, 55, 68 }, "the four keys");
        that (p.size() == 4 && a.notes[p[1].source].root == 47 && p[1].shift == -9, "D2 from the nearer B2 (-9), not E1 (+10)");
        for (int key = 18; key <= 73; ++key)
        {
            int nearest = 1000;
            for (int r : { 28, 47, 63, 23, 38, 55, 68 })
                nearest = std::min (nearest, std::abs (key - r));
            if (nearest > G::reach)
                that (false, "key " + std::to_string (key) + " is " + std::to_string (nearest) + " from every take");
        }
        auto close = a;
        close.notes[1].root = 36;   // E1, C2, D#4: E1-C2 is 8 apart (none needed), C2-D#4 27 apart (two)
        std::vector<int> k2;
        for (const auto& t : G::plan (close))
            k2.push_back (close.notes[t.source].root + t.shift);
        that (k2 == std::vector<int> { 23, 45, 54, 68 }, "two, evenly, in a wider gap");
        auto made = a;
        made.notes[0].generatedShift = 5;
        that (G::plan (made).empty(), "a document holding generated takes (a preset) makes none more");
        auto shorts = a;
        for (auto& n : shorts.notes) n.isLong = false;
        shorts.notes.push_back (a.notes[0]);   // one long E1 among shorts: each kind on its own
        same ((int) G::plan (shorts).size(), 4 + 2, "shorts: the four; the lone long E1: one below, one above");
    }
    section ("How: a shifted tone at the exact new pitch, as long as before");
    {
        const double rate = 48000.0;
        sc::Channels in (1, std::vector<float> ((size_t) rate));
        for (size_t i = 0; i < in[0].size(); ++i)   // a 220 Hz tone with a few harmonics
            in[0][i] = (float) (0.3 * std::sin (2 * M_PI * 220.0 * i / rate) + 0.1 * std::sin (2 * M_PI * 440.0 * i / rate)
                                + 0.05 * std::sin (2 * M_PI * 660.0 * i / rate));
        {
            sc::Audio a;
            a.rate = rate;
            a.channels = in;
            const auto an = sc::analyse (a);
            check::note ("the tone itself reads " + (an.notes.empty() ? std::string ("nothing") : fixed (an.notes[0].tunedNote, 3)));
        }
        for (int s : { 5, -5, 12 })
        {
            const auto out = G::shift (in, rate, s, 220.0);
            same (out[0].size(), in[0].size(), "the same length");
            sc::Audio a;
            a.rate = rate;
            a.channels = out;
            const auto an = sc::analyse (a);
            const double want = 57.0 + s;   // A3 = 57 (the shifter lands within a few cents: measured and carried, below)
            that (! an.notes.empty() && std::abs (an.notes[0].tunedNote - want) < 0.10,
                  "shifted " + std::to_string (s) + ": " + (an.notes.empty() ? std::string ("nothing") : fixed (an.notes[0].tunedNote, 3)) + " (want " + fixed (want, 0) + ")");
        }
        same (G::shift (in, rate, 5, 220.0)[0][20000], G::shift (in, rate, 5, 220.0)[0][20000], "the same every time");
    }
    section ("In the files: Cut Notes \"... generated 1.wav\", notes.json, the zone file's \"generated\", log.txt");
    {
        std::vector<sctest::Tone> tones;
        std::vector<sctest::Expect> expects;
        auto audio = std::make_shared<const sc::Audio> (sctest::testRecording (tones, expects));
        const auto labelled = sc::Engine::labelledFor (sc::Engine::generalInstrument, *audio, sc::analyse (*audio));
        G::Cache cache;
        const auto r = G::extend (audio, labelled, cache);
        that (r.generatedCount > 0, std::to_string (r.generatedCount) + " generated");
        same (r.recordedFrames, audio->frames(), "the recording ends where it did");
        that (r.audio->frames() > audio->frames(), "their audio after it");
        for (int i = 0; i < audio->frames(); i += 997)
            if (r.audio->channels[0][(size_t) i] != audio->channels[0][(size_t) i])
            {
                that (false, "the recording's frames unchanged");
                break;
            }
        const auto dir = outputDir / "generated";
        fresh (dir);
        const auto src = dir / "Test Tones Samples.wav";
        std::vector<sctest::Tone> t2;
        std::vector<sctest::Expect> e2;
        sctest::writeTestWav (sctest::testRecording (t2, e2), src);
        const auto before = bytes (src);
        sc::WriteOptions opt;
        opt.appVersion = "test";
        opt.recordedFrames = r.recordedFrames;
        const auto w = sc::writeAll (*r.audio, r.analysis, src, dir / "Chop 1", opt);
        that (w.error.empty(), w.error);
        that (bytes (w.sourceCopy) == before, "the recording copied byte for byte (no generated audio in it)");
        int named = 0;
        for (const auto& f : w.noteFiles)
            named += has (f, " generated ");
        same (named, r.generatedCount, "a Cut Notes file each, \"generated\" in its name");
        const auto zoneJson = bytes (w.zoneJson);
        that (has (zoneJson, "\"generated\""), "the zone file marks them");
        sc::ZoneFile zf;
        std::string error;
        that (sc::readZoneFile (w.zoneJson, zf, error), error);
        same ((int) std::count_if (zf.zones.generated.begin(), zf.zones.generated.end(), [] (int g) { return g != 0; }), r.generatedCount,
              "each generated zone, read back");
        that (has (bytes (w.notesJson), "\"generatedFrom\""), "notes.json: what each was made from");
        that (has (bytes (w.log), "Generated: " + std::to_string (r.generatedCount)), "log.txt lists them");
        // the timeline the window draws: only the notes generation added (a preset's own generated notes are its notes)
        const auto zsAll = sc::renderTakes (*r.audio, r.analysis);
        same ((int) sc::layOutTakes (zsAll, r.analysis, *r.audio, r.recordedFrames, (int) labelled.notes.size())->generated.size(),
              r.generatedCount, "the added ones");
        same ((int) sc::layOutTakes (zsAll, r.analysis, *r.audio, r.recordedFrames, (int) r.analysis.notes.size())->generated.size(), 0,
              "a preset's (none added): none drawn twice");
        // played back (the takes, retuned by the tuning each carries): every generated take at its own key, within 2 cents
        const auto takes = sc::renderTakes (*r.audio, r.analysis);
        for (int z = 0; z < takes.zones(); ++z)
        {
            if (z >= (int) takes.generated.size() || takes.generated[(size_t) z] == 0)
                continue;
            sc::Audio one;
            one.rate = takes.rate;
            for (const auto& ch : takes.channels)
                one.channels.emplace_back (ch.begin() + takes.slices[(size_t) z], ch.begin() + takes.zoneEnd (z));
            const auto an = sc::analyse (one);
            const auto& n = r.analysis.notes[(size_t) takes.noteIndex[(size_t) z]];
            if (an.notes.empty() || an.notes[0].tunedNote <= 0.0 || sc::kindOf (n) != "long")
                continue;
            const double within = n.vibratoDepth > 15.0 ? 0.06 : 0.02;   // (a wobbling note reads a few cents either way)
            that (std::abs (an.notes[0].tunedNote - takes.roots[(size_t) z]) < within,
                  "the generated " + std::string (sc::noteName (takes.roots[(size_t) z]).text()) + " take plays at "
                      + fixed (an.notes[0].tunedNote, 3) + " (from " + std::string (sc::noteName (n.root - n.generatedShift).text()) + " "
                      + std::to_string (n.generatedShift) + ", its tuning " + fixed (n.tunedNote, 3) + ", vibrato " + fixed (n.vibratoDepth, 0) + " c)");
        }
    }
    section ("Drums: none");
    {
        TestEngineHost host;
        host.setParam (sc::params::instrument, (float) sc::Engine::drumInstrument);
        sc::Engine engine (host);
        std::vector<sctest::Tone> tones;
        std::vector<sctest::Expect> expects;
        auto audio = std::make_shared<const sc::Audio> (sctest::testRecording (tones, expects));
        const auto an = sc::analyse (*audio);
        same (engine.withGenerated (audio, an).generatedCount, 0);
    }
});

// 2.14.0: the window's own keys (the mini keyboard clicked, the computer's keys) play as MIDI does
check::Group windowKeyTests ("The window's keys: the same notes as MIDI", []
{
    using E = sc::Engine;
    std::vector<sctest::Tone> tones;
    std::vector<sctest::Expect> expects;
    auto audio = std::make_shared<const sc::Audio> (sctest::testRecording (tones, expects));
    const auto an = sc::analyse (*audio);
    const double rate = 48000.0;
    constexpr int block = 256;
    auto wait = [] (E& e) { for (int i = 0; i < 3000 && ! e.takesReady(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (5)); };
    auto render = [&] (E& e, std::vector<E::Midi> at0, int blocks)
    {
        std::vector<float> l (block), r (block), all;
        float* out[2] { l.data(), r.data() };
        for (int b = 0; b < blocks; ++b)
        {
            e.process (out, 2, block, b == 0 ? at0.data() : nullptr, b == 0 ? (int) at0.size() : 0);
            all.insert (all.end(), l.begin(), l.end());
        }
        return all;
    };
    for (int choice : { (int) E::generalInstrument, (int) E::bassInstrument, (int) E::drumInstrument })
    {
        section ("instrument " + std::to_string (choice));
        TestEngineHost hostA, hostB;
        hostA.setParam (sc::params::instrument, (float) choice);
        hostB.setParam (sc::params::instrument, (float) choice);
        E byMidi (hostA), byWindow (hostB);
        for (auto* e : { &byMidi, &byWindow })
        {
            e->prepare (rate, block);
            e->rebuild (audio, sc::Engine::labelledFor ((E::Choice) choice, *audio, an), sc::HeldChoice::vibratoElseLongPlain);
            wait (*e);
            render (*e, {}, 4);
        }
        E::Midi on; on.bytes[0] = 0x90; on.bytes[1] = 52; on.bytes[2] = 100; on.size = 3;
        E::Midi off; off.bytes[0] = 0x80; off.bytes[1] = 52; off.size = 3;
        auto a = render (byMidi, { on }, 40);
        byWindow.playKey (52, 100);
        auto b = render (byWindow, {}, 40);
        that (byWindow.keyDown (52), "the key shows as held");
        const auto a2 = render (byMidi, { off }, 40);
        byWindow.playKey (52, 0);
        const auto b2 = render (byWindow, {}, 40);
        that (! byWindow.keyDown (52), "let go");
        a.insert (a.end(), a2.begin(), a2.end());
        b.insert (b.end(), b2.begin(), b2.end());
        double diff = 0.0, peak = 0.0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            diff = std::max (diff, (double) std::abs (a[i] - b[i]));
            peak = std::max (peak, (double) std::abs (a[i]));
        }
        that (peak > 0.01, "it sounds");
        check::near (diff, 0.0, 1.0e-9, "sample for sample as the same MIDI note");
    }
    section ("the computer keys' map (Logic Pro / Ableton Live)");
    namespace T = sc::gui::typing;
    that (T::semitoneOf (T::code::A) == 0 && T::semitoneOf (T::code::W) == 1 && T::semitoneOf (T::code::J) == 11
              && T::semitoneOf (T::code::K) == 12 && T::semitoneOf (T::code::Quote) == 17,
          "A = C, W = C#, J = B, K = the next C, ' = F");
    that (T::semitoneOf (T::code::R) < 0 && T::semitoneOf (T::code::I) < 0 && T::semitoneOf (T::code::Z) < 0,
          "R, I and Z play nothing");
    that (T::velocities[T::defaultVelocityStep] == 100, "velocity 100 to start");
});

// --- the Drums keyboard ---
check::Group drumKeyboardTests ("The keyboard on the Drums instrument", []
{
    std::vector<sctest::Tone> tones;
    std::vector<sctest::Expect> expects;
    const auto audio = sctest::testRecording (tones, expects);
    const auto an = sc::analyse (audio);
    const auto takes = sc::renderTakes (audio, an);
    const auto drums = sc::drumSampleOf (takes);
    const double rate = takes.rate;

    section ("The takes in recording order, one slice each");
    same ((int) drums->noteIndex.size(), takes.zones());
    for (size_t k = 1; k < drums->noteIndex.size(); ++k)
        that (drums->noteIndex[k] > drums->noteIndex[k - 1], "recording order");
    same (drums->sample.numFrames, takes.frames(), "every take, nothing lost");

    sc::DrumKeyboard keys;
    keys.prepare (rate);
    keys.setSample (drums);
    auto run = [&] (std::vector<sampleplay::NoteEvent> events, double seconds)
    {
        std::vector<float> l ((size_t) (seconds * rate), 0.0f), r (l.size(), 0.0f);
        float* out[] { l.data(), r.data() };
        keys.render (out, 2, (int) l.size(), events.data(), (int) events.size());
        return l;
    };
    auto key = [&] (int k, sampleplay::NoteEvent::Type type = sampleplay::NoteEvent::on) { sampleplay::NoteEvent e; e.key = k; e.type = type; return e; };

    section ("The pitch wheel (0.33.0): a hit a whole tone up");
    {
        const auto plain = run ({ key (36) }, 0.6);
        run ({ key (0, sampleplay::NoteEvent::allOff) }, 0.05);
        auto up = key (0, sampleplay::NoteEvent::bend);
        up.velocity = 1.0f;
        const auto bent = run ({ up, key (36) }, 0.6);
        auto centre = key (0, sampleplay::NoteEvent::bend);
        centre.velocity = 0.0f;
        run ({ key (0, sampleplay::NoteEvent::allOff), centre }, 0.05);
        const double a = sc::pitch::medianNote (plain.data(), (int) (0.05 * rate), (int) (0.4 * rate), rate, 25.0, 200.0);
        const double b = sc::pitch::medianNote (bent.data(), (int) (0.05 * rate), (int) (0.4 * rate), rate, 25.0, 200.0);
        near (b - a, 2.0, 0.15, "2 semitones up (" + fixed (a, 2) + " -> " + fixed (b, 2) + ")");
    }

    section ("C2 plays the first take, C#2 the second, keys wrap around the takes");
    run ({ key (36) }, 0.01);
    same (keys.playingNote(), drums->noteIndex[0]);
    run ({ key (37) }, 0.01);
    same (keys.playingNote(), drums->noteIndex[1], "a new key's hit takes over");
    run ({ key (36 + (int) drums->noteIndex.size()) }, 0.01);
    same (keys.playingNote(), drums->noteIndex[0], "wraps");

    section ("A hit plays to its end: letting go of the key doesn't stop it; all notes off chokes it");
    {
        run ({ key (36) }, 0.01);
        const auto after = run ({ key (36, sampleplay::NoteEvent::off) }, 0.2);
        float lv = 0.0f;
        for (int i = (int) (0.1 * rate); i < (int) (0.2 * rate); ++i)
            lv = std::max (lv, std::abs (after[(size_t) i]));
        that (lv > 0.01f, "still sounding 0.1 s after the key");
        const auto choked = run ({ key (0, sampleplay::NoteEvent::allOff) }, 0.05);
        float tail = 0.0f;
        for (int i = (int) (0.006 * rate); i < (int) (0.05 * rate); ++i)
            tail = std::max (tail, std::abs (choked[(size_t) i]));
        same (tail, 0.0f, "choked in 5 ms");
        same (keys.playingNote(), -1);
        const int len = takes.zoneEnd (0) - takes.slices[0];
        run ({ key (36) }, (len + 0.2 * rate) / rate);
        same (keys.playingNote(), -1, "the take ended: nothing plays");
    }
});

// --- 0.37.0: the Chords keyboard ---
void strum (sc::Audio& a, double start, std::initializer_list<int> notes)
{
    double t = start;
    for (int m : notes)
    {
        sctest::Tone tone;
        tone.start = t;
        tone.dur = 2.5 - (t - start);
        tone.midi = m;
        sctest::render (a, tone);
        t += 0.03;
    }
}

check::Group chordKeyboardTests ("The keyboard on the Chords instrument", []
{
    auto audio = sctest::silence (9.0, 48000.0, 1);
    strum (audio, 0.3, { 48, 52, 55, 60, 64 });   // C
    strum (audio, 3.3, { 45, 52, 57, 60, 64 });   // Am
    strum (audio, 6.3, { 43, 50, 54, 59 });       // Gmaj7
    const auto an = sc::chordAnalysis (audio, sc::analyse (audio));
    const auto prepared = sc::chordSampleOf (audio, an);
    const double rate = audio.rate;

    section ("The chord takes, each its own zone");
    same ((int) prepared->chords.size(), 3);
    std::vector<std::string> names;
    for (const auto& c : prepared->chords)
        names.push_back (sc::chordName (c));
    that (contains (names, "C") && contains (names, "Am") && contains (names, "Gmaj7"), join (names, " "));
    auto zoneOf = [&] (const std::string& name) { const auto it = std::find (names.begin(), names.end(), name); return it == names.end() ? -1 : (int) (it - names.begin()); };

    section ("Picking: the closest quality, then the nearest root; moved by the difference");
    {
        auto want = [] (std::vector<int> keys) { sc::ChordInfo c; sc::identifyChord (keys, c); return c; };
        int t = 0;
        same (sc::ChordKeyboard::pick (*prepared, want ({ 48 }), 0, t), zoneOf ("C"));
        same (t, 0);
        same (sc::ChordKeyboard::pick (*prepared, want ({ 50 }), 0, t), zoneOf ("C"), "one key D: the major take (C), up");
        same (t, 2);
        same (sc::ChordKeyboard::pick (*prepared, want ({ 50, 53, 57 }), 0, t), zoneOf ("Am"), "Dm: the minor take");
        same (t, 5);   // A2 -> D3: 5 up, past +4 (0.40.0), but no octave is nearer
        same (sc::ChordKeyboard::pick (*prepared, want ({ 53, 57, 60, 64 }), 0, t), zoneOf ("Gmaj7"), "Fmaj7: the maj7 take");
        same (t, -2);  // G2 -> F3 is 10 up, past +4: F2, 2 down
        same (sc::ChordKeyboard::pick (*prepared, want ({ 57, 60, 64, 67 }), 0, t), zoneOf ("Am"), "Am7: Am (one tone away)");
        same (sc::ChordKeyboard::pick (*prepared, want ({ 24 }), 0, t), zoneOf ("C"), "C1: far below every take");
        same (t, 0, "played as C3, the take's own octave");
        same (sc::ChordKeyboard::pick (*prepared, want ({ 41 }), 0, t), zoneOf ("C"), "F2: 7 down, past -4");
        same (t, 5, "F3, 5 up (the nearest octave)");
        same (sc::ChordKeyboard::pick (*prepared, want ({ 52 }), 0, t), zoneOf ("C"), "E3: 4 up, the edge");
        same (t, 4);
        same (sc::ChordKeyboard::pick (*prepared, want ({ 56 }), 0, t), zoneOf ("C"), "G#3: 8 up, past +4");
        same (t, -4, "G#2, 4 down");
        for (int k = 20; k < 100; ++k)
        {
            sc::ChordInfo w;
            sc::identifyChord (std::vector<int> { k, k + 3, k + 7 }, w);
            sc::ChordKeyboard::pick (*prepared, w, 0, t);
            that (t >= -5 && t <= 6, "a minor chord on " + std::to_string (k) + " moved " + std::to_string (t));
        }
        same (sc::ChordKeyboard::pick (*prepared, want ({ 52, 55, 60 }), 0, t), zoneOf ("C"), "C/E: inversions don't matter");
        same (t, 0);
    }

    sc::ChordKeyboard keys;
    keys.prepare (rate);
    keys.octave = 0;
    keys.setChords (prepared);
    auto run = [&] (std::vector<sampleplay::NoteEvent> events, double seconds)
    {
        std::vector<float> l ((size_t) (seconds * rate), 0.0f), r (l.size(), 0.0f);
        float* out[] { l.data(), r.data() };
        keys.render (out, 2, (int) l.size(), events.data(), (int) events.size());
        keys.releaseRetired();
        return l;
    };
    auto key = [&] (int k, sampleplay::NoteEvent::Type type = sampleplay::NoteEvent::on, int offset = 0)
    { sampleplay::NoteEvent e; e.key = k; e.type = type; e.offset = offset; return e; };
    run ({}, 0.01);   // the takes handed over

    section ("One key: its major chord, at its pitch (D: the C take two semitones up)");
    {
        const auto played = run ({ key (50) }, 1.2);
        same (keys.playingNote(), prepared->noteIndex[(size_t) zoneOf ("C")]);
        sc::ChordInfo heard;
        that (sc::detectChordInfo (played, 0, (int) played.size(), rate, heard), "a chord is heard");
        that (sc::chordName (heard) == "D", "heard " + sc::chordName (heard));
        float early = 0.0f;
        for (int i = 0; i < (int) (0.02 * rate); ++i)
            early = std::max (early, std::abs (played[(size_t) i]));
        that (early < 1.0e-6f, "nothing in the first 20 ms (the keys are gathered for 25 ms)");
    }

    section ("Letting go of every key releases it; keys together are one chord");
    {
        const auto off = run ({ key (50, sampleplay::NoteEvent::off) }, 0.3);
        float tail = 0.0f;
        for (int i = (int) (0.1 * rate); i < (int) off.size(); ++i)
            tail = std::max (tail, std::abs (off[(size_t) i]));
        that (tail < 1.0e-4f, "silent 0.1 s after the release");
        const auto played = run ({ key (50, sampleplay::NoteEvent::on, 0), key (53, sampleplay::NoteEvent::on, 100),
                                   key (57, sampleplay::NoteEvent::on, 300) }, 1.2);
        same (keys.playingNote(), prepared->noteIndex[(size_t) zoneOf ("Am")], "D F A within 25 ms: Dm (the Am take)");
        sc::ChordInfo heard;
        that (sc::detectChordInfo (played, 0, (int) played.size(), rate, heard) && sc::chordName (heard) == "Dm", "heard " + sc::chordName (heard));
        const auto still = run ({ key (53, sampleplay::NoteEvent::off) }, 0.3);
        float lv = 0.0f;
        for (int i = (int) (0.2 * rate); i < (int) still.size(); ++i)
            lv = std::max (lv, std::abs (still[(size_t) i]));
        that (lv > 0.01f, "a key let go while others are held changes nothing");
        run ({ key (0, sampleplay::NoteEvent::allOff) }, 0.1);
        same (keys.playingNote(), -1);
    }

    section ("2.19.0: the sustain pedal holds the chord after its keys are let go; a new chord replaces it (not merged)");
    {
        auto pedal = [&] (bool down) { return key (down ? sc::ChordKeyboard::pedalDownKey : sc::ChordKeyboard::pedalUpKey, sampleplay::NoteEvent::off); };
        auto loudest = [&] (const std::vector<float>& x, double from)
        {
            float lv = 0.0f;
            for (size_t i = (size_t) (from * rate); i < x.size(); ++i)
                lv = std::max (lv, std::abs (x[i]));
            return lv;
        };
        run ({ pedal (true), key (50), key (53, sampleplay::NoteEvent::on, 100), key (57, sampleplay::NoteEvent::on, 300) }, 0.5);
        const auto held = run ({ key (50, sampleplay::NoteEvent::off), key (53, sampleplay::NoteEvent::off), key (57, sampleplay::NoteEvent::off) }, 0.4);
        that (loudest (held, 0.3) > 0.01f, "Dm still sounds 0.3 s after its keys were let go");
        run ({ key (48), key (52, sampleplay::NoteEvent::on, 100), key (55, sampleplay::NoteEvent::on, 200) }, 0.5);
        sc::ChordInfo c;
        sc::identifyChord (std::vector<int> { 48, 52, 55 }, c);
        same (keys.askedChord(), c.root * 32 + c.quality, "C asked for, not D F A + C E G");
        same (keys.playingNote(), prepared->noteIndex[(size_t) zoneOf ("C")], "the C take plays");
        const auto still = run ({ key (48, sampleplay::NoteEvent::off), key (52, sampleplay::NoteEvent::off), key (55, sampleplay::NoteEvent::off) }, 0.4);
        that (loudest (still, 0.3) > 0.01f, "C still sounds after its keys were let go");
        const auto up = run ({ pedal (false) }, 0.3);
        that (loudest (up, 0.1) < 1.0e-4f, "silent 0.1 s after the pedal lifts");
        run ({ key (60), key (60, sampleplay::NoteEvent::off, 3000) }, 0.5);
        const auto plain = run ({}, 0.3);
        that (loudest (plain, 0.1) < 1.0e-4f, "without the pedal, let go = released as before");
    }

    section ("Aftertouch on any key plays a vibrato (0.44.0); none without pressure; shown in Keys & Aftertouch");
    {
        auto pressed = [&] (float p)
        {
            auto at = key (52, sampleplay::NoteEvent::pressure, 2000);
            at.velocity = p;
            const auto out = run ({ key (48), key (52), key (55), at }, 1.5);
            sampleplay::GeneralInstrument::KeyView v[4];
            const int n = keys.keyViews (v, 4);
            run ({ key (0, sampleplay::NoteEvent::allOff) }, 0.2);
            return std::make_pair (out, n == 1 ? v[0] : sampleplay::GeneralInstrument::KeyView {});
        };
        const auto [still, quiet] = pressed (0.0f);
        const auto [moving, view] = pressed (0.8f);
        that (view.key >= 0 && view.pressure > 0.7f && view.vibratoCents > 50.0f,
              "pressure " + fixed (view.pressure, 2) + ", vibrato " + fixed (view.vibratoCents, 0) + " c");
        that (quiet.vibratoCents < 1.0f, "no vibrato without pressure");
        double diff = 0.0, energy = 0.0;
        for (size_t i = (size_t) (0.9 * rate); i < still.size(); ++i)
        {
            diff += (moving[i] - still[i]) * (moving[i] - still[i]);
            energy += still[i] * still[i];
        }
        that (diff > 0.05 * energy, "the vibrato changes the sound");
        double early = 0.0;
        for (size_t i = 0; i < (size_t) (0.04 * rate); ++i)
            early += std::abs (moving[i] - still[i]);
        that (early < 1.0e-3, "before the pressure: the same");
    }
});

// --- 0.38.0: what kind of recording ---
sc::Audio notesOf (std::initializer_list<int> midi, sctest::Kind kind = sctest::Kind::pluck, double dur = 1.2)
{
    auto a = sctest::silence (0.3 + (dur + 0.4) * (double) midi.size(), 48000.0, 1);
    double t = 0.2;
    for (int m : midi)
    {
        sctest::Tone tone;
        tone.start = t;
        tone.dur = dur;
        tone.midi = m;
        tone.kind = kind;
        sctest::render (a, tone);
        t += dur + 0.4;
    }
    return a;
}

check::Group typeGuessTests ("Guessing a recording's type", []
{
    auto guess = [] (const sc::Audio& a) { return sc::guessType (a, sc::analyse (a)); };
    section ("Low single notes: Bass; higher ones: General");
    {
        const auto g = guess (notesOf ({ 28, 31, 33, 36, 38, 40, 43 }));
        same (std::string (sc::instrumentName (g.instrument)), std::string ("Bass"), g.reason);
        const auto h = guess (notesOf ({ 60, 62, 64, 65, 67, 69, 72 }));
        same (std::string (sc::instrumentName (h.instrument)), std::string ("General"), h.reason);
    }
    section ("2.17.0: more than 2 notes under C2 and no chords: Bass, even with higher notes");
    {
        const auto g = guess (notesOf ({ 28, 31, 33, 60, 62, 64, 65, 67, 69, 72, 74 }));
        same (std::string (sc::instrumentName (g.instrument)), std::string ("Bass"), g.reason);
        same (g.belowLowC, 3);
        const auto h = guess (notesOf ({ 28, 31, 60, 62, 64, 65, 67, 69, 72, 74 }));
        same (std::string (sc::instrumentName (h.instrument)), std::string ("General"), "two under C2: " + h.reason);
    }
    section ("Strummed chords: Chords");
    {
        auto a = sctest::silence (11.0, 48000.0, 1);
        const std::vector<std::vector<int>> chords { { 48, 52, 55, 60, 64 }, { 45, 52, 57, 60, 64 }, { 43, 50, 55, 59, 67 }, { 41, 48, 53, 57, 60 } };
        for (size_t c = 0; c < chords.size(); ++c)
        {
            double t = 0.3 + 2.6 * (double) c;
            for (int m : chords[c])
            {
                sctest::Tone tone;
                tone.start = t;
                tone.dur = 2.2 - (t - (0.3 + 2.6 * (double) c));
                tone.midi = m;
                sctest::render (a, tone);
                t += 0.03;
            }
        }
        const auto g = guess (a);
        same (std::string (sc::instrumentName (g.instrument)), std::string ("Chords"), g.reason);
    }
    section ("Hits with no pitch: Drums");
    {
        const auto g = guess (notesOf ({ 40, 45, 50, 55, 47, 52 }, sctest::Kind::inharmonic, 0.4));
        same (std::string (sc::instrumentName (g.instrument)), std::string ("Drums"),
              g.reason + ", no pitch " + fixed (g.drumShare, 2) + ", one series " + fixed (g.oneSeries, 2));
    }
});

// --- 2.18.0: the Record panel's spectrogram ---
check::Group spectrumTests ("The Record panel's spectrum: keeps the last note", []
{
    const double rate = 48000.0;
    std::vector<float> x;
    auto quiet = [&] (double seconds)
    {
        unsigned seed = 7;
        for (int i = 0; i < (int) (seconds * rate); ++i)
        {
            seed = seed * 1664525u + 1013904223u;
            x.push_back (0.0003f * ((float) (seed >> 9) / 8388608.0f - 1.0f));   // room noise around -75 dBFS
        }
    };
    auto note = [&] (double hz, double seconds, double gapAt = -1.0)
    {
        for (int i = 0; i < (int) (seconds * rate); ++i)
        {
            const double t = i / rate;
            double v = 0.0;
            for (int k = 1; k <= 6; ++k)
                v += std::sin (2.0 * M_PI * hz * k * t) / k;
            float a = (float) (0.25 * std::exp (-t * 1.5));
            if (gapAt >= 0.0 && t >= gapAt && t < gapAt + 0.05)
                a *= 0.001f;   // a 50 ms dip inside the note
            x.push_back (a * (float) v);
        }
    };
    sc::NoteSpectrum s;
    s.reset (rate, 600);
    auto feedAll = [&] { s.feed (x.data(), (int) x.size()); x.clear(); };
    using St = sc::NoteSpectrum::State;

    section ("Waiting, then live on a note, holding after it");
    quiet (1.0);
    feedAll();
    same ((int) s.state(), (int) St::waiting);
    note (82.41, 1.2, 0.5);
    feedAll();
    same ((int) s.state(), (int) St::live, "a 50 ms dip doesn't end the note");
    quiet (1.0);
    feedAll();
    same ((int) s.state(), (int) St::holding);
    near ((double) s.noteHz(), 82.41, 1.5, "its pitch (E2)");
    near (s.noteSeconds(), 1.2, 0.15, "its length");
    section ("Kept while quiet: the picture doesn't move");
    const auto v = s.version();
    quiet (2.0);
    feedAll();
    same (s.version(), v);
    section ("A click (5 ms) doesn't start a note");
    for (int i = 0; i < (int) (0.005 * rate); ++i)
        x.push_back (0.5f * (float) std::sin (i * 0.3));
    quiet (0.5);
    feedAll();
    same ((int) s.state(), (int) St::holding);
    same (s.version(), v);
    section ("The next note clears it and starts again");
    note (110.0, 0.8);
    feedAll();
    same ((int) s.state(), (int) St::live);
    quiet (0.5);
    feedAll();
    near ((double) s.noteHz(), 110.0, 2.0, "the new note's pitch (A2)");
    near (s.noteSeconds(), 0.8, 0.15, "the new note's length");
    section ("Its average spectrum: the loudest point at the fundamental, the partials apart (frequency across)");
    {
        const auto& avg = s.average();
        int best = 0;
        for (int i = 1; i < s.points(); ++i)
            if (avg[(size_t) i] > avg[(size_t) best]) best = i;
        near ((double) sc::NoteSpectrum::pointHz (best, s.points()), 110.0, 4.0, "the loudest point (A2)");
        auto at = [&] (double hz) { return avg[(size_t) std::clamp ((int) (sc::NoteSpectrum::positionOf ((float) hz) * s.points()), 0, s.points() - 1)]; };
        that (at (165.0) < at (220.0) - 15.0f, "between the 1st and 2nd partials it dips: " + fixed (at (165.0), 1) + " vs " + fixed (at (220.0), 1) + " dB");
        that (at (220.0) < at (110.0) && at (220.0) > at (110.0) - 12.0f, "the 2nd partial ~6 dB under the 1st");
        that (s.peak()[(size_t) best] >= avg[(size_t) best], "the loudest line over the average");
    }
    // 2.18.1 (the owner, on the web: "the spectrum display shows no activity at all")
    auto run = [&] (float noiseAmp, float noteAmp)
    {
        sc::NoteSpectrum t;
        t.reset (rate, 600);
        std::vector<float> y;
        unsigned seed = 11;
        auto noiseFor = [&] (double seconds, float extra)
        {
            for (int i = 0; i < (int) (seconds * rate); ++i)
            {
                seed = seed * 1664525u + 1013904223u;
                y.push_back (noiseAmp * ((float) (seed >> 9) / 8388608.0f - 1.0f) * 1.732f + extra * 0.0f);
            }
        };
        noiseFor (1.0, 0.0f);
        const size_t from = y.size();
        noiseFor (1.0, 0.0f);
        for (size_t i = from; i < y.size(); ++i)
        {
            const double tt = (double) (i - from) / rate;
            y[i] += noteAmp * (float) (std::exp (-tt * 1.5) * (std::sin (2 * M_PI * 196.0 * tt) + 0.5 * std::sin (2 * M_PI * 392.0 * tt)));
        }
        noiseFor (2.0, 0.0f);
        t.feed (y.data(), (int) y.size());
        return t;
    };
    section ("A quiet microphone (notes peaking at -50 dBFS, room at -80): the note shows and is held");
    {
        const auto t = run (0.0001f, 0.003f);
        same ((int) t.state(), (int) St::holding, "start level " + fixed (t.startLevelDb(), 1) + " dB");
        near ((double) t.noteHz(), 196.0, 3.0);
    }
    section ("A noisy microphone (room at -50 dBFS RMS): the note shows and is held after it");
    {
        const auto t = run (0.0032f, 0.3f);
        same ((int) t.state(), (int) St::holding, "noise " + fixed (t.noiseDb(), 1) + ", start level " + fixed (t.startLevelDb(), 1) + " dB");
        near (t.noteSeconds(), 1.0, 0.6);
    }
    section ("Nothing starts on the room alone");
    {
        const auto t = run (0.0032f, 0.0f);
        same ((int) t.state(), (int) St::waiting);
    }
});

// --- 2.17.0: repeated takes ---
check::Group repeatTests ("Repeated takes: the best one, else the later", []
{
    auto take = [] (double at, double seconds, int root, double wobbleCents, sc::Label label = sc::Label::plain)
    {
        sc::Note n;
        n.onset = (int) (at * 1000.0);
        n.end = n.onset + (int) (seconds * 1000.0);
        n.seconds = seconds;
        n.isLong = seconds >= 0.6;
        n.root = root;
        n.label = label;
        for (double t = 0.03; t < seconds; t += 0.01)
            n.track.push_back ({ at + t, root + wobbleCents / 100.0 * ((int) (t * 100) % 2 == 0 ? 1.0 : -1.0), 0.9f });
        return n;
    };
    auto run = [] (std::vector<sc::Note> notes)
    {
        sc::Analysis a;
        a.rate = 1000.0;
        a.notes = std::move (notes);
        sc::leaveOutRepeats (a);
        std::string kept;
        for (size_t i = 0; i < a.notes.size(); ++i)
            kept += a.notes[i].excluded ? "-" : "K";
        return kept;
    };
    section ("Alike: the later one");
    same (run ({ take (1, 2.0, 40, 2), take (5, 2.1, 40, 2) }), std::string ("-K"));
    section ("An earlier one clearly longer (and as steady): that one");
    same (run ({ take (1, 3.0, 40, 2), take (5, 2.0, 40, 2) }), std::string ("K-"));
    section ("An earlier one clearly steadier, about as long: that one");
    same (run ({ take (1, 2.0, 40, 1), take (5, 2.0, 40, 10) }), std::string ("K-"));
    section ("Longer but much less steady: the later one");
    same (run ({ take (1, 3.0, 40, 12), take (5, 2.0, 40, 2) }), std::string ("-K"));
    section ("Other pitches, other kinds and short notes are left alone");
    same (run ({ take (1, 2.0, 40, 2), take (4, 2.0, 41, 2), take (7, 2.0, 40, 30, sc::Label::vibrato),
                 take (10, 0.3, 40, 2), take (11, 0.3, 40, 2) }), std::string ("KKKKK"));
    section ("Three takes: one kept, the reason names it");
    {
        sc::Analysis a;
        a.rate = 1000.0;
        a.notes = { take (1, 2.0, 40, 2), take (4, 2.0, 40, 2), take (7, 2.0, 40, 2) };
        same (sc::leaveOutRepeats (a), 2);
        that (! a.notes[2].excluded && a.notes[0].excluded && a.notes[1].excluded);
        that (a.notes[0].reason.rfind (sc::repeatReasonPrefix, 0) == 0 && a.notes[0].reason.find ("7.0 s") != std::string::npos, a.notes[0].reason);
    }
});

// --- 0.47.0: Bass reuses General's loops ---
check::Group sharedLoopTests ("Bass's loops = General's for the same takes", []
{
    section ("Matched by note, every zone's loop the same");
    std::vector<sctest::Tone> tones;
    std::vector<sctest::Expect> expects;
    const auto audio = sctest::testRecording (tones, expects);
    const auto an = sc::analyse (audio);
    auto takes = std::make_shared<const sc::ZoneSet> (sc::renderTakes (audio, an));
    const auto general = sampleplay::prepareZones (takes);
    auto zones = std::make_shared<const sc::ZoneSet> (sc::renderZones (audio, an, sc::HeldChoice::vibratoElseLongPlain));
    std::map<int, size_t> byNote;
    for (size_t z = 0; z < takes->noteIndex.size(); ++z)
        byNote[takes->noteIndex[z]] = z;
    std::vector<sampleplay::LoopPoints> loops;
    for (int n : zones->noteIndex)
        loops.push_back (general->loops[byNote.at (n)]);
    const auto own = sampleplay::bassSampleOf (zones, sc::HeldChoice::vibratoElseLongPlain, true);
    same ((int) own->sample.loops.size(), (int) loops.size());
    for (size_t z = 0; z < loops.size() && z < own->sample.loops.size(); ++z)
    {
        const auto& a = loops[z];
        const auto& b = own->sample.loops[z];
        that (a.start == b.start && a.end == b.end && a.fade == b.fade && a.match == b.match && a.gain == b.gain, "zone " + std::to_string (z));
    }
});

// --- recording's choices ---
check::Group recordSetupTests ("Recording: channels, format, names", []
{
    using namespace sc::record;
    section ("Channels: mono and stereo pairs; banks of 16 for big devices (64 inputs)");
    {
        std::vector<std::string> names;
        for (int c = 1; c <= 64; ++c)
            names.push_back ("Input " + std::to_string (c));
        const auto o = channelOptions (names);
        same ((int) o.size(), 64 + 32);
        same (o[0].text, std::string ("Input 1"));
        that (o[0].channels == std::vector<int> { 0 });
        same (o[16].text, std::string ("Inputs 1+2 (stereo)"));
        that (o[16].channels == std::vector<int> { 0, 1 });
        same (o.back().bank, 3);
        that (o.back().channels == std::vector<int> { 62, 63 });
        same (findOption (o, { 32, 33 }) >= 0 ? o[(size_t) findOption (o, { 32, 33 })].bank : -1, 2);
        same (findOption (o, { 1, 2 }), -1, "2+3 is not a pair");
        that (channelsFrom (channelsText ({ 32, 33 })) == std::vector<int> { 32, 33 });
        same (channelsText ({ 32, 33 }), std::string ("33+34"));
        const auto two = channelOptions ({ "Bass DI", "Bass Mic" });
        same ((int) two.size(), 3);
        same (two[0].text, std::string ("1: Bass DI"));
        same (two[2].text, std::string ("Inputs 1+2 (stereo): Bass DI / Bass Mic"));
        same ((int) channelOptions ({ "Mic" }).size(), 1, "one input: mono only");
        same ((int) channelOptions ({ "1", "2", "3" }).size(), 4, "3 inputs: 3 mono + 1+2");
    }
    section ("Format: 48 kHz / 24-bit, else the device's best");
    {
        auto f = chooseFormat ({ 44100.0, 48000.0, 96000.0 }, 32);
        same (f.rate, 48000.0);
        same (f.bits, 24);
        f = chooseFormat ({ 44100.0, 88200.0 }, 24);
        same (f.rate, 88200.0, "no 48 kHz: the highest");
        f = chooseFormat ({ 44100.0 }, 16);
        same (f.rate, 44100.0);
        same (f.bits, 16, "a 16-bit device");
        f = chooseFormat ({}, 0);
        same (f.rate, 48000.0);
        same (f.bits, 24);
        same (formatText ({ 48000.0, 24 }, 2), std::string ("48 kHz, 24-bit, stereo"));
        same (formatText ({ 44100.0, 16 }, 1), std::string ("44.1 kHz, 16-bit, mono"));
    }
    section ("Names and files");
    {
        std::tm when {};
        when.tm_year = 2026 - 1900;
        when.tm_mon = 11;
        when.tm_mday = 1;
        when.tm_hour = 14;
        when.tm_min = 5;
        when.tm_sec = 33;
        when.tm_isdst = -1;
        same (recordingName (std::chrono::system_clock::from_time_t (std::mktime (&when))), std::string ("Recording 2026-12-01 14.05.33"));
        same (safeName (" Bass/DI: take.wav "), std::string ("Bass-DI- take"));
        same (safeName ("..hidden"), std::string ("hidden"));
        that (sc::text::startsWith (safeName ("  "), "Recording "));
        const auto dir = outputDir / "ChopRecordTest";
        fresh (dir);
        same (uniqueFile (dir, "Bass").filename().string(), std::string ("Bass.wav"));
        writeTextFile (dir / "Bass.wav", "");
        same (uniqueFile (dir, "Bass").filename().string(), std::string ("Bass 2.wav"));
        std::error_code ec;
        fs::remove_all (dir, ec);
    }
});

// --- the limiters ---
check::Group limiterTests ("The output limiter (polyphonic)", []
{
    const double rate = 48000.0;
    auto run = [&] (std::vector<float> l, std::vector<float> r, int block)
    {
        sc::Limiter lim;
        lim.prepare (rate);
        for (size_t s = 0; s < l.size(); s += (size_t) block)
        {
            float* ch[] { l.data() + s, r.data() + s };
            lim.process (ch, 2, (int) std::min ((size_t) block, l.size() - s));
        }
        return std::make_pair (l, r);
    };
    const int latency = [&] { sc::Limiter lim; lim.prepare (rate); return lim.latency(); }();

    section ("Under the ceiling: unchanged, only ~1.7 ms later (2.9.0: Brickwall, 1 ms look-ahead + 32)");
    {
        std::vector<float> l (24000), r (24000);
        for (size_t i = 0; i < l.size(); ++i)
        {
            l[i] = 0.85f * std::sin (0.05f * (float) i);
            r[i] = -0.5f * std::sin (0.031f * (float) i);
        }
        const auto [ol, orr] = run (l, r, 512);
        same (latency, 79);
        float d = 0.0f;
        for (size_t i = (size_t) latency; i < l.size(); ++i)
            d = std::max ({ d, std::abs (ol[i] - l[i - (size_t) latency]), std::abs (orr[i] - r[i - (size_t) latency]) });
        same (d, 0.0f);
    }

    section ("0.34.0 / 2.9.0: the user's Limiter at 0 dBTP, then the Volume (-2 dB): a tone 4 dB over full scale never above -2 dB");
    {
        const float vol = std::pow (10.0f, -2.0f / 20.0f);
        std::vector<float> l (48000), r (48000);
        for (size_t i = 0; i < l.size(); ++i)
            l[i] = r[i] = 1.6f * std::sin (0.02f * (float) i);
        sc::Limiter lim;
        lim.prepare (rate);
        lim.setCeilingDb (0.0f);
        float* ch[] { l.data(), r.data() };
        lim.process (ch, 2, (int) l.size());
        float peak = 0.0f;
        for (float v : l)
            peak = std::max (peak, std::abs (v * vol));
        that (peak <= vol * 1.0001f, "peak " + fixed (20.0f * std::log10 (peak), 2) + " dB");
        that (peak > vol * 0.97f, "and right up to it");
    }

    section ("Ten loud keys together: never above -1 dBFS, smooth, back to full level after");
    {
        std::vector<float> l (96000, 0.0f), r (96000, 0.0f);
        for (int k = 0; k < 10; ++k)
            for (size_t i = 4800; i < 4800 + 48000; ++i)
            {
                const float env = std::exp (-(float) (i - 4800) / 12000.0f);
                l[i] += 0.5f * env * std::sin ((0.02f + 0.003f * (float) k) * (float) i);
                r[i] += 0.5f * env * std::sin ((0.021f + 0.0029f * (float) k) * (float) i + 1.0f);
            }
        for (int block : { 512, 64, 1 })
        {
            const auto [ol, orr] = run (l, r, block);
            float peak = 0.0f;
            for (size_t i = 0; i < ol.size(); ++i)
                peak = std::max ({ peak, std::abs (ol[i]), std::abs (orr[i]) });
            that (peak <= sc::Limiter::ceiling * 1.00001f, "peak " + fixed (peak, 6) + " (block " + std::to_string (block) + ")");
            that (peak > 0.8f * sc::Limiter::ceiling, "it still reaches near the ceiling");
            float inStep = 0.0f, outStep = 0.0f;
            for (size_t i = 1; i < ol.size(); ++i)
            {
                inStep = std::max (inStep, std::abs (l[i] - l[i - 1]));
                outStep = std::max (outStep, std::abs (ol[i] - ol[i - 1]));
            }
            that (outStep <= inStep, "no clicks: " + fixed (outStep, 6) + " vs " + fixed (inStep, 6));
        }
        std::vector<float> q (l), qr (r);
        for (size_t i = 72000; i < 96000; ++i)
            q[i] = qr[i] = 0.3f * std::sin (0.05f * (float) i);
        const auto [ol, orr] = run (q, qr, 512);
        float d = 0.0f;
        for (size_t i = 90000; i < 96000; ++i)
            d = std::max (d, std::abs (ol[i] - q[i - (size_t) latency]));
        that (d < 0.3f * 1.0e-4f, "full level again (within 0.001 dB): " + fixed (d, 8));
    }
});

// --- 0.35.0 / 0.36.0: presets ---
check::Group presetTests ("Presets (0.36.0)", []
{
    const auto data = outputDir / "ChopPresetTest";
    fresh (data);
    setDataDir (data);   // never the real NY/Chop
    const auto work = data / "work";
    fs::create_directories (work);
    std::vector<sctest::Tone> tones;
    std::vector<sctest::Expect> expects;
    const auto audio = sctest::testRecording (tones, expects);
    const auto an = sc::analyse (audio);
    const auto zs = sc::renderZones (audio, an, sc::HeldChoice::vibratoElseLongPlain);
    const auto multi = work / "Rec 1 Multi.wav", multiJson = work / "Rec 1 Multi.json";
    std::string error;
    that (sc::writeZoneFile (zs, multi, sc::HeldChoice::vibratoElseLongPlain, 24, false, error), error);
    const auto rec = work / "Rec 1 Original.wav";
    writeTextFile (rec, "RIFF the recording: must never reach a preset");

    section ("The data folder is NY/Chop (here a scratch one); no presets yet");
    that (sc::folders::presetsFolder() == data / "Presets");
    that (sc::presets::names().empty());
    same (sc::presets::uniqueName ("Rec 1"), std::string ("Rec 1"));

    section ("Save: the zone file (renamed, its JSON follows) and preset.json - no recording, no review");
    sc::presets::Contents c;
    c.name = "Rec 1";
    c.zoneWav = multi;
    c.zoneJson = multiJson;
    c.writtenTo = work;
    c.version = "test";
    c.parameters = { { "instrument", 0.0f }, { "volume", -6.0f }, { "loop", 1.0f } };
    that (sc::presets::save (c, error, false), error);
    const auto dir = data / "Presets" / "Rec 1";
    same (join (filesIn (dir), ", "), std::string ("Rec 1 Multi.json, Rec 1 Multi.wav, preset.json"));
    that (fs::file_size (dir / "Rec 1 Multi.wav") == fs::file_size (multi));
    same (readJson (dir / "Rec 1 Multi.json").get ("file").text(), std::string ("Rec 1 Multi.wav"));
    const auto pj = readJson (dir / "preset.json");
    same (pj.get ("format").text(), std::string ("chop-preset"));
    that (! pj.has ("recording"));
    that (sc::presets::names() == std::vector<std::string> { "Rec 1" });
    same (sc::presets::uniqueName ("Rec 1"), std::string ("Rec 1 2"));
    same (sc::presets::nameOf (dir / "Rec 1 Multi.wav"), std::string ("Rec 1"));
    same (sc::presets::nameOf (rec), std::string(), "a file outside the presets");

    section ("Load: its zone file and every parameter");
    const auto l = sc::presets::load ("Rec 1");
    that (l.ok);
    that (l.zoneWav == dir / "Rec 1 Multi.wav");
    same (l.parameters.at ("volume"), -6.0f);

    section ("Saving again under the name replaces it (also from its own zone file); names sort naturally");
    c.parameters["volume"] = -3.0f;
    c.zoneWav = l.zoneWav;
    c.zoneJson = l.zoneJson;
    that (sc::presets::save (c, error, false), error);
    same (sc::presets::load ("Rec 1").parameters.at ("volume"), -3.0f);
    that (sc::presets::load ("Rec 1").ok);
    c.zoneWav = multi;
    c.zoneJson = multiJson;
    c.name = "Rec 10";
    that (sc::presets::save (c, error, false), error);
    c.name = "Rec 2";
    that (sc::presets::save (c, error, false), error);
    that (sc::presets::names() == std::vector<std::string> { "Rec 1", "Rec 2", "Rec 10" });

    section ("0.36.0: categories: by instrument; factory presets (read only) first in their category, a name used once");
    same (sc::presets::categoryFor (1), std::string ("Bass"));
    that (sc::presets::categories() == std::vector<std::string> { "General", "Bass", "Drums", "Chords" });
    same (sc::presets::load ("Rec 1").category, std::string ("General"), "the default category");
    {
        sc::presets::Contents f = c;
        f.name = "Specta";
        f.category = "Bass";
        const auto factory = data / "Factory Presets";
        that (sc::presets::save (f, error, false, factory), error);
        f.name = "Boutique";
        that (sc::presets::save (f, error, false, factory), error);
        c.name = "My Bass";
        c.category = "Bass";
        c.parameters["instrument"] = 1.0f;
        that (sc::presets::save (c, error, false), error);
        std::vector<std::string> order;
        for (const auto& e : sc::presets::list())
            order.push_back (e.category + "/" + e.name + (e.factory ? "*" : ""));
        same (join (order, " "), std::string ("General/Rec 1 General/Rec 2 General/Rec 10 Bass/Boutique* Bass/Specta* Bass/My Bass"));
        const auto s = sc::presets::load ("Specta");
        that (s.ok && s.factory && s.category == "Bass");
        const auto before = sc::presets::load ("Spector");
        that (before.ok && before.name == "Specta" && before.zoneWav == s.zoneWav, "2.21.4: a song naming the factory bass by its earlier name finds it");
        same (sc::presets::uniqueName ("Specta"), std::string ("Specta 2"), "a factory name is taken");
        same (sc::presets::nameOf (s.zoneWav), std::string ("Specta"));
        // a 0.35.0 preset (no category) takes its instrument's
        const auto pjFile = sc::presets::folderFor ("My Bass") / "preset.json";
        auto value = readJson (pjFile);
        json::Value without = json::Value::object();
        for (const auto& [k, v] : value.members())
            if (k != "category")
                without.set (k, v);
        writeTextFile (pjFile, json::toText (without));
        same (sc::presets::load ("My Bass").category, std::string ("Bass"), "its instrument parameter (1) says Bass");
    }

    section ("0.36.0: a zone file opens as a document: its zones are the notes, re-cut as they were");
    {
        sc::Audio doc;
        sc::Analysis notes;
        that (sc::isZoneFile (multi) && ! sc::isZoneFile (rec));
        that (sc::loadZoneDocument (multi, doc, notes, error), error);
        same ((int) notes.notes.size(), zs.zones(), "a note per zone");
        for (const bool bassRules : { true, false })
        {
            auto labelled = notes;
            sc::LabelOptions o;
            o.harmonicsByAttack = bassRules;
            if (! bassRules)
                o.minVibratoCents = 40.0;
            sc::applyLabels (labelled, o);
            const auto again = sc::renderZones (doc, labelled, sc::HeldChoice::vibratoElseLongPlain);
            same (again.zones(), zs.zones(), "every zone");
            int sameRoots = 0, sameKinds = 0;
            float worst = 0.0f;
            for (int z = 0; z < std::min (again.zones(), zs.zones()); ++z)
            {
                sameRoots += again.roots[(size_t) z] == zs.roots[(size_t) z] ? 1 : 0;
                const bool harmonicInGeneral = ! bassRules && std::string (sc::allKinds[zs.kinds[(size_t) z]]) == "harmonic";
                sameKinds += again.kinds[(size_t) z] == zs.kinds[(size_t) z] || harmonicInGeneral ? 1 : 0;
                if (again.zoneEnd (z) - again.slices[(size_t) z] == zs.zoneEnd (z) - zs.slices[(size_t) z])
                    for (int i = again.slices[(size_t) z]; i < again.zoneEnd (z); ++i)
                        worst = std::max (worst, std::abs (again.channels[0][(size_t) i] - zs.channels[0][(size_t) i - (size_t) again.slices[(size_t) z] + (size_t) zs.slices[(size_t) z]]));
                else
                    worst = 1.0f;
            }
            same (sameRoots, zs.zones(), "the roots");
            same (sameKinds, zs.zones(), bassRules ? "the kinds (Bass's rules)" : "the kinds (General's: a harmonic plays as plain)");
            check::note ("re-cut from the zone file, largest sample difference: " + check::shown (worst));
            that (worst < 1.0e-6f, "the same takes, sample for sample (24-bit rounding): " + check::shown (worst));
        }
    }

    section ("Failures leave nothing behind");
    c.name = "Broken";
    c.zoneWav = work / "missing.wav";
    that (! sc::presets::save (c, error, false), "no zone file, no preset");
    that (! sc::presets::exists ("Broken"));
    int hiddenFolders = 0;
    for (const auto& f : foldersIn (sc::presets::folder()))
        hiddenFolders += f[0] == '.' ? 1 : 0;
    same (hiddenFolders, 0, "no temp folder");
    c.zoneWav = multi;
    c.name = "  ";
    that (! sc::presets::save (c, error, false), "no name");
    clearDataDir();
    std::error_code ec;
    fs::remove_all (data, ec);
});

// --- 0.48.0: the effects ---
std::vector<float> pluck (double rate, double seconds, double ring = 2.0)   // a plucked E2, peak ~0.3, then silence
{
    std::vector<float> x ((size_t) (seconds * rate));
    for (size_t i = 0; i < x.size() && (double) i < ring * rate; ++i)
    {
        const double t = (double) i / rate;
        double v = 0.0;
        for (int h = 1; h <= 8; ++h)
            v += std::sin (2.0 * pi * 82.41 * h * t) / h;
        x[i] = (float) (0.18 * v * std::exp (-t * 1.5) * std::min (1.0, t / 0.002));
    }
    return x;
}
double rms (const std::vector<float>& x, size_t from, size_t to)
{
    double s = 0.0;
    to = std::min (to, x.size());
    for (size_t i = from; i < to; ++i)
        s += (double) x[i] * x[i];
    return to > from ? std::sqrt (s / (double) (to - from)) : 0.0;
}
double db (double v) { return 20.0 * std::log10 (std::max (1.0e-12, v)); }
double highShare (const std::vector<float>& x, double rate)   // the share over 5 kHz (a 4th-order high-pass)
{
    double b[2][5] {};
    for (int k = 0; k < 2; ++k)
    {
        const double q = k == 0 ? 0.5412 : 1.3066, w = 2.0 * pi * 5000.0 / rate;
        const double c = std::cos (w), al = std::sin (w) / (2.0 * q), a0 = 1.0 + al;
        b[k][0] = (1.0 + c) / 2.0 / a0; b[k][1] = -(1.0 + c) / a0; b[k][2] = b[k][0]; b[k][3] = -2.0 * c / a0; b[k][4] = (1.0 - al) / a0;
    }
    double z[2][2] {}, hi = 0.0, all = 0.0;
    for (auto v : x)
    {
        double y = v;
        for (int k = 0; k < 2; ++k)
        {
            const double o = b[k][0] * y + z[k][0];
            z[k][0] = b[k][1] * y - b[k][3] * o + z[k][1];
            z[k][1] = b[k][2] * y - b[k][4] * o;
            y = o;
        }
        hi += y * y;
        all += (double) v * v;
    }
    return all > 0.0 ? std::sqrt (hi / all) : 0.0;
}
std::pair<std::vector<float>, std::vector<float>> runEffects (std::vector<float> l, std::vector<float> r, double rate, std::array<float, 4> amounts,
                                                              int block = 512, int channels = 2, float tone = 0.5f)
{
    sc::Effects fx;
    fx.prepare (rate);
    fx.setTone (tone);
    for (int e = 0; e < sc::Effects::count; ++e)
        fx.setAmount (e, amounts[(size_t) e]);
    for (size_t s = 0; s < l.size(); s += (size_t) block)
    {
        float* ch[] { l.data() + s, r.data() + s };
        fx.process (ch, channels, (int) std::min ((size_t) block, l.size() - s));
    }
    return { l, r };
}

check::Group effectsTests ("The effects", []
{
    section ("All at 0: untouched, bit for bit (stereo and mono, 44.1 and 48 kHz)");
    for (const double r0 : { 44100.0, 48000.0 })
    {
        auto x = pluck (r0, 2.0);
        auto y = x;
        for (auto& v : y)
            v *= -0.7f;
        const auto [l, r] = runEffects (x, y, r0, { 0, 0, 0, 0 });
        that (l == x && r == y);
        const auto [m, unused] = runEffects (x, x, r0, { 0, 0, 0, 0 }, 512, 1);
        that (m == x);
    }
    const double rate = 48000.0;
    const auto x = pluck (rate, 8.0);
    const size_t s1 = (size_t) rate, s2 = (size_t) (2.0 * rate);
    const double dryRms = rms (x, 0, s2);
    auto finite = [] (const std::vector<float>& v) { for (auto f : v) if (! std::isfinite (f)) return false; return true; };
    auto peak = [] (const std::vector<float>& v) { float p = 0; for (auto f : v) p = std::max (p, std::abs (f)); return p; };

    section ("Drive: adds grit, keeps about the level");
    for (const float a : { 0.1f, 0.5f, 1.0f })
    {
        const auto [l, r] = runEffects (x, x, rate, { 0, a, 0, 0 });
        const double change = db (rms (l, 0, s2) / dryRms);
        check::note ("drive " + fixed (a, 1) + ": level " + fixed (change, 2) + " dB, peak " + fixed (db (peak (l)), 1) + " dBFS, over 5 kHz "
                     + fixed (db (highShare (l, rate)), 1) + " dB");
        that (finite (l) && finite (r));
        that (std::abs (change) < 4.0, "level within 4 dB");
        double diff = 0.0;
        for (size_t i = 0; i < s2; ++i)
            diff += std::pow ((double) l[i] - x[i], 2.0);
        that (std::sqrt (diff / (double) s2) > 0.01 * dryRms, "it changes the sound");
    }

    section ("Drive's Tone: darker to brighter; nothing without Drive");
    {
        const auto [dark, u1] = runEffects (x, x, rate, { 0, 1.0f, 0, 0 }, 512, 2, 0.0f);
        const auto [bright, u2] = runEffects (x, x, rate, { 0, 1.0f, 0, 0 }, 512, 2, 1.0f);
        check::note ("drive 1, over 5 kHz: tone 0 " + fixed (db (highShare (dark, rate)), 1) + " dB, tone 1 " + fixed (db (highShare (bright, rate)), 1) + " dB");
        that (db (highShare (bright, rate)) > db (highShare (dark, rate)) + 10.0, "Tone moves the treble");
        that (std::abs (db (rms (dark, 0, s2) / rms (bright, 0, s2))) < 3.0, "about the same level");
        const auto [off, u3] = runEffects (x, x, rate, { 0, 0, 0, 0 }, 512, 2, 0.1f);
        that (off == x, "Tone alone: untouched");
    }

    section ("Chorus: wide, about the level");
    {
        const auto [l, r] = runEffects (x, x, rate, { 0, 0, 1.0f, 0 });
        const double change = db (rms (l, 0, s2) / dryRms);
        double side = 0.0;
        for (size_t i = 0; i < s2; ++i)
            side += std::pow ((double) l[i] - r[i], 2.0);
        check::note ("chorus 1: level " + fixed (change, 2) + " dB, side " + fixed (db (std::sqrt (side / (double) s2) / dryRms), 1) + " dB");
        that (finite (l) && finite (r));
        that (std::abs (change) < 3.0);
        that (std::sqrt (side / (double) s2) > 0.05 * dryRms, "left and right differ (stereo)");
    }

    section ("Delay: ping-pong at 375 ms, the repeats fading");
    {
        std::vector<float> click (size_t (4.0 * rate));
        click[100] = 1.0f;
        const auto [l, r] = runEffects (click, click, rate, { 0, 0, 0, 1.0f });
        const size_t d = (size_t) (0.375 * rate);
        auto around = [&] (const std::vector<float>& v, size_t at) { float p = 0; for (size_t i = at + 100 - 40; i < at + 100 + 40; ++i) p = std::max (p, std::abs (v[i])); return p; };
        check::note ("delay echoes L " + fixed (around (l, d), 3) + " R " + fixed (around (r, 2 * d), 3) + " L " + fixed (around (l, 3 * d), 3));
        that (around (l, d) > 0.1f && around (r, d) < 0.01f, "the first echo on the left");
        that (around (r, 2 * d) > 0.02f && around (r, 2 * d) < around (l, d), "the second on the right, quieter");
        that (around (l, 3 * d) < around (r, 2 * d) && around (l, 3 * d) > 0.001f);
        that (rms (l, (size_t) (3.6 * rate), click.size()) < 1.0e-3, "fading away");
    }

    section ("Reverb: a tail of about 2 s, gone by 6 s");
    {
        const auto [l, r] = runEffects (x, x, rate, { 1.0f, 0, 0, 0 });
        const double during = db (rms (l, s1, s2) / rms (x, s1, s2));
        const double tail = db (rms (l, s2 + (size_t) (0.3 * rate), s2 + (size_t) (0.5 * rate)) / dryRms);
        const double late = db (rms (l, s2 + (size_t) (5.5 * rate), s2 + (size_t) (6.0 * rate)) / dryRms);
        check::note ("reverb 1: while playing " + fixed (during, 2) + " dB, 0.3-0.5 s after " + fixed (tail, 1) + " dB, 5.5-6 s after "
                     + fixed (late, 1) + " dB, peak " + fixed (db (peak (l)), 1) + " dBFS");
        that (finite (l) && finite (r));
        that (tail > -45.0 && tail < -10.0, "a tail after the note");
        that (late < -70.0, "gone by 6 s");
        that (during < 2.0, "not much louder while playing");
    }

    section ("All four at full: finite, never far above the input");
    {
        const auto [l, r] = runEffects (x, x, rate, { 1, 1, 1, 1 });
        check::note ("all: peak " + fixed (db (peak (l)), 1) + " dBFS (input " + fixed (db (peak (x)), 1) + ")");
        that (finite (l) && finite (r));
        that (peak (l) < 4.0f * peak (x));
        const auto [m, unused] = runEffects (x, x, rate, { 1, 1, 1, 1 }, 64, 1);
        that (finite (m));
    }

    section ("A knob turned up at once: no jump; turned back to 0: untouched again");
    {
        std::vector<float> sine ((size_t) rate);
        for (size_t i = 0; i < sine.size(); ++i)
            sine[i] = 0.3f * (float) std::sin (2.0 * pi * 220.0 * (double) i / rate);
        for (int e = 0; e < sc::Effects::count; ++e)
        {
            sc::Effects fx;
            fx.prepare (rate);
            auto l = sine, r = sine;
            float* ch[] { l.data(), r.data() };
            fx.process (ch, 2, 4800);
            fx.setAmount (e, 1.0f);
            float* ch2[] { l.data() + 4800, r.data() + 4800 };
            fx.process (ch2, 2, 9600);
            float jump = 0.0f;
            for (size_t i = 4790; i < 4900; ++i)
                jump = std::max (jump, std::abs (l[i] - l[i - 1]));
            that (jump < 0.06f, "no click (" + fixed (jump, 3) + ")");   // the sine's own steps: 0.0086
            fx.setAmount (e, 0.0f);
            auto tail = std::vector<float> ((size_t) (8.0 * rate));
            float* ch3[] { tail.data(), tail.data() };
            fx.process (ch3, 1, (int) tail.size());
            auto again = sine, again2 = sine;
            float* ch4[] { again.data(), again2.data() };
            fx.process (ch4, 2, (int) again.size());
            that (again == sine, "untouched again");
        }
    }
});

// --- 0.50.0: Auto Detect ---
// 8 inputs, 3 s at 48 kHz: 0 quiet noise, 1 a loud hum all along, 2 silence, 3 noise, 4 crosstalk of 5 (-40 dB),
// 5 the instrument (plucks from 1 s), 6 one click at 0.5 s, 7 noise. pair: the instrument on 2 and 3 instead.
std::vector<std::vector<float>> detectInputs (bool pair)
{
    const double rate = 48000.0;
    const int n = (int) (3.0 * rate);
    std::vector<std::vector<float>> ch (8, std::vector<float> ((size_t) n));
    std::mt19937 rnd (7);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate;
        float pl = 0.0f;
        if (t >= 1.0)
            pl = (float) (0.25 * std::sin (2.0 * pi * 110.0 * t) * std::exp (-std::fmod (t - 1.0, 0.5) * 5.0));
        ch[0][(size_t) i] = 0.0003f * (random01 (rnd) * 2.0f - 1.0f);
        ch[1][(size_t) i] = 0.1f * (float) std::sin (2.0 * pi * 60.0 * t);
        ch[3][(size_t) i] = 0.001f * (random01 (rnd) * 2.0f - 1.0f) + (pair ? pl : 0.0f);
        ch[2][(size_t) i] = pair ? 0.9f * pl : 0.0f;
        ch[5][(size_t) i] = 0.0005f * (random01 (rnd) * 2.0f - 1.0f) + (pair ? 0.0f : pl);
        ch[4][(size_t) i] = 0.0003f * (random01 (rnd) * 2.0f - 1.0f) + (pair ? 0.0f : 0.01f * pl);
        ch[6][(size_t) i] = 0.0003f * (random01 (rnd) * 2.0f - 1.0f) + (i >= 24000 && i < 24048 ? 0.8f : 0.0f);
        ch[7][(size_t) i] = 0.002f * (random01 (rnd) * 2.0f - 1.0f);
    }
    return ch;
}
sc::record::ChannelDetector::Result detectRun (const std::vector<std::vector<float>>& ch, double seconds, sc::record::ChannelDetector& d)
{
    d.prepare ((int) ch.size(), 48000.0);
    const int until = std::min ((int) ch[0].size(), (int) (seconds * 48000.0));
    for (int s = 0; s < until; s += 256)
    {
        const float* p[16];
        for (size_t c = 0; c < ch.size(); ++c)
            p[c] = ch[c].data() + s;
        d.process (p, (int) ch.size(), std::min (256, until - s));
    }
    return d.result();
}

check::Group inputDetectTests ("Auto Detect", []
{
    sc::record::ChannelDetector d;
    section ("Nothing heard before the sound: noise, a steady hum, silence, a lone click");
    same (detectRun (detectInputs (false), 0.99, d).channel, -1);

    section ("The instrument's input found within a second of playing (not its crosstalk); mono");
    {
        const auto r = detectRun (detectInputs (false), 2.0, d);
        same (r.channel, 5);
        that (! r.stereo);
        that (r.channelList() == std::vector<int> { 5 });
        int when = -1;
        for (double t = 1.0; t <= 2.0 && when < 0; t += 0.05)
            if (detectRun (detectInputs (false), t, d).channel == 5)
                when = (int) std::lround ((t - 1.0) * 1000);
        check::note ("found after " + std::to_string (when) + " ms of playing");
        that (when >= 0 && when <= 700);
    }

    section ("Both halves of a pair: a stereo pair (inputs 3+4)");
    {
        const auto r = detectRun (detectInputs (true), 2.5, d);
        same (r.channel, 2);
        that (r.stereo);
        that (r.channelList() == std::vector<int> { 2, 3 });
    }

    section ("The loudest input wins, not the room mics that hear it too; skipped inputs never win");
    {
        const double rate = 48000.0;
        const int n = (int) (2.5 * rate);
        std::vector<std::vector<float>> ch (6, std::vector<float> ((size_t) n));
        std::mt19937 rnd (3);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / rate;
            const float voice = t >= 1.0 ? (float) std::sin (2.0 * pi * 220.0 * t) : 0.0f;
            auto noise = [&] (float a) { return a * (random01 (rnd) * 2.0f - 1.0f); };
            ch[0][(size_t) i] = 0.35f * voice + noise (0.0003f);
            ch[1][(size_t) i] = 0.018f * voice + noise (0.00002f);
            ch[2][(size_t) i] = 0.011f * voice + noise (0.00002f);
            const double music = 0.025 * std::pow (10.0, t * 0.4) * std::sin (2.0 * pi * 330.0 * t) * (0.6 + 0.4 * std::sin (2.0 * pi * 2.0 * t));
            ch[3][(size_t) i] = (float) music;
            ch[4][(size_t) i] = 0.0045f * voice + noise (0.00001f);
        }
        sc::record::ChannelDetector d6;
        auto runSkipping = [&] (double seconds)
        {
            d6.prepare ((int) ch.size(), rate);
            d6.setSkipped ({ 3 });
            const int until = (int) (seconds * rate);
            for (int s0 = 0; s0 < until; s0 += 256)
            {
                const float* p[6];
                for (size_t c = 0; c < ch.size(); ++c)
                    p[c] = ch[c].data() + s0;
                d6.process (p, 6, std::min (256, until - s0));
            }
            return d6.result();
        };
        same (runSkipping (0.99).channel, -1, "the skipped input's playback getting louder doesn't count");
        const auto r = runSkipping (2.0);
        check::note ("winner input " + std::to_string (r.channel + 1) + " at " + fixed (r.loudDb, 1) + " dBFS");
        same (r.channel, 0, "the condenser, not the drum mics");
        that (! r.stereo, "a drum mic beside it is no stereo partner");
        same (d6.skippedChannels(), 1);
        for (auto& v : ch[0])
            v = 0.0f;
        same (runSkipping (2.0).channel, 1, "a drum mic at -38 dBFS is loud enough on its own");
        for (auto& v : ch[1])
            v *= 0.1f;
        for (auto& v : ch[2])
            v *= 0.1f;
        same (runSkipping (2.0).channel, -1, "weak signals only (-58, -62, -50 dBFS): nothing");
    }

    section ("Stereo pairs are 1+2, 3+4... only: the same sound on inputs 2 and 3 is mono");
    {
        auto ch = detectInputs (true);
        std::swap (ch[1], ch[3]);
        const auto r = detectRun (ch, 2.5, d);
        that (r.channel == 1 || r.channel == 2);
        that (! r.stereo, "2+3 is not a pair");
    }
    that (sc::record::skippedInputs ("GoliathHD") == std::vector<int> { 31, 32, 64 });
    that (sc::record::skippedInputs ("Aggregate Device 1").empty());

    section ("Playing already when listening starts (pressed Auto Detect and went on playing / singing)");
    {
        const double rate = 48000.0;
        auto scenario = [&] (const std::string& what, auto&& signal, double seconds)
        {
            const int n = (int) (seconds * rate);
            std::vector<std::vector<float>> ch (4, std::vector<float> ((size_t) n));
            std::mt19937 rnd (5);
            for (int i = 0; i < n; ++i)
            {
                for (auto& c : ch)
                    c[(size_t) i] = 0.0003f * (random01 (rnd) * 2.0f - 1.0f);
                ch[2][(size_t) i] += signal (i / rate);
            }
            sc::record::ChannelDetector dd;
            int when = -1;
            for (double t = 0.2; t <= seconds && when < 0; t += 0.1)
                if (detectRun (ch, t, dd).channel == 2)
                    when = (int) std::lround (t * 1000);
            check::note (what + ": found at " + std::to_string (when) + " ms");
            return when;
        };
        const int plucks = scenario ("plucks from 0 s", [&] (double t) { return (float) (0.3 * std::sin (2 * pi * 82.4 * t) * std::exp (-std::fmod (t, 0.4) * 4.0)); }, 6.0);
        const int strums = scenario ("ringing strums from 0.1 s", [&] (double t) { return t < 0.1 ? 0.0f : (float) (0.3 * std::sin (2 * pi * 196.0 * t) * std::exp (-std::fmod (t - 0.1, 0.6) * 1.0)); }, 6.0);
        const int sung = scenario ("sung note held from 0.2 s", [&] (double t) { return t > 0.2 ? (float) (0.2 * (1.0 + 0.25 * std::sin (2 * pi * 5.0 * t)) * std::sin (2 * pi * 220.0 * t)) : 0.0f; }, 6.0);
        const int drone = scenario ("steady tone from 0 s", [&] (double t) { return (float) (0.2 * std::sin (2 * pi * 220.0 * t)); }, 3.0);
        that (plucks > 0 && plucks <= 1500, "plucks");
        that (strums > 0 && strums <= 1500, "strums");
        that (sung > 0 && sung <= 1500, "a held sung note");
        same (drone, -1, "a steady tone");
    }

    section ("What counts as an audio interface");
    using sc::record::isAudioInterface;
    that (isAudioInterface ("Studio Interface 64", "Thunderbolt", 64));
    that (isAudioInterface ("Aggregate Device 1", "Unknown", 64));
    that (isAudioInterface ("Scarlett 2i2 USB", "USB", 2));
    that (isAudioInterface ("Thunderbolt(R) Audio", "USB", 2));
    that (! isAudioInterface ("Studio Display Microphone", "USB", 1));
    that (! isAudioInterface ("Insta360 Link 2C Pro", "USB", 1), "a webcam");
    that (! isAudioInterface ("Logitech BRIO", "USB", 2));
    that (! isAudioInterface ("Elgato Facecam Pro", "USB", 2));
    that (! isAudioInterface ("MacBook Pro Microphone", "Built-in", 1));
    that (! isAudioInterface ("ZoomAudioDevice", "Virtual", 2));
    that (! isAudioInterface ("AirPods Pro", "Bluetooth", 1));
    that (! isAudioInterface ("Someone's iPhone Microphone", "Continuity", 1));
    that (! isAudioInterface ("Scarlett 2i2 USB", "USB", 0), "no inputs");
});

// --- 1.3.0: the plug-in shell's MIDI: makeasound's events back to the bytes the engine reads, for every message ---
check::Group midiTests ("MIDI: every message reaches the engine as its own bytes (the makeasound shell)", []
{
    section ("Every note-on / note-off velocity, every key, pressure, wheel position, controllers");
    std::vector<std::vector<std::uint8_t>> messages;
    for (int v = 1; v < 128; ++v) messages.push_back ({ 0x90, 60, (std::uint8_t) v });
    for (int v = 0; v < 128; ++v) messages.push_back ({ 0x93, (std::uint8_t) v, 100 });   // every key, channel 4
    for (int v = 0; v < 128; ++v) messages.push_back ({ 0x80, 61, (std::uint8_t) v });    // every release velocity
    for (int v = 0; v < 128; ++v) messages.push_back ({ 0xA0, 62, (std::uint8_t) v });    // poly aftertouch
    for (int v = 0; v < 128; ++v) messages.push_back ({ 0xD1, (std::uint8_t) v });        // channel pressure
    for (int w = 0; w < 16384; ++w) messages.push_back ({ 0xE0, (std::uint8_t) (w & 0x7F), (std::uint8_t) (w >> 7) });
    for (int cc : { 120, 123, 1, 64, 7 }) messages.push_back ({ 0xB0, (std::uint8_t) cc, 0 });
    int different = 0;
    std::string first;
    for (const auto& m : messages)
    {
        const auto e = MakeASound::MIDI::convertMidi (m.data(), (int) m.size(), 0);
        const auto back = e ? MakeASound::MIDI::channelMessageBytes (*e) : std::nullopt;
        const bool ok = back && back->size == (int) m.size() && std::equal (m.begin(), m.end(), back->data.begin());
        if (! ok && first.empty())
            first = std::to_string (m[0]) + " " + std::to_string (m[1]) + (m.size() > 2 ? " " + std::to_string (m[2]) : "");
        different += ok ? 0 : 1;
    }
    same (different, 0, std::to_string (messages.size()) + " messages; the first different: " + first);
    section ("A note-on with velocity 0 is a note-off (as MIDI says) either way");
    {
        const std::uint8_t m[3] { 0x90, 60, 0 };
        const auto e = MakeASound::MIDI::convertMidi (m, 3, 0);
        const auto back = e ? MakeASound::MIDI::channelMessageBytes (*e) : std::nullopt;
        that (back && back->size == 3 && back->data[1] == 60 && back->data[2] == 0 && ((back->data[0] & 0xf0) == 0x80 || (back->data[0] & 0xf0) == 0x90));
    }
});

// --- 1.2.0: settings ---
check::Group settingsTests ("Settings: Chop Settings.json, the older file's values taken over (1.2.0)", []
{
    section ("The first use reads Chop.settings; later uses and writes keep every key");
    const auto data = outputDir / "settings-data";
    fresh (data);
    writeTextFile (data / "Chop.settings", "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n<PROPERTIES>\n"
        "  <VALUE name=\"recordFolder\" val=\"/Users/someone/Down &amp; loads\"/>\n  <VALUE name=\"recordDevice\" val=\"Studio Interface 64\"/>\n"
        "  <VALUE name=\"recordChannels/Studio Interface 64\" val=\"33+34\"/>\n  <VALUE name=\"instrument\" val=\"1\"/>\n</PROPERTIES>\n");
    setDataDir (data);
    {
        sc::Settings s;
        that (s.get ("recordDevice") == "Studio Interface 64" && s.get ("recordChannels/Studio Interface 64") == "33+34" && s.get ("instrument") == "1");
        that (s.get ("recordFolder") == "/Users/someone/Down & loads", "XML entities read");
        that (isFile (data / "Chop Settings.json"), "the new file made at once");
        s.set ("instrument", "3");
    }
    {
        sc::Settings other;   // another part of the app, opened before the first one's change
        sc::Settings s;
        s.set ("recordDevice", "Studio Display Microphone");
        other.set ("recordFolder", "/tmp");   // writes on top of what is in the file now, not its own old copy
        sc::Settings again;
        that (again.get ("instrument") == "3" && again.get ("recordDevice") == "Studio Display Microphone"
              && again.get ("recordFolder") == "/tmp" && again.get ("recordChannels/Studio Interface 64") == "33+34");
        that (again.get ("missing", "x") == "x" && ! again.has ("missing"));
    }
    clearDataDir();
    std::error_code ec;
    fs::remove_all (data, ec);
});
} // namespace

#if defined (_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <csignal>
#endif

int main (int argc, char** argv)
{
#if defined (_WIN32)
    // (2.20.0) a crash on GitHub's Windows machines says what and where (which group) instead of a bare exit code
    ::SetUnhandledExceptionFilter ([] (EXCEPTION_POINTERS* e) -> LONG
    {
        std::cout << "\nCRASH in \"" << check::current() << "\": exception 0x" << std::hex
                  << e->ExceptionRecord->ExceptionCode << std::endl;
        return EXCEPTION_EXECUTE_HANDLER;
    });
    std::signal (SIGABRT, [] (int) { std::cout << "\nABORT in \"" << check::current() << "\"" << std::endl; std::_Exit (3); });
#endif
    // 2026-12-07 (the owner: nothing temporary in Google Drive): the default is <build>/test-output
    // (~/Library/Caches/NY Builds/Chop, CHOP_BUILD_DIR), a relative name goes there too, and Google Drive is refused
    outputDir = sc::buildpaths::outputFile (argc > 1 ? std::string (argv[1]) : std::string ("test-output"));
    if (sc::buildpaths::refuseDrive (outputDir, "the test output"))
        return 2;
    std::error_code ec;
    fs::create_directories (outputDir, ec);
    const char* only = std::getenv ("CHOP_TEST");
    const int failures = check::runAll (only != nullptr ? only : "");
    std::cout << check::checks() << " checks. " << (failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
