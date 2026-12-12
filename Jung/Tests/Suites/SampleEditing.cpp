// 0.76.0-0.89.0: the sample editor, kit and preset bundles, zone scheme 2, importing recordings (ported from the old
// test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Engine/PitchDetect.h"
#include "../../Source/Engine/ZoneKinds.h"
#include "../../Source/KitStore.h"
#include "../../Source/Presets.h"
#include "../../Source/BassKits.h"
#include "../../Source/Samples/Importer.h"
#include "../../Source/Samples/SampleLibrary.h"
#include "../../Source/Samples/SampleManager.h"
#include "../../Source/Samples/ZoneEdit.h"
#include "../../Source/State.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"
#include "../../Source/Zip.h"

#include <cstdlib>
#include <map>
#include <numbers>
#include <set>

using namespace jungtest;
namespace fs = std::filesystem;

namespace
{
constexpr double twoPi = 2.0 * std::numbers::pi;

std::string str (const char* s) { return s != nullptr ? std::string (s) : std::string(); }

// Sets an environment variable for a scope, then puts the old value back.
struct EnvScope
{
    EnvScope (const char* n, const fs::path& value) : name (n), previous (jung::platform::env (n)) { setenv (n, value.c_str(), 1); }
    ~EnvScope() { setenv (name, previous.c_str(), 1); }
    const char* name;
    std::string previous;
};

std::unique_ptr<jung::SampleData> load (const jung::SampleInfo& info, std::string& error)
{
    return jung::SampleManager::load (info, error);
}

std::vector<std::uint8_t> bytesOf (const fs::path& f)
{
    std::vector<std::uint8_t> b;
    jung::platform::readBytes (f, b);
    return b;
}

// The window on an engine, as a plug-in shell builds it (design scale 1).
struct TestWindow
{
    explicit TestWindow (TestJung& p)
    {
        jung::kit::setDesignScale (1.0f);
        w = std::make_unique<jung::window::JungWindow> (p.engine, edits);
        w->setBounds (jung::kit::Box { 0, 0, 1280, 728 });
        w->refreshNow();
    }
    jung::window::JungWindow* operator->() { return w.get(); }
    jung::window::JungWindow& operator*() { return *w; }
    jung::window::Edits edits;
    std::unique_ptr<jung::window::JungWindow> w;
};

void shot (jung::kit::Component& c, const std::string& relativePath)
{
    if (outputFolder().empty())
        return;
    const auto file = outputFolder() / relativePath;
    std::error_code ec;
    fs::create_directories (file.parent_path(), ec);
    fs::remove (file, ec);
    jung::kit::snapshot (c, file, 2.0f);
}

// A library of two samples in a temp folder: a bass of two takes (C2 30 cents sharp, then G2) and a loop of four hits.
fs::path makeEditorLibrary()
{
    const auto dir = tempFolder ("JungEditorLibrary");
    const double rate = 48000.0;
    std::vector<std::vector<float>> bass (1, std::vector<float> ((size_t) (1.2 * rate)));
    for (int n = 0; n < (int) bass[0].size(); ++n)
    {
        const bool second = n >= (int) (0.6 * rate);
        const double t = (n - (second ? 0.6 * rate : 0.0)) / rate;
        const double hz = second ? 97.999 : 65.406 * std::pow (2.0, 30.0 / 1200.0);   // C2 30 cents sharp, then G2
        bass[0][(size_t) n] = (float) (0.6 * std::exp (-t * 2.0) * std::sin (twoPi * hz * t));
    }
    writeTestWav (dir / "Bass/TwoTakes.wav", bass, rate);
    std::vector<std::vector<float>> loop (1, std::vector<float> ((size_t) (1.0 * rate)));
    for (int n = 0; n < (int) loop[0].size(); ++n)
    {
        const double t = std::fmod (n / rate, 0.25);
        loop[0][(size_t) n] = (float) (0.5 * std::exp (-t * 30.0) * std::sin (twoPi * 200.0 * t));
    }
    writeTestWav (dir / "Breaks/Four.wav", loop, rate);
    jung::platform::writeText (dir / "library.json",
        R"({ "version": 1, "samples": [ { "file": "Bass/TwoTakes.wav", "slices": [0, 28800], "roots": [36, 43], "articulations": [0, 1] },
                                        { "file": "Breaks/Four.wav", "slices": [0, 12000, 24000, 36000] } ] })");
    return dir;
}

double pitchOf (const jung::SampleData& d, int start, int length)
{
    return jung::pitch::yin (d.channel (0), start, length, d.sampleRate, 25.0, 1000.0).hz;
}

//==============================================================================
struct SampleEditorSuite final : Suite
{
    SampleEditorSuite() : Suite ("Sample editor", "R12") {}

    void run() override
    {
        const auto lib = makeEditorLibrary();
        EnvScope sampleDir ("JUNG_SAMPLE_DIR", lib);
        const auto userDir = jung::SampleLibrary::defaultUserRoot();
        std::error_code ec;
        fs::remove_all (userDir, ec);

        section ("Rendering edits: no edit = the same audio; gain, trim, tune; root detection");
        {
            jung::SampleLibrary library;
            std::string error;
            const auto found = library.find ("factory:Bass/TwoTakes");
            auto src = found ? load (*found, error) : nullptr;
            check (src != nullptr, error);
            if (src == nullptr)
                return;
            auto st = jung::editStateFrom (*src, true, -1);
            same ((int) st.zones.size(), 2);
            same (st.zones[1].root, 43);
            same (st.zones[1].tag, 1);
            auto unchanged = jung::renderEdit (*src, st, "x");
            check (unchanged->channels[0] == src->channels[0], "no edit: identical audio");
            check (unchanged->markers == src->markers && unchanged->roots == src->roots && unchanged->articulations == src->articulations);

            int root = 0;
            float cents = 0.0f;
            check (jung::detectRoot (*src, 0, 28800, root, cents));
            same (root, 36);
            near (cents, -30.0f, 2.0f, "a take 30 cents sharp needs -30");

            auto edited = st;
            edited.zones[0].cents = cents;
            edited.zones[0].gainDb = -6.0f;
            edited.zones[1].end = 28800 + 12000;   // G2 trimmed to 0.25 s
            auto out = jung::renderEdit (*src, edited, "x");
            same ((int) out->markers.size(), 2);
            const int z1 = out->markers[1];
            const double hz = pitchOf (*out, 2400, 14400);
            near (12.0 * std::log2 (hz / 65.406), 0.0, 0.03, "zone 1 now exactly C2");
            float peakOld = 0.0f, peakNew = 0.0f;
            for (int i = 0; i < 4800; ++i)
            {
                peakOld = std::max (peakOld, std::abs (src->channels[0][(size_t) i]));
                peakNew = std::max (peakNew, std::abs (out->channels[0][(size_t) i]));
            }
            near (20.0f * std::log10 (peakNew / peakOld), -6.0f, 0.3f);
            same (out->numFrames - z1, 12000, "the trimmed zone");
            same (std::abs (out->channels[0].back()), 0.0f, "a cut end fades out");
        }

        section ("Save as a user sample: the WAV and library.json in the user folder, found by the library");
        {
            jung::SampleLibrary library;
            std::string error, id;
            auto src = load (*library.find ("factory:Bass/TwoTakes"), error);
            auto st = jung::editStateFrom (*src, true, -1);
            st.zones[0].gainDb = 3.0f;
            st.reach = 4.0f;
            auto out = jung::renderEdit (*src, st, {});
            check (jung::writeUserSample (*out, library.getUserRoot(), "Bass", "My Bass", 0.0, id, error), error);
            same (id, std::string ("user:Bass/My Bass"));
            check (fs::is_regular_file (userDir / "Bass/My Bass.wav"));
            check (! library.find (id).has_value(), "not before a rescan");
            library.rescanUser();
            const auto info = library.find (id);
            check (info.has_value());
            if (info)
            {
                check (info->roots == std::vector<int> { 36, 43 } && info->markers == out->markers && info->articulations == out->articulations);
                same (info->articulationReach, 4.0f);
                auto back = load (*info, error);
                check (back != nullptr && back->numFrames == out->numFrames);
                if (back != nullptr)
                    near (back->channels[0][1000], out->channels[0][1000], 1.0e-5f, "24-bit");
            }
            same (library.all().back().id, id, "user samples after the factory ones");
            same (jung::uniqueUserSampleName (library.getUserRoot(), "Bass", "My Bass"), std::string ("My Bass 2"));
            check (jung::state::isValidSampleId (id));
        }

        section ("The editor page: edits are heard at once, Save As makes a user sample, Revert / Done without saving go back");
        {
            TestJung p;
            p.set (jung::id::bass::mode, (float) (int) jung::VoiceMode::sample);
            p.engine.getSamples().setSampleSync (jung::SampleManager::bassSlot, "factory:Bass/TwoTakes");
            TestWindow w (p);
            auto& v = w->getSampleViewer();
            w->getBassPanel().getZonesButton().click();
            check (v.isVisible() && v.isBass());
            same (p.engine.auditionSlot.load(), jung::SampleManager::bassSlot, "keys audition while it is open");
            const auto* before = p.engine.getSamples().getForAudio (jung::SampleManager::bassSlot);
            v.selectZone (0);
            check (v.detectSelected());
            near (v.getState().zones[0].cents, -30.0f, 2.0f);
            check (v.hasUnsavedEdits());
            const auto* after = p.engine.getSamples().getForAudio (jung::SampleManager::bassSlot);
            check (after != before, "the voice plays the edit");
            same (p.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), std::string ("factory:Bass/TwoTakes"), "the ID is kept");
            check (v.splitSelected (v.getState().zones[0].start + 9600));
            same ((int) v.getState().zones.size(), 3);
            v.undo();
            same ((int) v.getState().zones.size(), 2, "undo");
            v.redo();
            same ((int) v.getState().zones.size(), 3, "redo");
            check (v.deleteSelected());
            same ((int) v.getState().zones.size(), 2);
            shot (*w, "sample_editor_bass_edited.png");
            std::string error;
            check (v.saveAs ("Tuned Takes", error), error);
            const auto newId = p.engine.getSamples().getSampleId (jung::SampleManager::bassSlot);
            same (newId, std::string ("user:Bass/Tuned Takes"));
            check (v.isVisible() && ! v.hasUnsavedEdits() && v.getSampleId() == newId, "open on the saved sample");
            check (v.canSave());
            // the sample menu lists it
            w->refreshNow();
            v.edit ([] (jung::EditState& s) { s.zones[0].gainDb = -3.0f; });
            check (v.save (error), error);
            check (! v.hasUnsavedEdits());
            v.edit ([] (jung::EditState& s) { s.zones[0].gainDb = -12.0f; });
            v.revert();
            check (! v.hasUnsavedEdits());
            near (v.getState().zones[0].gainDb, 0.0f, 0.01f, "the saved file has its gain inside: 0 dB from here");
            v.edit ([] (jung::EditState& s) { s.zones[0].gainDb = -12.0f; });
            v.close();
            same (p.engine.auditionSlot.load(), -1);
            p.engine.getSamples().waitUntilIdle (2000);
            same (p.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), newId);
        }

        section ("Audition: with the page open, keys play the sample, launch no pattern and load no preset; a key held before ends as it began");
        {
            constexpr int first = jung::JungEngine::firstTestNote;
            Transport head;
            head.bpm = 120.0;
            head.playing = false;
            TestJung p;
            p.transport = &head;
            p.set (jung::id::bass::mode, (float) (int) jung::VoiceMode::sample);
            p.engine.getSamples().setSampleSync (jung::SampleManager::bassSlot, "factory:Bass/TwoTakes");
            p.set (jung::id::varAmount, 0.0f);
            std::vector<jung::JungEngine::TriggerRecord> log;
            p.engine.testTriggerLog = &log;
            // a pattern key held before the page opens
            render (p, { { 0.0, 76 - first } }, 0.5);
            check (p.engine.playingPattern.load() >= 0);
            p.engine.auditionSlot.store (jung::SampleManager::bassSlot);
            const int presetBefore = p.engine.currentProgram();
            const int bassBefore = (int) p.engine.bassTriggers.load();
            log.clear();
            render (p, { { 0.1, 79 - first }, { 0.2, 62 - first }, { 0.3, 55 - first }, { 0.4, 55 - first, 0.0f },
                         { 0.6, 76 - first, 0.0f } }, 2.0, 512, false);
            p.engine.applyPendingPresetKey();
            same (p.engine.currentProgram(), presetBefore, "D3 (a preset key) loaded nothing");
            same ((int) (p.engine.bassTriggers.load() - (uint32_t) bassBefore), 3, "three keys, three bass notes");
            same (p.engine.auditionZone.load(), 1, "the key Logic calls G2 (MIDI 55) plays G2 (43), the G2 take (0.78.1: an octave down)");
            same (p.engine.playingPattern.load(), -1, "the pattern key held before stopped on its release");
            check (std::none_of (log.begin(), log.end(), [] (const auto& r) { return r.voice == 8; }), "the pattern's bass line rests meanwhile");
            p.engine.testTriggerLog = nullptr;
            p.engine.auditionSlot.store (-1);
            render (p, { { 0.0, 76 - first } }, 0.3, 512, false);
            check (p.engine.playingPattern.load() >= 0, "closed: keys play patterns again");
        }

        section ("Drums: the page edits the slices; keys from C1 play slice 1, 2, ...; an edit sets SLICES to Markers");
        {
            TestJung p;
            p.setVoice (7, jung::id::mode, (float) (int) jung::VoiceMode::sample);
            p.setVoice (7, jung::id::slices, (float) jung::sliceChoiceIndex (4));
            p.engine.getSamples().setSampleSync (7, "factory:Breaks/Four");
            TestWindow w (p);
            auto& v = w->getSampleViewer();
            check (v.open (7));
            same ((int) v.getState().zones.size(), 4, "SLICES 4: four equal parts");
            render (p, { { 0.1, 38 - jung::JungEngine::firstTestNote } }, 0.3);
            same (p.engine.auditionZone.load(), 2, "D1 = slice 3");
            v.selectZone (1);
            check (v.splitSelected (12000 + 6000));
            same ((int) v.getState().zones.size(), 5);
            same ((int) std::lround (p.getVoice (7, jung::id::slices)), jung::sliceChoiceIndex (-1), "Markers");
            const auto* d = p.engine.getSamples().getForAudio (7);
            check (d != nullptr && d->markers.size() == 5);
            shot (*w, "sample_editor_drum_edited.png");
            v.close();   // unsaved: back to the file and to SLICES 4
            p.engine.getSamples().waitUntilIdle (2000);
            same ((int) std::lround (p.getVoice (7, jung::id::slices)), jung::sliceChoiceIndex (4));
        }

        fs::remove_all (userDir, ec);
    }
};

//==============================================================================
// 0.77.0: bundles. Two "Macs" = two user sample folders; the factory library is the same.
struct BundleSuite final : Suite
{
    BundleSuite() : Suite ("Kit and preset bundles", "R12") {}

    void run() override
    {
        const auto lib = makeEditorLibrary();
        EnvScope sampleDir ("JUNG_SAMPLE_DIR", lib);
        EnvScope userSamples ("JUNG_USER_SAMPLE_DIR", jung::platform::env ("JUNG_USER_SAMPLE_DIR"));
        const auto tmp = tempFolder ("Bundles");
        const auto macA = tmp / "JungBundleMacA", macB = tmp / "JungBundleMacB";
        const auto kitFile = tmp / "Test Kit.jung", presetFile = tmp / "Test Preset.jung";
        // their own user kit and Groove folders (the other tests count what is in the shared ones)
        EnvScope kits ("JUNG_USER_KIT_DIR", tmp / "JungBundleKits");
        EnvScope grooveDir ("JUNG_USER_GROOVE_DIR", tmp / "JungBundleGrooves");
        std::error_code ec;

        // Mac A: a user bass sample (the 2-take bass, louder), a kit and a preset using it.
        setenv ("JUNG_USER_SAMPLE_DIR", macA.c_str(), 1);
        std::string error, id;
        std::vector<std::uint8_t> samplesBytes;
        float swingA = 0.0f;
        {
            jung::SampleLibrary library;
            auto src = load (*library.find ("factory:Bass/TwoTakes"), error);
            auto st = jung::editStateFrom (*src, true, -1);
            st.zones[0].gainDb = 4.0f;
            check (jung::writeUserSample (*jung::renderEdit (*src, st, {}), macA, "Bass", "Loud Takes", 0.0, id, error), error);
            samplesBytes = bytesOf (macA / "Bass/Loud Takes.wav");

            TestJung a;
            a.set (jung::id::bass::mode, (float) (int) jung::VoiceMode::sample);
            a.engine.getSamples().setSampleSync (jung::SampleManager::bassSlot, id);
            a.engine.getSamples().setSampleSync (0, "factory:Gone/Old Kick");   // a factory sample the other Mac lacks
            a.set (jung::id::bass::cutoff, 1234.0f);
            a.set (jung::id::swing, 0.6f);
            check (a.engine.selectFactoryGroove ("halftime"));
            swingA = a.get (jung::id::swing);
            check (a.engine.exportBundle (kitFile, false, error), error);
            check (a.engine.exportBundle (presetFile, true, error), error);
            check (fs::is_regular_file (kitFile) && fs::is_regular_file (presetFile));
            jung::zip::Reader zip;
            check (zip.open (kitFile));
            const auto names = zip.names();
            auto has = [&names] (const std::string& n) { return std::find (names.begin(), names.end(), n) != names.end(); };
            check (has ("manifest.json") && has ("samples/Bass/Loud Takes.wav"), "one file: the manifest and the user sample's audio");
        }

        section ("A kit to another Mac: its user sample installed, the kit saved and loaded");
        setenv ("JUNG_USER_SAMPLE_DIR", macB.c_str(), 1);
        {
            TestJung b;
            std::string report;
            const int kitsBefore = (int) jung::listUserKits().size();
            check (b.engine.importBundle (kitFile, report, error), error);
            note ("  " + report);
            check (fs::is_regular_file (macB / "Bass/Loud Takes.wav"));
            check (bytesOf (macB / "Bass/Loud Takes.wav") == samplesBytes, "the same bytes");
            same (b.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), id);
            check (b.engine.getLibrary().find (id).has_value() && b.engine.getLibrary().find (id)->roots.size() == 2, "its zones came along");
            same (b.get (jung::id::bass::cutoff), 1234.0f, "the kit's settings");
            same ((int) jung::listUserKits().size(), kitsBefore + 1, "saved as a user kit");
            check (jung::text::contains (report, "Gone/Old Kick"), "the missing factory sample is named");

            // Again: the sample is already there (no copy); then a different sample of that name: renamed
            std::string report2;
            check (b.engine.importBundle (kitFile, report2, error));
            check (jung::text::contains (report2, "already here"));
            check (! fs::exists (macB / "Bass/Loud Takes 2.wav"));
            jung::platform::writeText (macB / "Bass/Loud Takes.wav", "not the same");
            b.engine.rescanUserSamples();
            std::string report3;
            check (b.engine.importBundle (kitFile, report3, error), error);
            check (fs::is_regular_file (macB / "Bass/Loud Takes 2.wav"), "renamed, nothing overwritten");
            same (b.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), std::string ("user:Bass/Loud Takes 2"));
        }

        section ("A whole preset: Groove, kit and settings; this instance keeps its OUTPUTS and preset keys");
        fs::remove_all (macB, ec);
        {
            TestJung b;
            b.set (jung::id::outputMode, 1.0f);   // Multi here
            b.engine.setPresetForKey (0, 3);
            std::string report;
            check (b.engine.importBundle (presetFile, report, error), error);
            note ("  " + report);
            same (b.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), id);
            near (b.get (jung::id::swing), swingA, 0.001f);
            same (b.get (jung::id::bass::cutoff), 1234.0f);
            same (b.engine.getGrooves().getId(), std::string ("halftime"));
            same (b.get (jung::id::outputMode), 1.0f, "OUTPUTS kept");
            same (b.engine.getPresetForKey (0), 3, "the key table kept");
        }

        section ("Not a bundle: refused, nothing changed");
        {
            const auto junk = tmp / "junk.jung";
            jung::platform::writeText (junk, "hello");
            TestJung b;
            std::string report;
            check (! b.engine.importBundle (junk, report, error));
            check (jung::text::contains (error, "not a Jung"));
        }

        fs::remove_all (tmp, ec);
    }
};

//==============================================================================
// 0.89.0: zone scheme 2 (the owner's Sample Cutter): kinds, chord notes, held choice
struct ZoneSchemeSuite final : Suite
{
    ZoneSchemeSuite() : Suite ("Zone scheme 2 (Sample Cutter kinds)", "R15") {}

    // 8 zones, 0.4 s each, a sine at the root (the chord: both notes): E1 long, E1 vibrato, E1 short, A1 short, A1 long,
    // C2 fall, C2 harmonic, E2+B2 chord. Held choice vibrato.
    static void writePair (const fs::path& dir, const std::string& base, const std::string& held = "vibrato")
    {
        static constexpr int roots[8] { 28, 28, 28, 33, 33, 36, 36, 40 };
        const double rate = 48000.0;
        const int len = (int) (0.4 * rate);
        std::vector<std::vector<float>> b (1, std::vector<float> ((size_t) (8 * len)));
        for (int z = 0; z < 8; ++z)
            for (int i = 0; i < len; ++i)
            {
                const double t = i / rate, f = 440.0 * std::pow (2.0, (roots[z] - 69) / 12.0);
                double v = std::sin (twoPi * f * t);
                if (z == 7)
                    v = 0.5 * v + 0.5 * std::sin (twoPi * 440.0 * std::pow (2.0, (47 - 69) / 12.0) * t);
                b[0][(size_t) (z * len + i)] = (float) (0.5 * std::exp (-t * 3.0) * v);
            }
        writeTestWav (dir / (base + ".wav"), b, rate);
        jung::platform::writeText (dir / (base + ".json"),
            "{ \"file\": \"" + base + ".wav\", \"slices\": [0, 19200, 38400, 57600, 76800, 96000, 115200, 134400], "
            "\"roots\": [28, 28, 28, 33, 33, 36, 36, 40], \"articulations\": [0, 1, 0, 0, 1, 0, 0, 0], \"zoneScheme\": 2, "
            "\"kinds\": [\"long\", \"vibrato\", \"short\", \"short\", \"long\", \"fall\", \"harmonic\", \"chord\"], "
            "\"chordNotes\": [[], [], [], [], [], [], [], [40, 47]], \"heldChoice\": \"" + held + "\" }");
    }

    void run() override
    {
        const auto tmp = tempFolder ("ZoneScheme");
        const auto user = tmp / "JungZoneSchemeUser", src = tmp / "JungZoneSchemeSource";
        fs::create_directories (src);
        const auto lib = makeEditorLibrary();
        EnvScope sampleDir ("JUNG_SAMPLE_DIR", lib);
        EnvScope userSamples ("JUNG_USER_SAMPLE_DIR", user);
        writePair (src, "Kinds Test Multi");
        std::string error, id;
        std::vector<std::string> report;

        section ("A Sample Cutter pair imports as it is: the WAV's bytes, every field, named as the file");
        {
            fs::path j, w;
            check (jung::importer::isZonePair (src / "Kinds Test Multi.json", j, w));
            check (jung::importer::isZonePair (src / "Kinds Test Multi.wav", j, w), "the WAV with its .json beside it");
            check (! jung::importer::isZonePair (lib / "Bass/TwoTakes.wav", j, w), "an ordinary recording");
            check (jung::importer::importZonePair (src / "Kinds Test Multi.json", user, id, report, error), error);
            note ("  " + jung::text::join (report, " / "));
            same (id, std::string ("user:Bass/Kinds Test Multi"));
            const auto a = bytesOf (src / "Kinds Test Multi.wav");
            check (a == bytesOf (user / "Bass/Kinds Test Multi.wav"), "the WAV copied unchanged");
            std::string id2;
            check (jung::importer::importZonePair (src / "Kinds Test Multi.wav", user, id2, report, error), error);
            same (id2, std::string ("user:Bass/Kinds Test Multi 2"), "a second import gets \" 2\"");
            jung::platform::writeBytes (src / "Bad Multi.wav", a.data(), a.size());
            jung::platform::writeText (src / "Bad Multi.json", R"({ "file": "Bad Multi.wav", "slices": [0, 100], "roots": [28], "kinds": ["long", "short"] })");
            error = {};
            check (! jung::importer::importZonePair (src / "Bad Multi.json", user, id2, report, error)
                       && jung::text::contains (error, "one entry per zone"), error);
        }

        jung::SampleLibrary library (lib, user);
        const auto info = library.find (id);
        section ("library.json: zoneScheme, kinds, chordNotes and heldChoice are read");
        check (info.has_value());
        if (! info.has_value())
            return;
        same (info->zoneScheme, 2);
        check (info->kinds == std::vector<int> { 0, 2, 1, 1, 0, 3, 6, 7 }, "kinds");
        check (info->chordNotes.size() == 8 && info->chordNotes[7] == std::array<int, 2> { 40, 47 } && info->chordNotes[0][0] == -1, "chord notes");
        same ((int) info->heldChoice, (int) jung::zonekind::heldVibrato);

        auto data = load (*info, error);
        check (data != nullptr, error);
        if (data == nullptr)
            return;

        section ("The tags follow the kinds: held = a root's vibrato takes, else its long takes; specials never held");
        check (data->articulations == std::vector<int> { 0, 1, 0, 0, 1, 0, 0, 0 }, "E1: the vibrato, A1: the long take");

        section ("Picking by kind: held / short, the reach rule; fall, rise, slide, harmonic, chord never for ordinary notes");
        {
            using V = jung::BassVoice;
            same (V::pickZone (*data, 28.0f, true, 0), 1, "a held E1: its vibrato take");
            same (V::pickZone (*data, 28.0f, false, 0), 2, "a short E1: its short take");
            same (V::pickZone (*data, 33.0f, true, 0), 4, "a held A1: its long take (no vibrato there)");
            same (V::pickZone (*data, 33.0f, false, 0), 3);
            int specials = 0;
            for (int note = 16; note <= 72; ++note)
                for (int k = 0; k < 16; ++k)
                    for (bool held : { false, true })
                        specials += jung::zonekind::isSpecial (data->kinds[(size_t) V::pickZone (*data, (float) note, held, (int64_t) k * 64)]);
            same (specials, 0, "no ordinary note ever plays a fall, harmonic or chord zone");
            same (V::pickZone (*data, 36.0f, false, 0, jung::zonekind::fall), 5, "a note asking for a fall");
            same (V::pickZone (*data, 31.0f, true, 0, jung::zonekind::harmonic), 6, "the nearest harmonic, wherever it is");
            same (V::pickZone (*data, 41.0f, false, 0, jung::zonekind::chord), 7, "a chord");
            same (V::pickZone (*data, 33.0f, false, 0, jung::zonekind::slide), 3, "a kind the sample lacks: an ordinary note");
        }

        section ("heldChoice plain: held notes play the long takes");
        {
            auto plain = load (*info, error);
            plain->heldChoice = jung::zonekind::heldPlain;
            plain->articulations = jung::zonekind::heldTags (plain->roots, plain->kinds, plain->heldChoice);
            same (jung::BassVoice::pickZone (*plain, 28.0f, true, 0), 0, "E1: the long take");
        }

        section ("A sample without kinds picks exactly as before");
        {
            auto old = load (*library.find ("factory:Bass/TwoTakes"), error);
            check (old != nullptr && ! old->hasKinds());
            same (jung::BassVoice::pickZone (*old, 36.0f, false, 0), 0);
            same (jung::BassVoice::pickZone (*old, 42.0f, true, 0), 1, "held: the held take within reach");
            same (jung::BassVoice::pickZone (*old, 36.0f, true, 0), 0, "held but the held take 7 st away: the nearest");
            same (jung::BassVoice::pickZone (*old, 36.0f, false, 0, jung::zonekind::chord), 0, "a kind asked of a sample without kinds: ignored");
        }

        section ("The sample editor's save keeps every field; a changed kind and held choice are written, tags following");
        {
            auto st = jung::editStateFrom (*data, true, -1);
            check (st.zones.size() == 8 && st.zones[7].kind == jung::zonekind::chord && st.zones[7].chord == std::array<int, 2> { 40, 47 });
            std::string copyId;
            check (jung::writeUserSample (*jung::renderEdit (*data, st, {}), user, "Bass", "Kinds Copy", 0.0, copyId, error), error);
            st.zones[2].kind = jung::zonekind::vibrato;   // the E1 short becomes a vibrato
            st.heldChoice = jung::zonekind::heldPlain;
            std::string editedId;
            check (jung::writeUserSample (*jung::renderEdit (*data, st, {}), user, "Bass", "Kinds Edited", 0.0, editedId, error), error);
            library.rescanUser();
            const auto copy = library.find (copyId), edited = library.find (editedId);
            check (copy.has_value() && copy->kinds == info->kinds && copy->chordNotes == info->chordNotes
                       && copy->heldChoice == info->heldChoice && copy->zoneScheme == 2, "the copy");
            check (edited.has_value() && edited->kinds[2] == jung::zonekind::vibrato && edited->heldChoice == jung::zonekind::heldPlain, "the edit");
            if (edited.has_value())
            {
                auto e = load (*edited, error);
                check (e->articulations == std::vector<int> { 1, 0, 0, 0, 1, 0, 0, 0 }, "plain: E1 and A1 hold their long takes");
            }
        }

        section ("A kit bundle carries the fields to another Mac");
        {
            const auto bundleFile = tmp / "Kinds Kit.jung";
            EnvScope kits ("JUNG_USER_KIT_DIR", tmp / "JungZoneSchemeKits");
            {
                TestJung a;
                a.set (jung::id::bass::mode, (float) (int) jung::VoiceMode::sample);
                a.engine.getSamples().setSampleSync (jung::SampleManager::bassSlot, id);
                check (a.engine.exportBundle (bundleFile, false, error), error);
            }
            const auto macB = tmp / "JungZoneSchemeMacB";
            setenv ("JUNG_USER_SAMPLE_DIR", macB.c_str(), 1);
            {
                TestJung b;
                std::string rep;
                check (b.engine.importBundle (bundleFile, rep, error), error);
                const auto got = b.engine.getLibrary().find (id);
                check (got.has_value() && got->kinds == info->kinds && got->chordNotes == info->chordNotes && got->heldChoice == info->heldChoice
                           && got->zoneScheme == 2, "the fields arrived");
            }
            setenv ("JUNG_USER_SAMPLE_DIR", user.c_str(), 1);
        }

        section ("The Groove lane \"Bk\": a note asks for a kind; the model keeps it; a bad character is an error");
        {
            const std::string json = R"({ "id": "k", "name": "K", "resolution": 8, "patterns": [
                { "name": "One", "bars": 1, "lanes": { "B": "x-x-x-x-", "Bn": "1.1.5.1.", "Bk": "..f.c.h." } },
                { "name": "Two", "bars": 1, "lanes": { "B": "x-x-x-x-", "Bk": "5.4.m.M." } } ] })";
            const auto g = jung::parseGroove (json, error);
            check (g != nullptr, error);
            if (g != nullptr)
            {
                const auto& b = g->patterns[0].bass;
                check (b.size() == 4 && b[0].kind == -1 && b[1].kind == jung::zonekind::fall && b[2].kind == jung::zonekind::chord
                           && b[3].kind == jung::zonekind::harmonic, "kinds per note");
                const auto& c = g->patterns[1].bass;   // 0.91.0: a chord's interval
                check (c.size() == 4 && c[0].chordInterval == 7 && c[1].chordInterval == 5 && c[2].chordInterval == 3 && c[3].chordInterval == 4
                           && c[0].kind == jung::zonekind::chord && b[2].chordInterval == 0, "5 4 m M = fifth, fourth, minor, major third; c = any");
            }
            auto model = jung::GrooveModel::fromJson (json, error);
            check (model.has_value(), error);
            if (model.has_value())
            {
                same (model->bassNoteAt (0, 0, 2).kind, (int) jung::zonekind::fall);
                auto n = model->bassNoteAt (0, 0, 6);
                n.kind = jung::zonekind::rise;
                model->setBassNote (0, 0, n);
                const auto back = jung::parseGroove (model->toJson(), error);
                check (back != nullptr && back->patterns[0].bass[3].kind == jung::zonekind::rise && back->patterns[0].bass[2].kind == jung::zonekind::chord,
                       "written and read back");
                check (back != nullptr && back->patterns[1].bass[2].chordInterval == 3, "an interval written and read back");
            }
            std::string e2;
            check (jung::parseGroove (R"({ "id": "k", "name": "K", "resolution": 8, "patterns": [
                { "name": "One", "bars": 1, "lanes": { "B": "x-x-x-x-", "Bk": "..z....." } } ] })", e2) == nullptr
                       && jung::text::contains (e2, "Bk"), e2);
        }

        section ("The sample editor shows a scheme-2 sample's kinds: KIND and HELD menus in place of the tag menu");
        {
            TestJung p;
            p.set (jung::id::bass::mode, (float) (int) jung::VoiceMode::sample);
            p.engine.getSamples().setSampleSync (jung::SampleManager::bassSlot, id);
            TestWindow w (p);
            auto& v = w->getSampleViewer();
            w->getBassPanel().getZonesButton().click();
            check (v.isVisible() && v.kinded());
            check (v.getKindBox().isVisible() && v.getHeldChoiceBox().isVisible(), "KIND and HELD shown");
            v.selectZone (7);
            same (v.getKindBox().getSelectedId(), jung::zonekind::chord + 1, "the chord's kind");
            same (v.mapFor (28, true).kind, (int) jung::zonekind::vibrato, "the map: a held E1 plays a vibrato take");
            same (v.mapFor (28, false).kind, (int) jung::zonekind::shortNote);
            shot (*w, "sample_editor_kinds.png");
            v.selectZone (2);
            v.getKindBox().setSelectedId (jung::zonekind::vibrato + 1, true);   // the E1 short -> vibrato
            same (v.getState().zones[2].kind, (int) jung::zonekind::vibrato, "a kind changed in the menu");
            v.getHeldChoiceBox().setSelectedId (jung::zonekind::heldPlain + 1, true);
            same (v.getState().heldChoice, (int) jung::zonekind::heldPlain);
            same (v.mapFor (28, true).kind, (int) jung::zonekind::longNote, "plain: a held E1 plays the long take");
            const auto* playing = p.engine.getSamples().getForAudio (jung::SampleManager::bassSlot);
            check (playing != nullptr && playing->kinds.size() == 8 && playing->kinds[2] == jung::zonekind::vibrato
                       && playing->heldChoice == jung::zonekind::heldPlain, "the voice plays the edit, kinds and all");
        }

        section ("The owner's real Sample Cutter files (when present in Downloads): imported, every zone reachable");
        for (const auto* rel : { "Jazz Bass Mostly Bridge Fingers Cut Notes/Jazz Bass Mostly Bridge Fingers Multi.json",
                                 "Fretless 5 Flats Extra Cut Notes/Fretless 5 Flats Extra Multi.json" })
        {
            const auto f = jung::platform::home() / "Downloads" / rel;
            if (! fs::is_regular_file (f))
            {
                note ("  (not here: " + std::string (rel) + ")");
                continue;
            }
            std::string rid;
            std::vector<std::string> rrep;
            check (jung::importer::importZonePair (f, user, rid, rrep, error), error);
            note ("  " + jung::text::join (rrep, " / "));
            library.rescanUser();
            const auto ri = library.find (rid);
            check (ri.has_value() && ri->kinds.size() == ri->markers.size() && ri->zoneScheme == 2, rid);
            if (! ri.has_value())
                continue;
            auto rd = load (*ri, error);
            check (rd != nullptr, error);
            if (rd == nullptr)
                continue;
            // the last zone (past 128 in the fretless) is chosen for its own root and kind
            const int last = (int) rd->markers.size() - 1;
            const int k = rd->kinds[(size_t) last];
            const int z = jung::BassVoice::pickZone (*rd, (float) rd->roots[(size_t) last], rd->articulations[(size_t) last] == 1, 0,
                                                     jung::zonekind::isSpecial (k) ? k : -1);
            same (rd->roots[(size_t) z], rd->roots[(size_t) last], "zone " + std::to_string (last + 1) + " is reachable");
            int specials = 0;
            for (int note = 28; note <= 64; ++note)
                for (bool held : { false, true })
                    specials += jung::zonekind::isSpecial (rd->kinds[(size_t) jung::BassVoice::pickZone (*rd, (float) note, held, 0)]);
            same (specials, 0, "ordinary notes: never a special kind");
        }

        section ("0.90.0: Pushy's bass is the owner's \"Fretless 5 Flats Extra\"; its Groove asks for slides, chords and harmonics");
        {
            same (str (jung::factoryKitBass ("pushy").sample), std::string ("factory:Bass/Bass Fretless Flats Extra"));
            same (str (jung::factoryKitBass ("acoustic").sample), std::string ("factory:Bass/Bass Fretless Flats Multi Steady"), "the Acoustic kit unchanged");
            std::string e;
            const auto g = jung::parseGroove (jung::findFactoryGroove ("pushy")->json, e);
            check (g != nullptr, e);
            int slides = 0, chords = 0, harmonics = 0;
            for (int set = -1; g != nullptr && set < (int) g->otherMeters.size(); ++set)
                for (int pi = 0; pi < jung::numPatterns; ++pi)
                {
                    const auto& pat = g->patternSet (set)[(size_t) pi];
                    const double beat = 4.0 / pat.denominator;
                    for (const auto& b : pat.bass)
                    {
                        if (b.kind == jung::zonekind::slide)
                        {
                            ++slides;
                            check (b.length >= beat - 1.0e-6, "a slide note lasts a beat or more (the slide starts 0.17-0.43 s in)");
                        }
                        if (b.kind == jung::zonekind::chord)
                        {
                            ++chords;
                            check (pi >= 4 && pi <= 7 && b.layer == 0, "chords only on the choruses' written notes");
                            same (b.chordInterval, 7, "0.91.0: the choruses' double stops are fifths");
                        }
                        if (b.kind == jung::zonekind::harmonic)
                        {
                            ++harmonics;
                            check (b.layer == 1 && b.octave == 2, "harmonics only on the mod wheel's pops, two octaves up");
                        }
                    }
                }
            note ("  Pushy, every meter: " + std::to_string (slides) + " slides, " + std::to_string (chords) + " chords, "
                  + std::to_string (harmonics) + " harmonics");
            check (slides >= 40 && chords >= 16 && harmonics >= 50);

            // 0.96.0: Produce asks the Fodera bridge recording for slides and double stops the same way (no harmonics: the
            // recording has one, D4). A slide note is never followed straight by a written glide (S / s).
            {
                const auto pg = jung::parseGroove (jung::findFactoryGroove ("produce")->json, e);
                check (pg != nullptr, e);
                int pSlides = 0, pChords = 0;
                for (int set = -1; pg != nullptr && set < (int) pg->otherMeters.size(); ++set)
                    for (int pi = 0; pi < jung::numPatterns; ++pi)
                    {
                        const auto& pat = pg->patternSet (set)[(size_t) pi];
                        const double beat = 4.0 / pat.denominator;
                        for (size_t k = 0; k < pat.bass.size(); ++k)
                        {
                            const auto& b = pat.bass[k];
                            check (b.kind != jung::zonekind::harmonic && b.kind != jung::zonekind::rise && b.kind != jung::zonekind::fall);
                            if (b.kind == jung::zonekind::slide)
                            {
                                ++pSlides;
                                check (b.length >= beat - 1.0e-6 && b.layer == 0, "Produce: a slide note lasts a beat or more");
                                for (size_t m = k + 1; m < pat.bass.size(); ++m)
                                    if (pat.bass[m].layer == 0 && pat.bass[m].pos > b.pos + 1.0e-6)
                                    {
                                        check (! pat.bass[m].glide, std::string (pat.name) + ": a slide note followed by a glide");
                                        break;
                                    }
                            }
                            if (b.kind == jung::zonekind::chord)
                            {
                                ++pChords;
                                check (pi >= 4 && pi <= 7 && b.layer == 0 && b.chordInterval == 7, "Produce: fifths on the choruses' downbeats");
                            }
                        }
                    }
                note ("  Produce, every meter: " + std::to_string (pSlides) + " slides, " + std::to_string (pChords) + " chords");
                check (pSlides >= 40 && pChords == 20);
            }

            // 0.97.0: Produce II - the Produce kit over a Groove from the owner's Brand X MIDI transcription
            {
                const auto& pr = jung::factoryPresets()[(size_t) jung::presetIndex ("Produce")];
                same (str (pr.groove), std::string ("produce2"));
                same (str (pr.kit), std::string ("produce"), "the Produce drums and the Fodera bridge bass");
                same (str (jung::factoryBassKitForKit (pr.kit)), std::string ("bass-fretless-fodera-bridge"));
                const auto g2 = jung::parseGroove (jung::findFactoryGroove ("produce2")->json, e);
                check (g2 != nullptr, e);
                if (g2 != nullptr)
                {
                    same (g2->bpm, 125.0);
                    // 0.98.0: Verse 1 is the record's bars 12-15 (root A; the transcription's octave slips folded back)
                    const auto& v1 = g2->patterns[0];
                    same (v1.bars, 4);
                    std::vector<std::pair<int, int>> got;   // (16th, MIDI note)
                    for (const auto& b : v1.bass)
                        if (b.layer == 0)
                            got.push_back ({ (int) std::lround (b.pos * 4.0), jung::bassNoteFor (b, 9, v1.bassScale, v1.bassLow) });
                    const std::vector<std::pair<int, int>> want {
                        { 0, 33 }, { 4, 31 }, { 6, 33 }, { 8, 33 }, { 10, 33 }, { 13, 39 }, { 14, 39 }, { 15, 39 },   // bar 12
                        { 16, 33 }, { 19, 31 }, { 20, 31 }, { 21, 33 }, { 23, 38 }, { 26, 43 },                       // bar 13
                        { 32, 33 }, { 35, 31 }, { 38, 33 }, { 42, 33 }, { 45, 39 }, { 46, 39 }, { 47, 38 },           // bar 14
                        { 48, 33 }, { 51, 31 }, { 54, 33 }, { 57, 38 } };                                              // bar 15
                    check (got == want, "Verse 1 plays the record's bass line");
                    // 0.98.0: the verses keep playing: every beat has a drum (but verse 4's last bar, its fill), every bar
                    // a snare backbeat on 2 and 4 (4/4)
                    for (int pi = 0; pi < 4; ++pi)
                    {
                        const auto& pat = g2->patterns[(size_t) pi];
                        for (int bar = 0; bar < pat.bars; ++bar)
                            for (int beatN = 0; beatN < 4; ++beatN)
                            {
                                const double at = bar * 4.0 + beatN;
                                bool any = false, snare = false;
                                for (const auto& st : pat.steps)
                                    if (st.layer == 0 && st.pos >= at - 1.0e-6 && st.pos < at + 1.0 - 1.0e-6)
                                    {
                                        any = true;
                                        snare = snare || (st.voice == 1 && std::abs (st.pos - at) < 1.0e-6);
                                    }
                                check (any, std::string (pat.name) + ": no empty beat");
                                if (beatN % 2 == 1 && ! (pi == 3 && bar == 3 && beatN == 3))   // verse 4 ends in its tom fill
                                    check (snare, std::string (pat.name) + ": the backbeat");
                            }
                    }
                    for (int set = -1; set < (int) g2->otherMeters.size(); ++set)
                    {
                        double verseNotes = 0, verseBars = 0, chorusNotes = 0, chorusBars = 0;
                        for (int pi = 0; pi < jung::numPatterns; ++pi)
                        {
                            const auto& pat = g2->patternSet (set)[(size_t) pi];
                            const double beat = 4.0 / pat.denominator;
                            bool ride = false;
                            for (const auto& st : pat.steps)
                                ride = ride || (st.voice == 6 && st.layer == 0);
                            int notes = 0;
                            for (const auto& b : pat.bass)
                            {
                                notes += b.layer == 0 ? 1 : 0;
                                if (b.kind == jung::zonekind::slide)
                                    check (b.length >= beat - 1.0e-6 && b.layer == 0, "Produce II: a slide lasts a beat or more");
                                if (b.kind == jung::zonekind::chord)
                                    check (pi >= 4 && pi <= 7 && b.chordInterval == 7, "Produce II: fifths only in the choruses");
                                check (b.kind == -1 || b.kind == jung::zonekind::slide || b.kind == jung::zonekind::chord);
                            }
                            if (pi < 4)
                            {
                                check (pat.bass.size() >= 2 && pat.bass[1].pos > 0.7 && pat.bass[1].pos < 1.05,
                                       "Produce II: every verse opens with the figure's A then G");
                                verseNotes += notes; verseBars += pat.bars;
                            }
                            else if (pi < 8)
                            {
                                check (ride, std::string (pat.name) + ": a chorus has a ride");
                                chorusNotes += notes; chorusBars += pat.bars;
                            }
                        }
                        note ("  Produce II set " + std::to_string (set) + ": bass notes per bar, verses "
                              + jung::text::fixed (verseNotes / verseBars, 1) + ", choruses " + jung::text::fixed (chorusNotes / chorusBars, 1));
                        check (chorusNotes / chorusBars > verseNotes / verseBars + 3.0, "Produce II: the choruses' lines are busier");
                    }
                }
            }

            // 0.100.0: Pushy II - the Pushy drums and the Fodera bridge bass over the owner's Squarepusher MIDI transcription
            {
                const auto& pr = jung::factoryPresets()[(size_t) jung::presetIndex ("Pushy")];
                same (str (pr.groove), std::string ("pushy2"));
                same (str (pr.kit), std::string ("pushy2"));
                same (str (jung::factoryBassKitForKit (pr.kit)), std::string ("bass-fretless-fodera-bridge"));
                const auto* kit = jung::findFactoryKit ("pushy2");
                const auto* pushy = jung::findFactoryKit ("pushy");
                check (kit != nullptr && pushy != nullptr);
                if (kit != nullptr && pushy != nullptr)
                {
                    for (int v = 0; v < 7; ++v)
                        same (str (kit->voices[(size_t) v].sample), str (pushy->voices[(size_t) v].sample), "the Pushy drums");
                    same (str (kit->voices[7].sample), std::string ("factory:Breaks/Drum Break Hihat Funky 3"));
                }
                const auto pg = jung::parseGroove (jung::findFactoryGroove ("pushy2")->json, e);
                check (pg != nullptr, e);
                if (pg != nullptr)
                {
                    same (pg->bpm, 167.0);
                    // Verse 1's first bar is the record's bar 17 (root E): E2 E2 E2, E1, E2, E2, then the tritone A#1
                    const auto& v1 = pg->patterns[0];
                    std::vector<std::pair<int, int>> got;
                    for (const auto& b : v1.bass)
                        if (b.layer == 0 && b.pos < 4.0 - 1.0e-6)
                            got.push_back ({ (int) std::lround (b.pos * 4.0), jung::bassNoteFor (b, 4, v1.bassScale, v1.bassLow) });
                    const std::vector<std::pair<int, int>> want { { 0, 40 }, { 2, 40 }, { 3, 40 }, { 5, 28 }, { 7, 29 }, { 8, 40 },
                                                                  { 10, 40 }, { 12, 34 } };
                    check (got == want, "Verse 1 plays the record's bass figure");
                    for (int set = -1; set < (int) pg->otherMeters.size(); ++set)
                    {
                        int rollBreaks = 0;
                        for (int pi = 0; pi < jung::numPatterns; ++pi)
                        {
                            const auto& pat = pg->patternSet (set)[(size_t) pi];
                            const double beat = 4.0 / pat.denominator;
                            bool ride = false;
                            for (const auto& st : pat.steps)
                                ride = ride || (st.voice == 6 && st.layer == 0);
                            if (pi >= 4 && pi < 8)
                                check (ride, std::string (pat.name) + ": a chorus has a ride");
                            if (pi < 8)   // a snare on every bar's backbeat (beat 2)
                                for (int bar = 0; bar < pat.bars; ++bar)
                                {
                                    bool snare = false;
                                    for (const auto& st : pat.steps)
                                        snare = snare || (st.voice == 1 && st.layer == 0 && std::abs (st.pos - (bar * pat.numerator * beat + beat)) < 1.0e-6);
                                    check (snare, std::string (pat.name) + ": the backbeat");
                                }
                            if (pi >= 8)   // a roll: four 16ths in a row on the snare or the roll snare
                            {
                                std::set<long> at;
                                for (const auto& st : pat.steps)
                                    if ((st.voice == 1 || st.voice == 5) && st.layer == 0)
                                        at.insert (std::lround (st.pos * 4.0));
                                bool roll = false;
                                for (long x : at)
                                    roll = roll || (at.count (x + 1) && at.count (x + 2) && at.count (x + 3));
                                rollBreaks += roll ? 1 : 0;
                            }
                            for (const auto& b : pat.bass)
                                if (b.kind == jung::zonekind::slide)
                                    check (b.length >= beat - 1.0e-6, "Pushy II: a slide lasts a beat or more");
                        }
                        check (rollBreaks >= 3, "Pushy II: rolls in at least three breaks");
                    }
                }
            }

            // the sample itself (the factory library with the owner's files)
            const auto flib = tempFolder ("JungFretlessExtraLibrary");
            std::string log;
            jung::writeFactoryLibrary (flib, log, fs::path (JUNG_IMPORTED_DIR));
            jung::SampleLibrary fl (flib, fs::path());
            const auto fi = fl.find ("factory:Bass/Bass Fretless Flats Extra");
            check (fi.has_value(), log);
            // 0.92.0: the owner's Fodera fretless (Sample Cutter's zone file, slides whole); 0.95.0: Produce plays the bridge
            // recording (1.2.0: the neck one, a bass kit no preset played, is no longer built; its old id means the bridge's)
            same (str (jung::factoryKitBass ("produce").sample), std::string ("factory:Bass/Bass Fretless Fodera Bridge"));
            same (str (jung::factoryKitBass ("produce").fallback), std::string ("factory:Bass/Bass Fretless Flats Multi Steady"));
            check (jung::findFactoryBassKit ("bass-fretless-fodera") == jung::findFactoryBassKit ("bass-fretless-fodera-bridge"),
                   "the neck Fodera's old bass kit id finds the bridge's");
            check (! fl.find ("factory:Bass/Bass Fretless Fodera").has_value(), "the neck Fodera is not built");
            if (const auto fb = fl.find ("factory:Bass/Bass Fretless Fodera Bridge"); check (fb.has_value(), log), fb.has_value())
            {
                std::map<int, int> count;
                for (int k : fb->kinds)
                    ++count[k];
                // 1.2.0: 40 takes no Groove reaches left out (21 long beside a vibrato take, 18 chords not a fifth, the harmonic)
                check (fb->roots.size() == 67 && count[jung::zonekind::slide] == 15 && count[jung::zonekind::vibrato] == 14
                           && count[jung::zonekind::chord] == 8 && count[jung::zonekind::longNote] == 8 && count[jung::zonekind::shortNote] == 22
                           && count[jung::zonekind::harmonic] == 0,
                       "Fodera Bridge: 67 zones (8 long, 22 short, 14 vibrato, 15 slides, 8 fifths)");
                std::string fe;
                if (auto fd = load (*fb, fe); check (fd != nullptr, fe), fd != nullptr)
                    for (int note = 28; note <= 63; ++note)   // Produce's lines: E1..D4
                        for (bool held : { false, true })
                        {
                            const int z = jung::BassVoice::pickZone (*fd, (float) note, held, 0);
                            check (! jung::zonekind::isSpecial (fd->kinds[(size_t) z]), "an ordinary note never plays a special take");
                            check (std::abs (fd->roots[(size_t) z] - note) <= 2, "Fodera Bridge: " + std::to_string (note) + " within 2 semitones of a take");
                        }
            }
            if (fi.has_value())
            {
                std::map<int, int> count;
                for (int k : fi->kinds)
                    ++count[k];
                // 1.2.0: 40 takes no Groove reaches left out (15 long beside a vibrato take, 24 chords not a fifth, the rise)
                check (fi->roots.size() == 124 && count[jung::zonekind::slide] == 18 && count[jung::zonekind::chord] == 9
                           && count[jung::zonekind::harmonic] == 4 && count[jung::zonekind::rise] == 0 && count[jung::zonekind::longNote] == 9
                           && fi->heldChoice == jung::zonekind::heldVibrato,
                       "124 zones: 18 whole slides, 9 fifths, 4 harmonics, 9 long takes");
                auto fd = load (*fi, e);
                check (fd != nullptr, e);
                if (fd != nullptr)
                {
                    const int z = jung::BassVoice::pickZone (*fd, 40.0f, true, 0, jung::zonekind::slide);
                    same (fd->kinds[(size_t) z], (int) jung::zonekind::slide, "an E2 asking for a slide gets one");
                    const int c = jung::BassVoice::pickZone (*fd, 45.0f, false, 0, jung::zonekind::chord);
                    same (fd->kinds[(size_t) c], (int) jung::zonekind::chord);
                    // 0.91.0: a chord of one interval, for every note Pushy's choruses ask (E2..D#3, an octave up); 1.2.0: fifths only
                    // (the only interval a factory Groove asks for)
                    for (int note = 40; note <= 51; ++note)
                        for (int iv : { 7 })
                        {
                            const int f = jung::BassVoice::pickZone (*fd, (float) note, false, 0, jung::zonekind::chord, iv);
                            check (fd->kinds[(size_t) f] == jung::zonekind::chord && fd->chordNotes[(size_t) f][1] - fd->chordNotes[(size_t) f][0] == iv,
                                   "note " + std::to_string (note) + " asking for a " + std::to_string (iv) + "-semitone chord gets one");
                        }
                }
            }
            std::error_code ec;
            fs::remove_all (flib, ec);
        }

        std::error_code ec;
        fs::remove_all (tmp, ec);
    }
};

//==============================================================================
// 0.78.0: importing the user's recordings (phase 3).
using Channels = std::vector<std::vector<float>>;

// A plucked string: a few harmonics, a fast decay, starting at `at` seconds.
void pluck (Channels& b, double rate, double at, double seconds, double midi, float amp)
{
    const double hz = 440.0 * std::pow (2.0, (midi - 69.0) / 12.0);
    const int a = (int) (at * rate), n = (int) (seconds * rate);
    for (int i = 0; i < n && a + i < (int) b[0].size(); ++i)
    {
        const double t = i / rate, w = twoPi * hz * t;
        const double env = std::min (1.0, t / 0.002) * std::exp (-t * 2.5) * (i > n - 480 ? (n - i) / 480.0 : 1.0);
        const double v = env * (std::sin (w) + 0.5 * std::sin (2 * w) + 0.25 * std::sin (3 * w)) / 1.75;
        for (auto& c : b)
            c[(size_t) (a + i)] += (float) (amp * v);
    }
}

float noise (std::mt19937& rng) { return std::uniform_real_distribution<float> (-1.0f, 1.0f) (rng); }

void hit (Channels& b, double rate, double at, float amp, std::mt19937& rng)
{
    const int a = (int) (at * rate);
    for (int i = 0; i < (int) (0.25 * rate) && a + i < (int) b[0].size(); ++i)
    {
        const double t = i / rate;
        const double v = std::exp (-t * 28.0) * (0.6 * std::sin (twoPi * 180.0 * t) + 0.4 * noise (rng));
        for (auto& c : b)
            c[(size_t) (a + i)] += (float) (amp * v);
    }
}

struct ImportSuite final : Suite
{
    ImportSuite() : Suite ("Importing recordings", "R12") {}

    void run() override
    {
        const auto tmp = tempFolder ("JungImportTest");
        const auto user = tmp / "User Samples";
        const double rate = 44100.0;

        // A bass recording: E1 short, A1 long and 20 cents sharp, a click (no pitch), D2 short; quiet noise between.
        Channels bass (2, std::vector<float> ((size_t) (3.6 * rate)));
        std::mt19937 rng (5);
        for (size_t i = 0; i < bass[0].size(); ++i)
            for (auto& c : bass)
                c[i] = 0.0001f * noise (rng);
        pluck (bass, rate, 0.30, 0.40, 28.0, 0.3f);
        pluck (bass, rate, 0.90, 1.10, 33.2, 0.8f);
        for (int i = 0; i < 300; ++i)   // a click at 2.3 s
            for (auto& c : bass)
                c[(size_t) ((int) (2.3 * rate) + i)] += 0.6f * noise (rng) * (1.0f - i / 300.0f);
        pluck (bass, rate, 2.80, 0.35, 38.0, 0.5f);
        writeTestWav (tmp / "My Fretless.wav", bass, rate);

        Channels loop (1, std::vector<float> ((size_t) (1.5 * rate)));
        for (int k = 0; k < 4; ++k)
            hit (loop, rate, 0.1 + 0.3 * k, k == 0 ? 0.9f : 0.5f, rng);
        writeTestWav (tmp / "Loop.wav", loop, rate);
        Channels one (1, std::vector<float> ((size_t) (1.0 * rate)));
        hit (one, rate, 0.2, 0.4f, rng);
        writeTestWav (tmp / "Snare.wav", one, rate);

        section ("Bass: every note found, tuned, tagged short / held, levels matched; a sound with no pitch is left out");
        {
            std::string id, error;
            std::vector<std::string> report;
            check (jung::importer::importFile (tmp / "My Fretless.wav", true, user, id, report, error), error);
            note ("  " + jung::text::join (report, " | "));
            same (id, std::string ("user:Bass/My Fretless"));
            check (jung::text::contains (jung::text::join (report, " "), "left out"), "the click");
            jung::SampleLibrary library (fs::path(), user);
            const auto info = library.find (id);
            check (info.has_value());
            if (! info)
                return;
            check (info->roots == std::vector<int> { 28, 33, 38 }, "roots");
            check (info->articulations == std::vector<int> { 0, 1, 0 }, "the long note is for held notes");
            auto d = load (*info, error);
            check (d != nullptr);
            if (d == nullptr)
                return;
            float pk = 0.0f;
            for (float v : d->channels[0])
                pk = std::max (pk, std::abs (v));
            near (20.0f * std::log10 (pk), -1.0f, 0.2f, "-1 dBFS");
            std::vector<double> levels;
            for (int z = 0; z < 3; ++z)
            {
                int a = 0, b = 0;
                d->region (-1, z, a, b);
                const double hz = jung::pitch::yin (d->channel (0), a + (int) (0.05 * rate), (int) (0.25 * rate), rate, 25.0, 1000.0).hz;
                near (69.0 + 12.0 * std::log2 (hz / 440.0), (double) info->roots[(size_t) z], 0.06, "in tune: zone " + std::to_string (z + 1));
                double sum = 0.0;
                for (int i = a; i < a + (int) (0.3 * rate); ++i)
                    sum += d->channels[0][(size_t) i] * d->channels[0][(size_t) i];
                levels.push_back (10.0 * std::log10 (sum / (0.3 * rate)));
                // starts just before its attack: the first sample over -30 dB of the take within 4 ms
                float zp = 0.0f;
                for (int i = a; i < a + (int) (0.1 * rate); ++i)
                    zp = std::max (zp, std::abs (d->channels[0][(size_t) i]));
                int first = a;
                while (std::abs (d->channels[0][(size_t) first]) < zp * 0.0316f)
                    ++first;
                check (first - a <= (int) (0.004 * rate), "zone " + std::to_string (z + 1) + " starts at its attack");
            }
            near (levels[0], levels[1], 1.5, "levels matched");
            near (levels[2], levels[1], 1.5, "levels matched");
        }

        section ("Drums: a loop gets a slice at every hit (contiguous); one hit is trimmed");
        {
            std::string id, error;
            std::vector<std::string> report;
            check (jung::importer::importFile (tmp / "Loop.wav", false, user, id, report, error), error);
            same (id, std::string ("user:Breaks/Loop"));
            jung::SampleLibrary library (fs::path(), user);
            auto info = library.find (id);
            check (info.has_value() && info->markers.size() == 4, "4 slices");
            if (info && info->markers.size() == 4)
                for (int k = 1; k < 4; ++k)
                    near ((info->markers[(size_t) k] - info->markers[0]) / rate, 0.3 * k, 0.004, "the hits 0.3 s apart");

            check (jung::importer::importFile (tmp / "Snare.wav", false, user, id, report, error), error);
            same (id, std::string ("user:Drums/Snare"));
            library.rescanUser();
            info = library.find (id);
            auto d = info ? load (*info, error) : nullptr;
            check (d != nullptr && info->markers.empty(), "one hit: no slices");
            if (d != nullptr)
            {
                check (d->numFrames < (int) (0.3 * rate), "the silence before and after is gone");
                int first = 0;
                while (std::abs (d->channels[0][(size_t) first]) < 0.03f)
                    ++first;
                check (first <= (int) (0.004 * rate), "it starts at the hit");
            }

            std::string again;
            check (jung::importer::importFile (tmp / "Snare.wav", false, user, again, report, error));
            same (again, std::string ("user:Drums/Snare 2"), "a second import gets its own name");
        }

        section ("From the window: the voice gets the imported sample and the sample editor opens on it");
        {
            EnvScope userSamples ("JUNG_USER_SAMPLE_DIR", tmp / "Window");
            TestJung p;
            TestWindow w (p);
            std::vector<std::string> report;
            std::string error;
            check (w->importAudioFrom (tmp / "My Fretless.wav", jung::SampleManager::bassSlot, report, error), error);
            same (p.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), std::string ("user:Bass/My Fretless"));
            same ((int) p.get (jung::id::bass::mode), (int) jung::VoiceMode::sample);
            check (w->getSampleViewer().isVisible() && w->getSampleViewer().isBass());
            same ((int) w->getSampleViewer().getZones().size(), 3);
            shot (*w, "sample_import_bass.png");
            w->getSampleViewer().close();
            check (w->importAudioFrom (tmp / "Loop.wav", 7, report, error), error);
            same ((int) std::lround (p.getVoice (7, jung::id::slices)), jung::sliceChoiceIndex (-1), "a loop plays its slices");
            w->getSampleViewer().close();
            check (w->importAudioFrom (tmp / "Snare.wav", 1, report, error), error);
            same ((int) std::lround (p.getVoice (1, jung::id::slices)), jung::sliceChoiceIndex (0), "one hit plays whole");
            check (! w->importAudioFrom (tmp / "missing.wav", 1, report, error));
        }
        std::error_code ec;
        fs::remove_all (tmp, ec);
    }
};

SampleEditorSuite sampleEditorSuite;
BundleSuite bundleSuite;
ZoneSchemeSuite zoneSchemeSuite;
ImportSuite importSuite;
} // namespace
