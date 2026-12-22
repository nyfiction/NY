// 0.93.0 bass kits and IMPORT SAMPLES; 0.79.0 two keyboards (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/BassKits.h"
#include "../../Source/Engine/ZoneKinds.h"
#include "../../Source/KeyboardRoles.h"
#include "../../Source/KitStore.h"
#include "../../Source/Presets.h"
#include "../../Source/Samples/Importer.h"
#include "../../Source/State.h"
#include "../../Source/StateXml.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"
#include <SampleCore/Json.h>
#include <SampleCore/Zones.h>

#include <chrono>
#include <cstdlib>
#include <numbers>
#include <set>
#include <thread>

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
    fs::create_directories (file.parent_path(), ec);   // this test may run before the guide's own (a fresh build folder)
    fs::remove (file, ec);
    jung::kit::snapshot (c, file, 2.0f);
}

// A plucked string (the import test's): a few harmonics, a fast decay, starting at `at` seconds.
void pluck (std::vector<std::vector<float>>& b, double rate, double at, double seconds, double midi, float amp)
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

bool isInside (const fs::path& file, const fs::path& folder)
{
    const auto rel = fs::weakly_canonical (file).lexically_relative (fs::weakly_canonical (folder));
    return ! rel.empty() && *rel.begin() != "..";
}

// A song's root attribute removed (a song saved before it existed)
void removeAttribute (jung::xml::Element& e, std::string_view name)
{
    std::erase_if (e.attributes, [name] (const auto& a) { return a.first == name; });
}

//==============================================================================
// 0.93.0: bass kits (a drum kit points to its bass kit) and IMPORT SAMPLES (a bass recording through SampleCore)
struct BassKitSuite final : Suite
{
    BassKitSuite() : Suite ("Bass kits and IMPORT SAMPLES", "R16") {}

    static std::string bassJson (const TestJung& p) { return samplecore::json::toText (p.engine.captureBass()); }
    static std::string drumsJson (const TestJung& p)
    {
        const auto v = p.engine.captureKit (false);
        auto drums = samplecore::json::Value::list();
        for (size_t i = 0; i < v.size() && i < (size_t) jung::numVoices; ++i)
            drums.add (v.at (i));
        return samplecore::json::toText (drums);
    }

    void run() override
    {
        const auto tmp = tempFolder ("JungBassKitTest");
        EnvScope userSamples ("JUNG_USER_SAMPLE_DIR", tmp / "User Samples");
        EnvScope userKits ("JUNG_USER_KIT_DIR", tmp / "User Kits");
        EnvScope userBassKits ("JUNG_USER_BASS_KIT_DIR", tmp / "User Bass Kits");

        section ("Factory bass kits: every factory drum kit points to one, which is exactly that kit's bass; ids unique");
        {
            std::set<std::string> ids;
            for (const auto& b : jung::factoryBassKits())
            {
                check (ids.insert (b.id).second, b.id);
                check (jung::text::startsWith (b.id, "bass-"));
            }
            for (const auto& k : jung::factoryKits())
            {
                const auto* b = jung::findFactoryBassKit (str (jung::factoryBassKitForKit (k.id)));
                check (b != nullptr, std::string ("a bass kit for ") + k.id);
                if (b == nullptr)
                    continue;
                const auto x = jung::factoryKitBass (k.id), y = jung::factoryBassKitPreset (*b);
                auto text = [] (const jung::VoicePreset& v)
                {
                    std::string s = std::string (v.sample != nullptr ? v.sample : "-") + "|" + (v.fallback != nullptr ? v.fallback : "-");
                    for (const auto& [n, val] : v.settings)
                        s += std::string ("|") + n + "=" + jung::text::fixed (val, 4);
                    return s;
                };
                same (text (y), text (x), std::string ("the bass kit is the kit's own bass: ") + k.id);
            }
        }

        section ("0.98.0: a preset's own bass settings (Produce -16 dB, Produce II -14 dB on the same kit)");
        {
            TestJung p;
            auto level = [&p] { return p.get ("bass_level"); };
            p.engine.applyPreset (jung::presetIndex ("Fretless Fusion"), true);
            near (level(), -16.0f, 0.01f);
            check (! p.engine.isBassKitEdited());
#if JUNG_LOCAL_PRESETS
            p.engine.applyPreset (jung::presetIndex ("Produce"), true);
            near (level(), -14.0f, 0.01f);
            check (! p.engine.isBassKitEdited(), "the preset's level counts as its bass kit");
#endif
            same (p.engine.getBassKitId(), std::string ("bass-fretless-fodera-bridge"));
            check (p.engine.applyBassKit (""));
            near (level(), -16.0f, 0.01f, "the kit's own bass: the kit's level");
        }

        section ("0.103.0: the Fusion / Jungle bass balance (Pushy -1, Pushy II -2, Shuffle Jungle +2 dB vs before)");
        {
            TestJung p;
            for (auto [name, db] : { std::pair { "Flats Push", -15.8f },
#if JUNG_LOCAL_PRESETS
                                     std::pair { "Pushy", -16.5f },
#endif
                                     std::pair { "Shuffle Jungle", -13.2f },
                                     std::pair { "Classic Jungle", -15.2f }, std::pair { "Fretless Fusion", -16.0f } })
            {
                p.engine.applyPreset (jung::presetIndex (name), true);
                near (p.get ("bass_level"), db, 0.01f, name);
                check (! p.engine.isBassKitEdited(), name);
            }
        }

        section ("A drum kit applies its bass kit; a bass kit changes only the bass; \"Kit's own bass\" goes back");
        {
            TestJung p, q;
            check (p.engine.applyKit ("pushy", true));
            same (p.engine.getBassKitId(), std::string ("bass-fretless-flats-extra"));
            same (p.engine.getKitBassKitId(), std::string ("bass-fretless-flats-extra"));
            check (! p.engine.isBassKitEdited() && ! p.engine.isKitEdited());
            const auto drums = drumsJson (p), ownBass = bassJson (p);
            check (p.engine.applyBassKit ("bass-reese"));
            check (q.engine.applyKit ("classic", true));
            same (bassJson (p), bassJson (q), "the Reese, as the Classic kit has it");
            same (drumsJson (p), drums, "the drums untouched");
            check (! p.engine.isKitEdited(), "the drum kit is not edited by a bass change");
            same (p.engine.getKitId(), std::string ("pushy"));
            same (p.engine.getKitBassKitId(), std::string ("bass-fretless-flats-extra"), "the kit still points to its own");
            check (p.engine.applyBassKit ({}));
            same (p.engine.getBassKitId(), std::string ("bass-fretless-flats-extra"));
            same (bassJson (p), ownBass, "back to the kit's own bass");
            p.set (jung::id::bass::level, -6.0f);
            check (p.engine.isBassKitEdited());
            check (! p.engine.applyBassKit ("bass-nonsense"));
            // a preset applies its kit's bass kit
            p.engine.selectProgram (jung::presetIndex ("Fretless Fusion"));
            same (p.engine.getBassKitId(), std::string ("bass-fretless-fodera-bridge"));
            check (! p.engine.isBassKitEdited());
        }

        section ("User bass kits: save, apply in another instance, delete; a user kit points to its bass kit unless the bass was edited");
        {
            TestJung p, q;
            p.engine.applyKit ("classic", true);
            p.engine.applyBassKit ("bass-upright-jazz");
            p.set (jung::id::bass::level, -9.0f);
            const int rev = p.engine.userBassKitRevision.load();
            std::string error;
            const auto id = p.engine.saveBassKitAs ("My Upright", error);
            same (id, std::string ("user-bass-my-upright"), error);
            same (p.engine.getBassKitId(), id);
            check (! p.engine.isBassKitEdited() && p.engine.userBassKitRevision.load() > rev);
            same (p.engine.saveBassKitAs ("My Upright", error), std::string ("user-bass-my-upright-2"), "unique ids");
            p.engine.deleteBassKit ("user-bass-my-upright-2");
            check (p.engine.applyBassKit (id));
            q.engine.applyKit ("synth", true);
            check (q.engine.applyBassKit (id));
            same (bassJson (q), bassJson (p), "the same bass in another instance");
            near (q.get (jung::id::bass::level), -9.0f, 0.01f);

            const auto kit = p.engine.saveKitAs ("Kit With Upright", error);
            check (! kit.empty(), error);
            bool found = false;
            for (const auto& k : jung::listUserKits())
                if (k.id == kit)
                {
                    found = true;
                    same (k.bassKit, id, "the kit file points to the bass kit");
                }
            check (found);
            TestJung r;
            check (r.engine.applyKit (kit, true));
            same (r.engine.getBassKitId(), id);
            same (r.engine.getKitBassKitId(), id);
            same (bassJson (r), bassJson (p));

            p.set (jung::id::bass::level, -8.0f);   // edited: the kit keeps its own saved bass
            const auto kit2 = p.engine.saveKitAs ("Kit Own Bass", error);
            TestJung s;
            s.engine.applyKit ("synth", true);
            check (s.engine.applyKit (kit2, true));
            same (s.engine.getBassKitId(), std::string(), "no pointer: its own saved bass");
            near (s.get (jung::id::bass::level), -8.0f, 0.01f);
            s.engine.applyBassKit ("bass-reese");
            check (s.engine.applyBassKit ({}), "Kit's own bass for a user kit without a pointer");
            near (s.get (jung::id::bass::level), -8.0f, 0.01f);

            check (p.engine.deleteBassKit (id));
            for (const auto& b : jung::listUserBassKits())
                check (b.id != id, "deleted");
            check (! p.engine.deleteBassKit ("bass-reese"), "factory bass kits can't be deleted");
        }

        section ("Songs keep the bass kit; a song from before 0.93.0 gets its kit's");
        {
            TestJung p;
            p.engine.applyKit ("pushy", true);
            p.engine.applyBassKit ("bass-wobble");
            const auto blob = p.saveState();
            TestJung q;
            q.loadState (blob);
            same (q.engine.getBassKitId(), std::string ("bass-wobble"));
            same (q.engine.getKitBassKitId(), std::string ("bass-fretless-flats-extra"));
            check (! q.engine.isBassKitEdited());
            auto old = jung::xml::fromBinary (blob.data(), blob.size());
            check (old.has_value());
            if (old)
            {
                removeAttribute (*old, "bassKit");
                removeAttribute (*old, "kitBassKit");
                TestJung r;
                r.loadState (jung::xml::toBinary (*old));
                same (r.engine.getKitBassKitId(), std::string ("bass-fretless-flats-extra"), "from the song's kit");
                same (r.engine.getBassKitId(), std::string ("bass-fretless-flats-extra"));
            }
        }

        // A recording: E1 short, A1 long, C2 long, D2 short (plucks with harmonics), quiet noise between.
        const double rate = 44100.0;
        std::vector<std::vector<float>> rec (2, std::vector<float> ((size_t) (4.6 * rate)));
        std::mt19937 rng (9);
        std::uniform_real_distribution<float> noise (-1.0f, 1.0f);
        for (size_t i = 0; i < rec[0].size(); ++i)
            for (auto& c : rec)
                c[i] = 0.0001f * noise (rng);
        pluck (rec, rate, 0.30, 0.40, 28.0, 0.5f);
        pluck (rec, rate, 0.90, 1.20, 33.0, 0.7f);
        pluck (rec, rate, 2.30, 1.20, 36.0, 0.6f);
        pluck (rec, rate, 3.80, 0.35, 38.0, 0.5f);
        const auto recFile = tmp / "Test Fretless Samples.wav";
        writeTestWav (recFile, rec, rate);

        section ("IMPORT SAMPLES: the window's BASS KIT row; a recording analysed, auditioned, Cancel puts the bass back");
        {
            TestJung p;
            p.engine.applyKit ("classic", true);
            TestWindow w (p);
            w->selectVoice (0);
            check (w->getKitBox().isVisible() && ! w->getBassKitBox().isVisible() && ! w->getImportButton().isVisible(),
                   "drums: " + std::to_string ((int) w->getKitBox().isVisible()) + std::to_string ((int) w->getBassKitBox().isVisible())
                       + std::to_string ((int) w->getImportButton().isVisible()));
            w->selectVoice (jung::numVoices);
            check (! w->getKitBox().isVisible() && w->getBassKitBox().isVisible() && w->getImportButton().isVisible(),
                   "the bass selected: the BASS KIT row and IMPORT SAMPLES");
            same (w->getBassKitBox().getText(), std::string ("Reese"));
            const auto before = bassJson (p);
            const auto beforeId = p.engine.getSamples().getSampleId (jung::SampleManager::bassSlot);
            w->openImportPanel();   // what IMPORT SAMPLES does
            auto& panel = w->getImportPanel();
            check (panel.isVisible());
            std::string error;
            check (panel.loadNow (recFile, error), error);
            note ("  " + jung::text::replaced (panel.getSummaryText(), "\n", " | "));
            check (jung::text::contains (panel.getSummaryText(), "4 takes used"), panel.getSummaryText());
            check (p.engine.isImportPreviewing() && p.engine.auditionSlot.load() == jung::SampleManager::bassSlot, "keys audition the zones");
            same ((int) p.get (jung::id::bass::mode), (int) jung::VoiceMode::sample);
            if (! outputFolder().empty())
            {
                jung::window::JungWindow::shownLibraryPath = "/Library/Application Support/NY/Jung/Samples";   // a guide picture: never the temp path
                w->refreshNow();
                shot (*w, "guide/import_samples.png");
                jung::window::JungWindow::shownLibraryPath = {};
            }
            panel.close();
            check (! p.engine.isImportPreviewing() && p.engine.auditionSlot.load() == -1);
            same (bassJson (p), before, "Cancel: the bass as it was");
            same (p.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), beforeId);
            same (p.engine.getBassKitId(), std::string ("bass-reese"));
        }

        section ("IMPORT SAMPLES: Import writes one user sample (zone scheme 2) and a new user bass kit, applied");
        {
            TestJung p;
            p.engine.applyKit ("classic", true);
            TestWindow w (p);
            w->selectVoice (jung::numVoices);
            w->openImportPanel();
            auto& panel = w->getImportPanel();
            std::string error, id;
            check (panel.loadNow (recFile, error), error);
            check (panel.importNow ("Test Fretless", id, error), error);
            same (id, std::string ("user-bass-test-fretless"));
            same (p.engine.getBassKitId(), id);
            check (! p.engine.isImportPreviewing() && p.engine.auditionSlot.load() == -1);
            const auto sampleId = p.engine.getSamples().getSampleId (jung::SampleManager::bassSlot);
            same (sampleId, std::string ("user:Bass/Test Fretless"));
            check (p.engine.getSamples().getStatus (jung::SampleManager::bassSlot) == jung::SampleManager::Status::ok);
            same ((int) p.get (jung::id::bass::mode), (int) jung::VoiceMode::sample);
            const auto info = p.engine.getLibrary().find (sampleId);
            check (info.has_value());
            if (info)
            {
                check (info->roots == std::vector<int> { 28, 33, 36, 38 }, "roots");
                same (info->zoneScheme, 2);
                check (info->kinds == std::vector<int> { jung::zonekind::shortNote, jung::zonekind::longNote, jung::zonekind::longNote,
                                                         jung::zonekind::shortNote }, "kinds");
                check (isInside (info->file, tmp / "User Samples"), "in Jung's own folder");
            }
            bool listed = false;
            for (const auto& b : jung::listUserBassKits())
                listed = listed || b.id == id;
            check (listed);
            if (! outputFolder().empty())
            {
                w->getImportPanel().close();
                shot (*w, "bass_kit_row.png");
            }
            std::string again;
            check (panel.loadNow (recFile, error) && panel.importNow ("Test Fretless", again, error), error);
            same (again, std::string ("user-bass-test-fretless-2"));
            same (p.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), std::string ("user:Bass/Test Fretless 2"), "a unique sample name");
            // the pattern plays it: a bass key, then the sound on the bass
            const auto out = render (p, { { 0.0, 40 - jung::JungEngine::firstTestNote } }, 1.0);
            check (peak (out, 0, 2) > 0.01f, "the imported bass sounds");
        }

        section ("IMPORT SAMPLES: a Sample Cutter zone file is taken as it is (no analysis) and becomes a bass kit");
        {
            jung::importer::BassRecording r;
            std::string error;
            check (jung::importer::analyseBassRecording (recFile, r, error), error);
            const auto pairWav = tmp / "Cutter/Pair Multi.wav";
            fs::create_directories (pairWav.parent_path());
            check (samplecore::writeZoneFile (r.zones, pairWav, samplecore::HeldChoice::vibratoElseLongPlain, 24, false, error), error);
            TestJung p;
            p.engine.applyKit ("classic", true);
            TestWindow w (p);
            w->openImportPanel();
            w->getImportPanel().load (fs::path (pairWav).replace_extension ("json"));
            check (! w->getImportPanel().isVisible(), "done at once");
            same (p.engine.getBassKitId(), std::string ("user-bass-pair-multi"));
            same (p.engine.getSamples().getSampleId (jung::SampleManager::bassSlot), std::string ("user:Bass/Pair Multi"));
            check (bytesOf (pairWav) == bytesOf (tmp / "User Samples/Bass/Pair Multi.wav"), "the audio copied unchanged");
        }

        section ("IMPORT SAMPLES on the owner's Boutique recording (when present): the same zones as Sample Cutter wrote");
        {
            const auto recording = jung::platform::home() / "Downloads/Fretless Fodera Samples.wav";
            const auto json = fs::path (JUNG_IMPORTED_DIR) / "Bass Fretless Fodera Multi (source).json";
            if (! fs::is_regular_file (recording))
                note ("  (not on this Mac: skipped)");
            else
            {
                jung::importer::BassRecording r;
                std::string error;
                const auto t0 = std::chrono::steady_clock::now();
                check (jung::importer::analyseBassRecording (recording, r, error), error);
                note ("  " + jung::text::fixed (std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count(), 1) + " s: "
                      + jung::text::join (r.summary, " | "));
                std::string text;
                jung::platform::readText (json, text);
                const auto v = samplecore::json::parse (text);
                std::vector<int> roots, kinds;
                if (v)
                {
                    for (const auto& x : v->get ("roots").items())
                        roots.push_back (x.asInt());
                    for (const auto& x : v->get ("kinds").items())
                        kinds.push_back (jung::zonekind::fromName (x.text()));
                }
                check (r.zones.roots == roots && r.zones.kinds == kinds, "115 zones, the same roots and kinds");
            }
        }

        std::error_code ec;
        fs::remove_all (tmp, ec);
    }
};

//==============================================================================
// 0.79.0: two keyboards: a second one loads presets; told apart by channel, identified by device while unknown.
struct TwoKeyboardSuite final : Suite
{
    TwoKeyboardSuite() : Suite ("Two keyboards", "R13") {}

    static void send (TestJung& p, const Midi& midi)
    {
        int channels = 2;
        for (int b = 1; b < jung::numOutputBuses; ++b)
            if (p.busEnabled (b))
                channels += 2;
        Audio block (channels, 256);
        p.process (block, midi);
    }
    static void noteOn (TestJung& p, int note, int channel) { Midi m; m.noteOn (channel, note, 0.8f, 0); send (p, m); }
    static void noteOff (TestJung& p, int note, int channel) { Midi m; m.noteOff (channel, note, 0); send (p, m); }
    // a note from a device: what the device listener sees, then Logic's copy
    static void played (TestJung& p, const std::string& device, int note, int channel)
    {
        p.engine.testDeviceNote (device, note, channel, jung::JungEngine::nowMs() - 5.0);
        noteOn (p, note, channel);
        noteOff (p, note, channel);
        p.engine.updateKeyboards();
    }
    static void make (TestJung& p, Transport& head)
    {
        head.bpm = 120.0;
        head.playing = false;
        p.transport = &head;
        p.engine.allowDeviceListening = false;
        p.prepare (48000.0, 256);
        p.engine.setSecondKeyboard (true);
    }

    void run() override
    {
        section ("Roles: the first keyboard is the main one, the next the preset one; channels; a clash; swap");
        {
            jung::KeyboardRoles r;
            check (r.needsListening() && r.routingMask() == 0);
            auto c = r.observe ("Test Keys 12", 2, "Pushy");
            check (c.has_value() && c->title == "Main Keyboard");
            check (! r.observe ("Test Keys 12", 3, "Pushy").has_value(), "more channels of the main one: no card");
            c = r.observe ("Test Pads", 16, "Pushy");
            check (c.has_value() && c->title == "Preset Keyboard" && jung::text::contains (c->subtitle, "channel 16") && jung::text::contains (c->subtitle, "Pushy"));
            same ((int) r.routingMask(), (int) jung::KeyboardRoles::bit (16));
            check (! r.needsListening());
            check (! r.observe ("Third", 5, "Pushy").has_value(), "a third keyboard is ignored");
            c = r.observe ("Test Keys 12", 16, "Pushy");
            check (c.has_value() && c->title == "Same Channel!", "both on channel 16");
            same ((int) r.routingMask(), 0, "a clash routes nothing");
            const auto s = r.swap();
            check (s.title == "Keyboards Swapped");
            check (r.mainDevice == "Test Pads" && r.presetDevice == "Test Keys 12" && r.needsListening() && r.routingMask() == 0);
        }

        section ("The preset keyboard's list (0.80.0): from C2, every preset in the menu's order, category by category; below C2 nothing");
        {
            TestJung p;
            const int n = (int) jung::factoryPresets().size();
            same (p.engine.numPresetKeyboardKeys(), n);
            int k = 0;
            for (const auto& g : jung::presetGroups())
                for (const auto* name : g.presets)
                    same (p.engine.presetForPresetKeyboardNote (48 + k++), jung::presetIndex (name), name);
            same (k, n, "every preset is in a group");
            same (p.engine.presetForPresetKeyboardNote (48), jung::presetIndex ("Big Apple"), "C2 = Funk's first");
            same (p.engine.presetForPresetKeyboardNote (47), -1, "below C2: nothing");
            same (p.engine.presetForPresetKeyboardNote (48 + n), -1, "past the list: nothing");
            // a preset on one key only; a song keeps the list; an older song gets the default from its own main table
            const int was0 = p.engine.getPresetForKey2 (0);
            p.engine.setPresetForKey2 (0, p.engine.getPresetForKey2 (5));
            same (p.engine.getPresetForKey2 (5), was0, "swapped");
            const auto song = p.saveState();
            TestJung q;
            q.loadState (song);
            for (int key = 0; key < n; ++key)
                same (q.engine.getPresetForKey2 (key), p.engine.getPresetForKey2 (key));
            auto tree = jung::xml::fromBinary (song.data(), song.size());
            check (tree.has_value());
            if (tree)
            {
                tree->removeChildren ("PRESETKEYS2");
                TestJung r;
                r.loadState (jung::xml::toBinary (*tree));
                same (r.engine.getPresetForKey2 (0), jung::presetIndex ("Big Apple"), "a song without it: the default");
            }
        }

        section ("0.84.0: a pattern on the main keyboard, then a key on the second: the second is the PRESET keyboard");
        {
            // (1) Logic re-sends the main keyboard's notes on channel 1 (its MIDI Out Channel), the device sent channel 3:
            //     matched by note; the second keyboard on channel 1 too = a clash, said so
            {
                Transport head;
                TestJung p;
                make (p, head);
                p.engine.testDeviceNote ("Test Keys 12", 76, 3, jung::JungEngine::nowMs() - 5.0);
                noteOn (p, 76, 1);
                p.engine.updateKeyboards();
                same (p.engine.getKeyboardRoles().mainDevice, std::string ("Test Keys 12"), "matched on another channel");
                noteOff (p, 76, 1);
                played (p, "Test Pads Mini", 62, 1);
                same (p.engine.getKeyboardRoles().presetDevice, std::string ("Test Pads Mini"));
                same (p.engine.getKeyboardRoles().mainDevice, std::string ("Test Keys 12"));
                const auto cards = p.engine.takeKeyboardCards();
                check (! cards.empty() && cards.back().title == "Same Channel!");
            }
            // (2) Logic's copy first, the device's 50 ms later: still matched
            {
                Transport head;
                TestJung p;
                make (p, head);
                noteOn (p, 76, 2);
                p.engine.updateKeyboards();
                check (p.engine.getKeyboardRoles().mainDevice.empty());
                p.engine.testDeviceNote ("Test Keys 12", 76, 2, jung::JungEngine::nowMs() + 50.0);
                p.engine.updateKeyboards();
                same (p.engine.getKeyboardRoles().mainDevice, std::string ("Test Keys 12"), "Logic's note waited");
                noteOff (p, 76, 2);
            }
            // (3) the main keyboard never seen as a device (the user's report): its pattern note still counts, so the
            //     keyboard seen next, on another channel, is the preset keyboard, not the main one
            {
                Transport head;
                TestJung p;
                make (p, head);
                noteOn (p, 76, 2);   // a pattern key: plays, no device note
                check (p.engine.playingPattern.load() >= 0 || p.engine.pendingPattern.load() >= 0, "the pattern plays");
                noteOff (p, 76, 2);
                p.engine.updateKeyboards();
                std::this_thread::sleep_for (std::chrono::milliseconds (750));
                p.engine.updateKeyboards();
                played (p, "Test Pads Mini", 62, 1);
                same (p.engine.getKeyboardRoles().presetDevice, std::string ("Test Pads Mini"), "the second keyboard loads presets");
                check (p.engine.getKeyboardRoles().mainDevice != "Test Pads Mini", "not announced as the main keyboard");
                const auto cards = p.engine.takeKeyboardCards();
                check (cards.size() == 1 && cards[0].title == "Preset Keyboard", cards.empty() ? "no card" : cards[0].title);
                noteOn (p, 49, 1);   // the preset keyboard's C#2 loads its list's second preset
                p.engine.applyPendingPresetKey();
                same (p.engine.currentProgram(), p.engine.getPresetForKey2 (1));
                noteOff (p, 49, 1);
                noteOn (p, 77, 2);   // the main keyboard still plays patterns
                check (p.engine.playingPattern.load() >= 0 || p.engine.pendingPattern.load() >= 0, "main: a pattern");
                noteOff (p, 77, 2);
            }
        }

        section ("Through the plugin: identified by device, then routed by channel; the main C3-B3 silent; off = as before");
        {
            Transport head;
            TestJung p;
            make (p, head);
            noteOn (p, 30, 2);   // Logic's copy with no device note: identifies nothing
            p.engine.updateKeyboards();
            check (p.engine.getKeyboardRoles().mainDevice.empty());
            played (p, "Test Keys 12", 76, 2);
            same (p.engine.getKeyboardRoles().mainDevice, std::string ("Test Keys 12"));
            played (p, "Test Pads Mini", 62, 1);
            same (p.engine.getKeyboardRoles().presetDevice, std::string ("Test Pads Mini"));
            const auto cards = p.engine.takeKeyboardCards();
            check (cards.size() == 2 && cards[0].title == "Main Keyboard" && cards[1].title == "Preset Keyboard");

            noteOn (p, 49, 1);   // the preset keyboard's C#2: its list's second key
            p.engine.applyPendingPresetKey();
            const int loaded = p.engine.getPresetForKey2 (1);
            same (p.engine.currentProgram(), loaded);
            noteOff (p, 49, 1);
            noteOn (p, 47, 1);   // below C2: nothing
            p.engine.applyPendingPresetKey();
            same (p.engine.currentProgram(), loaded, "below C2: nothing");
            noteOff (p, 47, 1);
            noteOn (p, 60, 2);   // the main keyboard's C3 (a preset key with SWITCHING on): nothing
            p.engine.applyPendingPresetKey();
            same (p.engine.currentProgram(), loaded, "the main keyboard's preset keys do nothing");
            noteOff (p, 60, 2);
            noteOn (p, 76, 2);   // the main keyboard still plays patterns
            check (p.engine.playingPattern.load() >= 0 || p.engine.pendingPattern.load() >= 0, "main: a pattern");
            noteOff (p, 76, 2);

            // the song keeps it: a new instance routes channel 1 at once, without listening
            const auto song = p.saveState();
            TestJung q;
            q.engine.allowDeviceListening = false;
            q.prepare (48000.0, 256);
            q.loadState (song);
            check (q.engine.isSecondKeyboardOn());
            same (q.engine.getKeyboardRoles().presetDevice, std::string ("Test Pads Mini"));
            noteOn (q, 62, 1);
            q.engine.applyPendingPresetKey();
            same (q.engine.currentProgram(), q.engine.presetForPresetKeyboardNote (62));

            // off: the main keyboard's C3 loads presets again (SWITCHING), channel 1 is an ordinary keyboard
            p.engine.setSecondKeyboard (false);
            noteOn (p, 60, 2);
            p.engine.applyPendingPresetKey();
            same (p.engine.currentProgram(), p.engine.getPresetForKey (0), "off: SWITCHING as before");
            noteOff (p, 60, 2);

            // swap: roles change, channels are learnt again (until then nothing loads presets)
            p.engine.setSecondKeyboard (true);
            p.engine.swapKeyboards();
            check (p.engine.getKeyboardRoles().presetDevice == "Test Keys 12");
            const int before = p.engine.currentProgram();
            noteOn (p, 50, 1);
            p.engine.applyPendingPresetKey();
            same (p.engine.currentProgram(), before, "channels unknown after a swap: no preset");
            noteOff (p, 50, 1);
            played (p, "Test Keys 12", 63, 2);
            played (p, "Test Pads Mini", 64, 1);
            same ((int) p.engine.getKeyboardRoles().routingMask(), (int) jung::KeyboardRoles::bit (2));
        }

        section ("0.79.1: a key pressed before its keyboard was recognised still stops its pattern (1st on, Logic stopped)");
        {
            Transport head;
            TestJung p;
            head.bpm = 120.0;
            head.playing = false;
            p.transport = &head;
            p.engine.allowDeviceListening = false;
            p.prepare (48000.0, 256);
            p.set (jung::id::endOnOne, 1.0f);
            p.engine.setSecondKeyboard (true);
            played (p, "Test Keys 12", 30, 2);              // the main keyboard is known
            p.engine.testDeviceNote ("Test Pads Mini", 76, 1, jung::JungEngine::nowMs() - 5.0);
            noteOn (p, 76, 1);                              // the preset keyboard's first key, a pattern key: a pattern starts
            render (p, {}, 0.2, 512, false);
            check (p.engine.playingPattern.load() >= 0 || p.engine.pendingPattern.load() >= 0, "a pattern from the unknown keyboard");
            p.engine.updateKeyboards();                     // ... now recognised: channel 1 loads presets
            same ((int) p.engine.getKeyboardRoles().routingMask(), (int) jung::KeyboardRoles::bit (1));
            noteOff (p, 76, 1);                             // its release must still reach the pattern
            render (p, {}, 3.0, 512, false);                // to the next bar's beat 1 (the 1st ending), and after
            same (p.engine.playingPattern.load(), -1, "the pattern stopped");
            // the other way: a press taken by KBD 2, then KBD 2 off before the release: the release stays with KBD 2
            noteOn (p, 64, 2);                              // the main keyboard's E3: nothing while KBD 2 is on
            p.engine.setSecondKeyboard (false);
            noteOff (p, 64, 2);
            render (p, {}, 0.5, 512, false);
            same (p.engine.playingPattern.load(), -1);
        }

        section ("A song from before: off, roles unknown; a preset bundle doesn't bring another Mac's keyboards");
        {
            TestJung p;
            const auto tree = jung::state::build (p.params, jung::state::Content {});
            TestJung q;
            q.loadState (jung::xml::toBinary (tree));
            check (! q.engine.isSecondKeyboardOn() && q.engine.getKeyboardRoles().mainDevice.empty());
        }

        section ("KBD 2 in the window: a click turns it on and off, a long press swaps");
        {
            TestJung p;
            p.engine.allowDeviceListening = false;
            TestWindow w (p);
            auto& b = w->getKeyboardsButton();
            check (b.isShowing() || b.isVisible());
            check (b.onShortPress != nullptr && b.onLongPress != nullptr, "both presses do something");
            if (b.onShortPress == nullptr || b.onLongPress == nullptr)
                return;
            b.onShortPress();
            check (p.engine.isSecondKeyboardOn());
            w->refreshNow();
            b.onLongPress();
            check (p.engine.takeKeyboardCards().empty(), "the window showed the swap's card at once");
            b.onShortPress();
            check (! p.engine.isSecondKeyboardOn());
            // 0.79.1: Edit shows the preset keyboard's list while KBD 2 is on, the main table otherwise
            p.engine.setSecondKeyboard (true);
            w->getPresetKeysPanel().open();
            check (w->getPresetKeysPanel().showsPresetKeyboard());
            check (w->getPresetKeysPanel().getKeyBox (p.engine.numPresetKeyboardKeys() - 1).isVisible(), "a row per preset");
            const int third = p.engine.getPresetForKey2 (3);
            w->getPresetKeysPanel().getKeyBox (0).setSelectedId (third + 2, true);   // what choosing does
            same (p.engine.getPresetForKey2 (0), third);
            w->getPresetKeysPanel().close();
            p.engine.setSecondKeyboard (false);
            w->getPresetKeysPanel().open();
            check (! w->getPresetKeysPanel().showsPresetKeyboard() && ! w->getPresetKeysPanel().getKeyBox (12).isVisible());
            if (! outputFolder().empty())
            {
                p.engine.setSecondKeyboard (true);
                w->getPresetKeysPanel().open();
                shot (*w, "jung_gui_preset_keyboard.png");
            }
        }
    }
};

BassKitSuite bassKitSuite;
TwoKeyboardSuite twoKeyboardSuite;
} // namespace
