#include "Writer.h"
#include "../Platform/Trash.h"
#include "../Text.h"
#include <cmath>
#include <map>
#include <numeric>
#include <system_error>

namespace sc
{
namespace fs = std::filesystem;

namespace
{
    constexpr double cutPreRoll = 0.004, cutFadeIn = 0.001, cutFadeOut = 0.020;

    double round (double v, int places) { const double m = std::pow (10.0, places); return std::round (v * m) / m; }

    std::string lengthWord (const Note& n) { return n.isLong ? "long" : "short"; }
    std::string typeText (const Note& n) { return std::string (typeOf (n)); }

    // The same file or folder (macOS names ignore case, as the older code compared them)
    bool samePath (const fs::path& a, const fs::path& b)
    {
        return text::lower (a.lexically_normal().string()) == text::lower (b.lexically_normal().string());
    }
    bool there (const fs::path& p) { std::error_code ec; return fs::exists (p, ec); }
    bool isFolder (const fs::path& p) { std::error_code ec; return fs::is_directory (p, ec); }
    bool makeFolder (const fs::path& p) { std::error_code ec; fs::create_directories (p, ec); return isFolder (p); }
}

std::string safeFileName (const std::string& name)
{
    // macOS allows almost anything; only "/" and ":" (path separators) and control characters can't be in a name
    // (and "#" stays: "A#1" is a note).
    std::string out;
    for (const unsigned char c : name)
        out += c == '/' || c == ':' ? '-' : c < 32 ? ' ' : (char) c;
    out = text::trim (out);
    return out.empty() ? std::string ("Untitled") : out;
}

std::string baseNameOf (const fs::path& source)
{
    auto base = text::trim (text::stem (source));
    if (text::endsWithIgnoringCase (base, " Samples"))
        base = text::trim (base.substr (0, base.size() - 8));
    return base.empty() ? std::string ("Recording") : base;
}

fs::path downloadsFolder()
{
    const char* home = std::getenv ("HOME");
    return fs::path (home != nullptr ? home : "/tmp") / "Downloads";
}

bool isSampleCutFolder (const fs::path& dir)
{
    const auto name = text::name (dir);
    for (const std::string prefix : { "Chop ", "Sample Cut ", "SampleCut " })   // 0.35.1: "Chop N"; the older names still count
        if (text::startsWith (name, prefix) && text::digitsOnly (name.substr (prefix.size())))
            return true;
    return false;
}

fs::path nextSampleCutFolder (const fs::path& parent)
{
    const auto dir = parent.empty() ? downloadsFolder() : parent;
    for (int k = 1;; ++k)
        if (const auto f = dir / ("Chop " + std::to_string (k)); ! there (f))   // 0.35.1 (the owner): "Chop N"
            return f;
}

const std::vector<std::string>& modeNames()
{
    static const std::vector<std::string> m { "General", "Bass", "Drums", "Chords" };
    return m;
}

bool isRecordingFolder (const fs::path& dir, std::string* mode)
{
    const auto name = text::name (dir);
    if (! text::startsWith (name, "Chop "))
        return false;
    const auto rest = name.substr (5);                  // "Bass Notes 3"
    const auto m = text::beforeFirst (rest, ' ');
    const auto tail = text::afterFirst (rest, ' ');     // "Notes 3"
    const auto& modes = modeNames();
    if (std::find (modes.begin(), modes.end(), m) == modes.end() || ! text::startsWith (tail, "Notes ") || ! text::digitsOnly (tail.substr (6)))
        return false;
    if (mode != nullptr)
        *mode = m;
    return true;
}

fs::path nextRecordingFolder (const fs::path& parent, const std::string& mode)
{
    const auto dir = parent.empty() ? downloadsFolder() : parent;
    const auto& modes = modeNames();
    const auto m = std::find (modes.begin(), modes.end(), mode) != modes.end() ? mode : std::string ("General");
    for (int k = 1;; ++k)
        if (const auto f = dir / ("Chop " + m + " Notes " + std::to_string (k)); ! there (f))
            return f;
}

bool isNotesFolderOf (const fs::path& dir, const fs::path& source)
{
    const auto name = text::name (dir), stem = text::stem (source) + " Notes";
    return name == stem || (text::startsWith (name, stem + " ") && text::digitsOnly (name.substr (stem.size() + 1)));
}

fs::path nextNotesFolder (const fs::path& parent, const fs::path& source)
{
    const auto dir = parent.empty() ? downloadsFolder() : parent;
    const auto stem = safeFileName (text::trim (text::stem (source))) + " Notes";
    if (const auto f = dir / stem; ! there (f))
        return f;
    for (int k = 2;; ++k)
        if (const auto f = dir / (stem + " " + std::to_string (k)); ! there (f))
            return f;
}

WriteNames writeNamesFor (const fs::path& folder, const fs::path& source, const std::string& mode)
{
    if (const auto rec = recNameFor (folder); ! rec.empty())
        return { rec, rec };   // an older "Chop N" / "Sample Cut N": "Rec N"
    if (isRecordingFolder (folder))
    {
        const auto name = text::name (folder);   // "Chop Bass Notes 1" -> "Chop Bass 1"
        return { name, text::replaced (name, " Notes ", " ") };
    }
    if (mode.empty())
        return { baseNameOf (source), baseNameOf (source) };
    auto stem = text::trim (text::stem (source));
    if (stem.empty())
        stem = "Recording";
    return { stem, text::beforeFirst (stem, ' ') + " " + mode };
}

std::string recNameFor (const fs::path& folder)
{
    if (! isSampleCutFolder (folder))
        return {};
    return "Rec " + text::afterLast (text::name (folder), ' ');
}

fs::path originalFileIn (const fs::path& folder, const fs::path& source)
{
    if (samePath (source.parent_path(), folder))
        return source;   // already there (Save and Process saved it): never renamed
    const auto rec = recNameFor (folder);
    if (rec.empty() && isRecordingFolder (folder))   // 0.55.0: "Chop Bass Notes 1 Original.wav"
        return folder / (text::name (folder) + " Original" + source.extension().string());
    return folder / (rec.empty() ? text::name (source) : rec + " Original" + source.extension().string());
}

fs::path ownSampleCutFolder (const fs::path& source)
{
    const auto dir = source.parent_path();
    return isSampleCutFolder (dir) || isRecordingFolder (dir) || isNotesFolderOf (dir, source) ? dir : fs::path();
}

std::vector<fs::path> cutFilesIn (const fs::path& folder, const fs::path& source)
{
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator (folder, ec))
    {
        const auto& f = entry.path();
        const auto name = text::name (f);
        if (! samePath (f, source) && ! text::startsWith (name, text::name (source)) && ! text::startsWith (name, "."))
            out.push_back (f);   // (the recording's sidecar: "<recording>.chop.json", once ".samplecutter.json")
    }
    return out;
}

bool trashCutFiles (const fs::path& folder, const fs::path& source, bool toTrash)
{
    bool ok = true;
    for (const auto& f : cutFilesIn (folder, source))
    {
        std::error_code ec;
        ok = (toTrash ? moveToTrash (f) : fs::remove_all (f, ec) > 0) && ok;
    }
    return ok;
}

std::vector<std::string> noteFileNames (const Analysis& a, const std::string& base)
{
    std::vector<std::string> names (a.notes.size());
    std::map<std::string, int> takes;
    for (size_t i = 0; i < a.notes.size(); ++i)
    {
        const auto& n = a.notes[i];
        if (n.excluded || n.root < 0)
            continue;
        // "E1 long", "E1+B1 short chord"; 2.16.0: "B0 long generated" (made by shifting a recorded note)
        const auto key = std::string (noteText (n)) + " " + typeText (n) + (n.generatedShift != 0 ? " generated" : "");
        names[i] = base + " " + key + " " + std::to_string (++takes[key]);
    }
    return names;
}


WriteResult writeAll (const Audio& src, const Analysis& a, const fs::path& sourceFile, const fs::path& folder,
                      const WriteOptions& options, bool replace)
{
    WriteResult r;
    r.folder = folder;
    const double rate = src.rate;
    if (there (folder) && ! isFolder (folder))
    {
        r.error = folder.string() + " is a file";
        return r;
    }
    if (isFolder (folder) && ! replace && ! cutFilesIn (folder, sourceFile).empty())   // (the recording may be there)
    {
        r.error = text::name (folder) + " already holds files";
        return r;
    }
    if (! makeFolder (folder))
    {
        r.error = "can't create " + folder.string();
        return r;
    }
    const auto naming = writeNamesFor (folder, sourceFile, options.mode);   // 0.55.0: "Foo Bar" / "Foo Bass"
    const auto& base = naming.top;
    const auto names = noteFileNames (a, naming.notes);
    const auto notesDir = folder / cutNotesFolderName;   // 0.28.0: the single notes in their own folder
    if (! makeFolder (notesDir))
    {
        r.error = "can't create " + notesDir.string();
        return r;
    }
    const auto tags = options.zoneFile ? zoneTags (a, options.held) : std::vector<int> (a.notes.size(), -1);   // notes.json's zoneTag
    auto guardSource = [&] (const fs::path& f)
    {
        if (samePath (f, sourceFile))
            r.error = "refusing to write over the source " + f.string();
        return ! samePath (f, sourceFile);
    };

    // 1. one WAV per included note
    auto noteEntries = json::Value::list();
    std::vector<size_t> entryNote;   // each entry's note
    std::map<size_t, int> zoneOf;    // note index -> its zone (filled below)
    for (size_t i = 0; i < a.notes.size(); ++i)
    {
        if (names[i].empty())
            continue;
        const auto& n = a.notes[i];
        const int from = std::max (0, n.onset - (int) std::lround (cutPreRoll * rate));
        const int to = std::min (src.frames(), n.endClick > from ? std::min (n.end, n.endClick) : n.end);   // the owner: no end click
        Channels ch;
        for (const auto& c : src.channels)
            ch.emplace_back (c.begin() + from, c.begin() + to);
        dsp::fade (ch, (int) std::lround (cutFadeIn * rate), (int) std::lround (cutFadeOut * rate));
        const auto file = notesDir / safeFileName (names[i] + ".wav");
        if (! guardSource (file) || ! writeWav (file, ch, rate, src.bits, src.isFloat, r.error))
            return r;
        r.noteFiles.push_back (text::name (file));

        const auto nn = noteName (n.root);
        auto o = json::Value::object();
        o.set ("file", text::name (file));
        o.set ("name", std::string (nn.text()));
        o.set ("note", std::string (nn.pitchClass));
        o.set ("octave", nn.octave);
        o.set ("midi", n.root);
        o.set ("length", lengthWord (n));
        o.set ("label", std::string (labelName (n.label)));
        o.set ("type", typeText (n));
        o.set ("kind", std::string (kindOf (n)));
        if (! n.chordNotes.empty())
        {
            auto cn = json::Value::list(), cc = json::Value::list();
            for (int m : n.chordNotes)
                cn.add (std::string (noteName (m).text()));
            for (float c : n.chordCents)
                cc.add (round (c, 1));
            o.set ("chordNotes", cn);
            o.set ("chordCents", cc);   // each note's own cents off; the zone is retuned by their mean
        }
        if (n.chord.valid())   // 0.37.0: a chord take (the Chords instrument)
        {
            const auto& c = n.chord;
            auto co = json::Value::object();
            co.set ("name", chordName (c));
            co.set ("root", pitchClassName (c.root));
            co.set ("quality", std::string (c.qualityName()));
            co.set ("rootNote", std::string (noteName (c.rootNote).text()));
            co.set ("bass", std::string (noteName (c.bass).text()));
            co.set ("top", std::string (noteName (c.top).text()));
            co.set ("position", round (c.position, 2));
            co.set ("inversion", c.inversion);
            co.set ("confidence", round (c.confidence, 3));
            o.set ("chord", co);
        }
        if (n.label == Label::rise || n.label == Label::fall)
            o.set ("departureCents", round (n.departureCents, 1));
        o.set ("take", std::atoi (text::afterLast (names[i], ' ').c_str()));
        o.set ("seconds", round ((to - from) / rate, 3));
        o.set ("noteSeconds", round (n.seconds, 3));
        o.set ("cents", round (n.cents, 1));
        o.set ("pitch", round (n.tunedNote, 3));
        o.set ("peakDb", round (n.peakDb, 1));
        o.set ("levelDb", round (n.levelDb, 1));
        if (n.generatedShift != 0)
        {   // 2.16.0: not in the recording: made from a recorded note, shifted with its formants kept
            o.set ("generated", n.generatedShift);
            o.set ("generatedFrom", std::string (noteName (n.root - n.generatedShift).text()));
        }
        else
        {
            o.set ("sourceStart", from);
            o.set ("sourceOnsetSeconds", round (n.onset / rate, 4));
        }
        o.set ("onsetFrame", n.onset - from);
        o.set ("attackFrame", n.attack - from);
        if (n.departure >= 0.0)
        {
            o.set ("departureFrame", (int) std::lround (n.onset + n.departure * rate) - from);
            o.set ("departureAtRelease", n.departureAtRelease);
        }
        if (n.endClick > from && n.endClick < n.end)
            o.set ("endClickTrimmedFrames", n.end - n.endClick);
        if (n.slideTo >= 0)
            o.set ("slideTo", std::string (noteName (n.slideTo).text()));
        if (n.vibratoSwings > 0)
        {
            o.set ("vibratoDepthCents", round (n.vibratoDepth, 1));
            o.set ("vibratoRateHz", round (n.vibratoRate, 2));
        }
        o.set ("zoneTag", tags[i]);
        noteEntries.add (o);
        entryNote.push_back (i);
    }

    // 2. the zone file
    if (options.zoneFile)
    {
        const auto zs = renderZones (src, a, options.held);
        for (size_t z = 0; z < zs.noteIndex.size(); ++z)
            zoneOf[(size_t) zs.noteIndex[z]] = (int) z;
        if (! zs.slices.empty())
        {
            r.zones = (int) zs.slices.size();
            r.zoneWav = folder / safeFileName (base + " Multi.wav");
            r.zoneJson = fs::path (r.zoneWav).replace_extension (".json");
            if (! guardSource (r.zoneWav) || ! guardSource (r.zoneJson)
                || ! writeZoneFile (zs, r.zoneWav, options.held, src.bits, src.isFloat, r.error))
                return r;
        }
    }
    // the zone each note became (for notes.json)
    {
        auto withZones = json::Value::list();
        for (size_t e = 0; e < noteEntries.size(); ++e)
        {
            auto entry = noteEntries.at (e);
            if (auto it = zoneOf.find (entryNote[e]); it != zoneOf.end())
                entry.set ("zone", it->second);
            withZones.add (entry);
        }
        noteEntries = withZones;
    }

    // 2b. the original recording itself (0.22.0, the owner: "save the original recorded audio inside the Cut folder"):
    // copied byte for byte (via a temp file: never half a file); the source is only read
    if (samePath (originalFileIn (folder, sourceFile), sourceFile))
        r.sourceCopy = sourceFile;   // already here (its own folder): nothing to copy, never renamed
    else
    {
        const auto copy = originalFileIn (folder, sourceFile);   // "Rec N Original.wav"
        if (! guardSource (copy))
            return r;
        const auto temp = folder / ("." + text::name (sourceFile) + ".copying");
        std::error_code ec;
        fs::remove (temp, ec);
        fs::copy_file (sourceFile, temp, fs::copy_options::overwrite_existing, ec);
        if (! ec)
            fs::rename (temp, copy, ec);
        if (ec)
        {
            fs::remove (temp, ec);
            r.error = "can't copy the recording into " + folder.string();
            return r;
        }
        r.sourceCopy = copy;
    }

    // 3. notes.json
    auto root = json::Value::object();
    root.set ("format", "sample-cutter-notes");
    root.set ("version", 1);
    root.set ("createdBy", "Chop " + options.appVersion);
    root.set ("created", text::nowIso8601());
    root.set ("source", text::name (sourceFile));
    root.set ("sourceCopy", text::name (r.sourceCopy));   // the recording, in this folder
    root.set ("sampleRate", rate);
    root.set ("channels", src.numChannels());
    root.set ("bits", src.isFloat ? 32 : src.bits);
    root.set ("floatingPoint", src.isFloat);
    root.set ("held", options.held == HeldChoice::vibratoElseLongPlain ? "vibrato, else long plain" : "long plain, else vibrato");
    if (! r.zoneWav.empty())
        root.set ("zoneFile", text::name (r.zoneWav));
    root.set ("notes", noteEntries);
    r.notesJson = notesDir / "notes.json";
    if (! writeText (r.notesJson, toJson (root), r.error))
        return r;

    // 4. log.txt
    std::string log;
    log += "Chop " + options.appVersion + ", " + text::nowReadable() + "\n"
         + "Source: " + sourceFile.string() + " (" + text::fixed (rate, 0) + " Hz, "
         + (src.isFloat ? std::string ("32-bit float") : std::to_string (src.bits) + "-bit") + ", " + std::to_string (src.numChannels()) + " ch, "
         + text::fixed ((options.recordedFrames > 0 ? options.recordedFrames : src.frames()) / rate, 1) + " s)\n";
    int left = (int) options.leftOut.size();   // 0.49.0: the unusable ones (removed from the list) count too
    for (const auto& n : a.notes)
        left += n.excluded || n.root < 0;
    const auto recordedNotes = (size_t) std::count_if (a.notes.begin(), a.notes.end(), [] (const Note& n) { return n.generatedShift == 0; });
    log += "Notes found: " + std::to_string (recordedNotes + options.leftOut.size()) + ", written: " + std::to_string (r.noteFiles.size())
         + ", left out: " + std::to_string (left) + "\n";
    if (r.zones > 0)
        log += "Zone file: " + text::name (r.zoneWav) + ", " + std::to_string (r.zones) + " zones (held: "
             + (options.held == HeldChoice::vibratoElseLongPlain ? "vibrato where a note has one, else long plain" : "long plain, else vibrato")
             + ")\n";
    {   // 2.16.0: the generated notes (written as if recorded)
        std::string made;
        int count = 0;
        for (const auto& n : a.notes)
            if (n.generatedShift != 0 && ! n.excluded)
            {
                ++count;
                made += "  " + std::string (noteText (n)) + " " + typeText (n) + ": made from " + std::string (noteName (n.root - n.generatedShift).text())
                      + " (" + (n.generatedShift > 0 ? "+" : "") + std::to_string (n.generatedShift) + " semitones, its formants kept)\n";
            }
        if (count > 0)
            log += "Generated: " + std::to_string (count) + " (no recorded note within 5 semitones; one 5 below the lowest, one 5 above the highest)\n" + made;
    }
    log += "\nLeft out (time in the source, length, guessed pitch and type, why):\n";
    if (left == 0)
        log += "  none\n";
    std::vector<const Note*> out;   // in time order: yours and the unusable ones together
    for (const auto& n : a.notes)
        if (n.excluded || n.root < 0)
            out.push_back (&n);
    for (const auto& n : options.leftOut)
        out.push_back (&n);
    std::sort (out.begin(), out.end(), [] (const Note* x, const Note* y) { return x->onset < y->onset; });
    for (const auto* p : out)
    {
        const auto& n = *p;
        log += "  " + text::padLeft (text::fixed (n.onset / rate, 3), 8) + " s  " + text::fixed (n.seconds, 2) + " s  "
             + std::string (noteText (n)) + " " + typeText (n) + ": " + (n.reason.empty() ? std::string ("excluded in the review") : n.reason) + "\n";
    }
    log += "\nWarnings:\n";
    const auto w = options.longTakeWarnings ? warnings (a) : std::vector<std::string> {};
    if (w.empty())
        log += "  none\n";
    for (const auto& s : w)
        log += "  " + s + " (re-record it?)\n";
    log += "\nWritten:\n  " + text::name (r.sourceCopy) + " (the original recording)\n";
    if (r.zones > 0)
        log += "  " + text::name (r.zoneWav) + "\n  " + text::name (r.zoneJson) + "\n";
    log += std::string ("  log.txt\n  ") + cutNotesFolderName + "/\n";
    for (const auto& f : r.noteFiles)
        log += "    " + f + "\n";
    log += "    notes.json\n";
    r.log = folder / "log.txt";
    writeText (r.log, log, r.error);
    return r;
}
} // namespace sc
