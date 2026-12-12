// M8: the full state; M9b: the Groove model, Groove editing and user Grooves (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/State.h"
#include "../../Source/StateXml.h"
#include "../../Source/Seq/GrooveModel.h"
#include "../../Source/Seq/VariationState.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"

#include <atomic>
#include <chrono>
#include <thread>

using namespace jungtest;

namespace
{
constexpr int patternKeyVoice = 72 - jung::JungEngine::firstTestNote;   // Hit.voice that sends note 72 (C4, 0.29.0)

using Bytes = std::vector<uint8_t>;

jung::xml::Element treeOf (const Bytes& blob)
{
    auto t = jung::xml::fromBinary (blob.data(), blob.size());
    return t ? *t : jung::xml::Element();
}

void removeAttribute (jung::xml::Element& e, std::string_view name)
{
    std::erase_if (e.attributes, [&] (const auto& a) { return a.first == name; });
}

double nowMs() { return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct FullStateSuite final : Suite
{
    FullStateSuite() : Suite ("Full state", "M8") {}

    void run() override
    {
        const double bar = 4.0 * 60.0 / 174.0;
        const auto& table = jung::params::table();

        section ("Everything survives save -> load -> save: 360 parameters, samples, Groove, variations");
        {
            Transport head;
            TestJung a;
            a.transport = &head;
            a.setLayout (false);

            for (size_t i = 0; i < table.size(); ++i)
                a.params.setNormalised ((int) i, randomFloat());
            // A toggle keeps a raw 0..1 value until saved as on/off: give every one a real one (the old test did it for
            // the three it knew: presetKeys, bass_pWheel, endOnOne, set as before below).
            for (size_t i = 0; i < table.size(); ++i)
                if (table[i].kind == jung::params::Kind::toggle)
                    a.params.setNormalised ((int) i, randomBool() ? 1.0f : 0.0f);
            a.set (jung::id::varAmount, 0.8f);
            a.set (jung::id::patternKeyLow, 60.0f);
            a.set (jung::id::masterVolume, 0.0f);
            a.setNormalised (jung::id::presetKeys, 1.0f);
            a.setNormalised (jung::id::bass::pitchWheel, 0.0f);   // 0.33.0, also a bool
            a.setNormalised (jung::id::endOnOne, 0.0f);            // 0.61.0, also a bool
            a.engine.getSamples().setSampleSync (0, "factory:Test/Sine_48k");
            a.engine.getSamples().setSampleSync (3, "factory:Test/Clicks");
            a.engine.getSamples().setSampleSync (6, "factory:Kicks/Gone");
            check (a.engine.selectFactoryGroove ("halftime"));
            render (a, { { 0.0, patternKeyVoice + 1 } }, 8 * bar);
            a.engine.clearVariations (4);
            render (a, {}, 0.05, 512, false);

            const auto first = a.saveState();
            TestJung b;
            b.loadState (first);

            bool params = true;
            for (size_t i = 0; i < table.size(); ++i)
                params = params && std::abs (a.params.normalised ((int) i) - b.params.normalised ((int) i)) < 1.0e-6f;
            check (params, "every parameter");
            for (int v = 0; v < jung::numVoices; ++v)
                same (b.engine.getSamples().getSampleId (v), a.engine.getSamples().getSampleId (v));
            check (b.engine.getSamples().getStatus (3) == jung::SampleManager::Status::ok);
            check (b.engine.getSamples().getStatus (6) == jung::SampleManager::Status::missing);
            same (b.engine.getGrooves().getId(), std::string ("halftime"));
            same (b.engine.getGrooves().getJson(), a.engine.getGrooves().getJson());
            check (b.engine.variationCounts() == a.engine.variationCounts(), "variation counts");
            check (b.engine.variationCounts()[1] >= 8, "Verse 2 kept its stored bars");
            const auto report = b.engine.getLoadReport();
            check (jung::text::contains (report, "Voice 7") && jung::text::contains (report, "Gone"),
                   "the missing sample is reported: " + report);

            const auto second = b.saveState();
            auto t1 = treeOf (first), t2 = treeOf (second);
            // Saving again gives the same state (parameter values already compared to 1e-6 above;
            // their text can differ in the last float bit after a save/load round trip).
            auto withoutParams = [] (jung::xml::Element t)
            {
                t.removeChildren (jung::state::paramsTag);
                return jung::xml::write (t);
            };
            check (withoutParams (t1) == withoutParams (t2), "saving again gives the same state");
            same (t1.get (jung::state::savedByAttr), std::string (JUNG_VERSION));
            note ("  state size with 8 stored bars: " + std::to_string (first.size()) + " bytes");
            check (first.size() < 64 * 1024);
        }

        section ("Saved mid-song, reopened and played from the start: the same audio, bit for bit");
        {
            Transport headA;
            TestJung a;
            a.transport = &headA;
            a.setLayout (false);
            a.set (jung::id::varAmount, 1.0f);
            const std::vector<Hit> song { { 0.0, patternKeyVoice + 5 }, { 4 * bar, patternKeyVoice + 8 },
                                          { 6 * bar, 1 }, { 9 * bar, patternKeyVoice + 1 } };   // voice 2 direct at bar 7
            const auto firstHalf = render (a, song, 8 * bar);
            const auto saved = a.saveState();   // the "song file", saved at bar 9
            std::vector<Hit> rest;
            for (const auto& h : song)
                if (h.time >= 8 * bar)
                    rest.push_back ({ h.time - 8 * bar, h.voice, h.velocity });
            const auto secondHalf = render (a, rest, 8 * bar, 512, false);

            Transport headB;
            TestJung b;
            b.transport = &headB;
            b.setLayout (false);
            b.loadState (saved);
            const auto replay = render (b, song, 16 * bar, 0);

            Audio original (2, replay.frames());
            const int rest0 = firstHalf.frames();
            const int restN = std::min (secondHalf.frames(), replay.frames() - rest0);
            for (int ch = 0; ch < 2; ++ch)
            {
                for (int n = 0; n < rest0; ++n)
                    original.at (ch, n) = firstHalf.at (ch, n);
                for (int n = 0; n < restN; ++n)
                    original.at (ch, rest0 + n) = secondHalf.at (ch, n);
            }
            check (buffersIdentical (original, replay));
            writeWav (replay, "m8_reopened_song_16_bars.wav");
        }

        section ("Older and newer formats");
        {
            TestJung a;
            a.set (jung::id::masterVolume, -9.0f);
            const auto current = treeOf (a.saveState());

            // No schemaVersion at all (as if from before versioning): read as v1, no warning.
            auto unversioned = current;
            removeAttribute (unversioned, jung::state::versionAttr);
            TestJung b;
            b.loadState (jung::xml::toBinary (unversioned));
            near (b.get (jung::id::masterVolume), -9.0f, 0.05f);
            check (b.engine.getLoadReport().empty(), b.engine.getLoadReport());

            // From a newer Jung: unknown parts ignored, known parts loaded, the user is told.
            auto newer = current;
            newer.set (jung::state::versionAttr, 7);
            newer.set (jung::state::savedByAttr, "3.1.0");
            newer.add (jung::xml::Element ("FUTURE_THING"));
            TestJung c;
            c.loadState (jung::xml::toBinary (newer));
            near (c.get (jung::id::masterVolume), -9.0f, 0.05f);
            const auto report = c.engine.getLoadReport();
            check (jung::text::contains (report, "newer") && jung::text::contains (report, "3.1.0"), report);

            // Only a bare parameter tree: still loads the parameters.
            const auto* params = current.child (jung::state::paramsTag);
            check (params != nullptr && ! params->children.empty(), "PARAMS holds the parameter tree");
            if (params != nullptr && ! params->children.empty())
            {
                TestJung d;
                d.loadState (jung::xml::toBinary (params->children[0]));
                near (d.get (jung::id::masterVolume), -9.0f, 0.05f);
            }
        }

        section ("Bad parts are skipped and reported, never trusted");
        {
            TestJung a;
            auto tree = treeOf (a.saveState());
            auto* voices = tree.child (jung::state::voicesTag);
            check (voices != nullptr && voices->children.size() >= 3, "VOICES");
            if (voices == nullptr || voices->children.size() < 3)
                return;
            voices->children[0].set (jung::state::sampleAttr, "factory:../../etc/passwd");
            voices->children[1].set (jung::state::sampleAttr, "/Users/someone/kick.wav");
            voices->children[2].set (jung::state::sampleAttr, "factory:Test/Clicks");
            if (auto* g = tree.child (jung::state::grooveTag))
            {
                g->set (jung::state::jsonGzAttr, jung::state::packText ("{ broken"));
                g->set (jung::state::idAttr, "jungle");
            }
            if (auto* params = tree.child (jung::state::paramsTag); params != nullptr && ! params->children.empty())
                for (auto& child : params->children[0].children)
                {
                    const auto id = child.get ("id");
                    if (id == jung::id::masterVolume)
                        child.set ("value", "1e9");
                    if (id == jung::voiceParamKey (0, jung::id::decay))
                        child.set ("value", "abc");
                    if (id == jung::voiceParamKey (1, jung::id::decay))
                        child.set ("value", "nan");
                }
            jung::xml::Element badVariations (jung::variationsTag);
            badVariations.set ("seed", "1");
            badVariations.set ("data", "%%%");
            tree.removeChildren (jung::variationsTag);
            tree.add (badVariations);

            TestJung b;
            b.loadState (jung::xml::toBinary (tree));
            const auto report = b.engine.getLoadReport();
            note ("  report: " + jung::text::replaced (report, "\n", " | "));
            same (b.engine.getSamples().getSampleId (0), std::string(), "path traversal ignored");
            same (b.engine.getSamples().getSampleId (1), std::string(), "absolute path ignored");
            check (b.engine.getSamples().getStatus (2) == jung::SampleManager::Status::ok, "the good one loads");
            check (jung::text::contains (report, "Voice 1") && jung::text::contains (report, "Voice 2"), "both reported");
            same (b.engine.getGrooves().getId(), std::string ("jungle"), "broken copy -> the factory Groove of that ID");
            check (jung::text::contains (report, "Groove"));
            check (jung::text::contains (report, "variations"));
            near (b.get (jung::id::masterVolume), 6.0f, 0.01f, "clamped to the range");
            near (b.get (jung::voiceParamKey (0, jung::id::decay)), jung::defaultVoice (0).decayMs, 1.0f, "non-number -> default");
            near (b.get (jung::voiceParamKey (1, jung::id::decay)), jung::defaultVoice (1).decayMs, 1.0f, "nan -> default");
        }

        section ("300 corrupted state blobs: no crash, and a good one still loads afterwards");
        {
            Transport head;
            TestJung a;
            a.transport = &head;
            a.setLayout (false);
            a.set (jung::id::varAmount, 1.0f);
            render (a, { { 0.0, patternKeyVoice } }, 4 * bar);
            const auto good = a.saveState();
            TestJung b;
            for (int i = 0; i < 300; ++i)
            {
                Bytes bad (good);
                const int flips = 1 + randomInt (20);
                for (int f = 0; f < flips; ++f)
                    bad[(size_t) randomInt ((int) bad.size())] = (uint8_t) randomInt (256);
                if (randomBool())
                    bad.resize ((size_t) randomInt ((int) bad.size()));
                b.loadState (bad);
            }
            b.loadState (good);
            check (b.engine.variationCounts() == a.engine.variationCounts());
            same (b.engine.getGrooves().getId(), a.engine.getGrooves().getId());
        }

        section ("Saving and loading from another thread while audio renders");
        {
            Transport head;
            TestJung p;
            p.set (jung::id::masterVolume, 0.0f);   // unity (a new Jung opens on Pushy: +4 dB since 0.60.0)
            p.transport = &head;
            p.setLayout (false);
            p.set (jung::id::varAmount, 1.0f);
            render (p, { { 0.0, patternKeyVoice } }, 2 * bar);
            const auto snapshot = p.saveState();
            {
                const auto t0 = nowMs();
                for (int i = 0; i < 20; ++i)
                    p.saveState();
                const auto t1 = nowMs();
                for (int i = 0; i < 5; ++i)
                    p.loadState (snapshot);
                note ("  a save takes " + jung::text::fixed ((t1 - t0) / 20.0, 2) + " ms, a load "
                      + jung::text::fixed ((nowMs() - t1) / 5.0, 2) + " ms");
            }

            std::atomic<bool> done { false };
            std::atomic<int> saves { 0 }, unreadable { 0 };
            std::thread host ([&]
            {
                while (! done.load())
                {
                    const auto blob = p.saveState();
                    if (! jung::xml::fromBinary (blob.data(), blob.size()).has_value())
                        ++unreadable;
                    if (++saves % 25 == 0)
                        p.loadState (snapshot);
                }
            });
            const auto out = render (p, { { 0.0, patternKeyVoice + 2 }, { 3 * bar, patternKeyVoice + 6 } }, 12 * bar, 256, false);
            done = true;
            host.join();
            note ("  " + std::to_string (saves.load()) + " saves (and " + std::to_string (saves.load() / 25)
                  + " loads) during 12 bars of audio");
            same (unreadable.load(), 0);
            check (saves.load() >= 4);   // 0.25.0: a save packs the Groove copy (a few ms)
            check (allFinite (out) && peak (out, 0, 2) < 1.0f);
        }
    }
};

//==============================================================================
// M9b: Groove editing and user Grooves.

std::optional<jung::GrooveModel> modelFromJson (const std::string& json, std::string& error)
{
    return jung::GrooveModel::fromJson (json, error);
}

struct GrooveModelSuite final : Suite
{
    GrooveModelSuite() : Suite ("Groove model", "M9b") {}

    void run() override
    {
        section ("Every factory Groove survives model -> JSON unchanged (and saving twice is stable)");
        for (const auto& f : jung::factoryGrooves())
        {
            std::string error;
            auto model = modelFromJson (f.json, error);
            check (model.has_value(), error);
            if (! model)
                continue;
            const auto json = model->toJson();
            const auto original = jung::parseGroove (f.json, error);
            const auto again = jung::parseGroove (json, error);
            check (again != nullptr && sameSteps (*original, *again), f.id);
            same (modelFromJson (json, error)->toJson(), json, "stable");
        }

        section ("Editing cells, layers and slices");
        {
            std::string error;
            auto m = *modelFromJson (jung::findFactoryGroove ("twostep")->json, error);
            m.setCell (0, 0, 5, 3, 'X');          // tom accent on 16th 4 of Verse 1
            m.setCell (0, 1, 1, 15, 'g');         // a snare ghost in layer + (pressure)
            m.setCell (0, 0, 7, 8, 'x');
            m.setSlice (0, 7, 8, 12);             // slice 13 on that sub hit
            m.setCell (0, 0, 0, 0, '.');          // remove the downbeat kick
            const auto g = jung::parseGroove (m.toJson(), error);
            check (g != nullptr, error);
            bool tom = false, ghost = false, sliced = false, kick0 = false;
            if (g != nullptr)
                for (const auto& s : g->patterns[0].steps)
                {
                    tom = tom || (s.voice == 5 && s.pos == 0.75 && s.accent);
                    ghost = ghost || (s.voice == 1 && s.layer == 1 && s.pos == 3.75);
                    sliced = sliced || (s.voice == 7 && s.slice == 12);
                    kick0 = kick0 || (s.voice == 0 && s.pos == 0.0);
                }
            check (tom && ghost && sliced && ! kick0);
            check (jung::text::contains (m.toJson(), "\"2+\"") && jung::text::contains (m.toJson(), "\"8s\""));
        }

        section ("Bars: longer repeats the pattern, shorter cuts it; clear empties it");
        {
            std::string error;
            auto m = *modelFromJson (jung::findFactoryGroove ("twostep")->json, error);
            const auto bar1 = m.patterns[0].lanes[0][2];   // Verse 1: 4 bars since 0.52.0
            same (m.patterns[0].bars, 4);
            m.setBars (0, 8);
            same (m.patterns[0].lanes[0][2], bar1 + bar1);
            m.setBars (0, 4);
            same (m.patterns[0].lanes[0][2], bar1);
            m.setBars (0, 1);
            same (m.patterns[0].lanes[0][2], bar1.substr (0, bar1.size() / 4));
            m.clearPattern (0);
            check (jung::parseGroove (m.toJson(), error)->patterns[0].steps.empty());
        }

        section ("User Grooves: save with a unique id, list, delete");
        {
            std::string error;
            auto m = *modelFromJson (jung::findFactoryGroove ("rollers")->json, error);
            m.name = "My Rollers";
            const auto file = jung::saveUserGroove (m, error);
            check (! file.empty() && std::filesystem::is_regular_file (file), error);
            same (m.id, std::string ("user-my-rollers"));
            auto copy = m;
            jung::saveUserGroove (copy, error);
            same (copy.id, std::string ("user-my-rollers-2"), "names may repeat; ids may not");
            const auto list = jung::listUserGrooves();
            same ((int) list.size(), 2);
            check (jung::deleteUserGroove ("user-my-rollers-2"));
            check (! jung::deleteUserGroove ("twostep"), "factory Grooves can't be deleted");
            same ((int) jung::listUserGrooves().size(), 1);
            jung::platform::writeText (jung::userGrooveFolder() / "broken.json", "{ not a groove");
            same ((int) jung::listUserGrooves().size(), 1, "invalid files are not listed");
        }
    }
};

struct GrooveEditingPluginSuite final : Suite
{
    GrooveEditingPluginSuite() : Suite ("Groove editing in the plugin", "M9b") {}

    void run() override
    {
        section ("An edit plays at once and clears only that pattern's variations; the song keeps it");
        {
            Transport head;
            head.bpm = 120.0;
            TestJung p;
            p.transport = &head;
            p.setLayout (false);
            p.set (jung::id::varAmount, 1.0f);
            render (p, { { 0.0, patternKeyVoice + 1 } }, 4.0);           // pattern 2 stores variations
            render (p, { { 0.0, patternKeyVoice } }, 4.0, 512, false);   // pattern 1 too
            const auto before = p.engine.variationCounts();
            check (before[0] > 0 && before[1] > 0);

            p.set (jung::id::varAmount, 0.0f);   // so nothing new is stored after the clear
            std::string error;
            auto m = *modelFromJson (p.engine.getGrooves().getJson(), error);
            m.clearPattern (0);
            m.setCell (0, 0, 5, 0, 'X');   // pattern 1 is now just a tom on each downbeat
            check (p.engine.applyGrooveEdit (m.toJson(), 0, error), error);
            render (p, {}, 0.05, 512, false);   // the clear reaches the audio thread
            same (p.engine.variationCounts()[0], 0);
            same (p.engine.variationCounts()[1], before[1], "other patterns keep theirs");
            check (p.engine.grooveEdited.load());

            std::vector<jung::JungEngine::TriggerRecord> log;
            p.engine.testTriggerLog = &log;
            render (p, {}, 4.0, 512, false);
            p.engine.testTriggerLog = nullptr;
            check (! log.empty() && std::all_of (log.begin(), log.end(), [] (const auto& r) { return r.voice == 5; }),
                   "only the tom plays");

            const auto song = p.saveState();
            TestJung q;
            q.loadState (song);
            same (q.engine.getGrooves().getJson(), p.engine.getGrooves().getJson());
            check (q.engine.grooveEdited.load(), "still marked as edited after reloading the song");
        }

        section ("A saved user Groove can be chosen in another instance");
        {
            std::string error;
            auto m = *modelFromJson (jung::findFactoryGroove ("halftime")->json, error);
            m.name = "Half Mine";
            jung::saveUserGroove (m, error);
            TestJung p;
            check (p.engine.selectUserGroove (m.id));
            same (p.engine.getGrooves().getName(), std::string ("Half Mine"));
            check (! p.engine.grooveEdited.load());
        }

        section ("The step editor: click, shift-click, undo/redo, copy/paste, bars, save");
        {
            TestJung p;
            p.setLayout (false);
            jung::kit::setDesignScale (1.0f);
            jung::window::Edits edits;
            jung::window::JungWindow w (p.engine, edits);
            w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
            w.refreshNow();
            w.showGrooveEditor (true);
            check (w.isShowingGrooveEditor());
            auto& ge = w.getGrooveEditor();
            ge.selectPattern (2);
            const auto original = p.engine.getGrooves().getJson();

            ge.clickCell (5, 1, false);
            same ((int) ge.getModel().cell (2, 0, 5, 1), (int) 'x');
            ge.clickCell (5, 1, true);
            same ((int) ge.getModel().cell (2, 0, 5, 1), (int) 'o', "shift-click cycles x -> o");
            check (p.engine.getGrooves().getJson() != original, "the engine plays the edit");
            ge.undo();
            ge.undo();
            {
                std::string e;
                const auto a = jung::parseGroove (original, e), b = jung::parseGroove (p.engine.getGrooves().getJson(), e);
                check (a != nullptr && b != nullptr && sameSteps (*a, *b), "two undos: back to the start");
            }
            ge.redo();
            same ((int) ge.getModel().cell (2, 0, 5, 1), (int) 'x');

            ge.copyPattern();
            ge.selectPattern (9);
            ge.pastePattern();
            same (ge.getModel().patterns[9].lanes[0][5], ge.getModel().patterns[2].lanes[0][5]);
            check (ge.getModel().patterns[9].name != ge.getModel().patterns[2].name, "paste keeps the name");
            ge.setBars (4);
            same (ge.getModel().patterns[9].bars, 4);

            ge.setLayer (1);
            ge.clickCell (2, 3, false);
            check (jung::text::contains (ge.getModel().toJson(), "\"3+\""));
            ge.setLayer (0);
            ge.selectPattern (0);

            render (p, { { 0.0, patternKeyVoice } }, 0.5);   // playing, for the playhead in the picture
            w.refreshNow();
            std::string error;
            check (ge.saveAsUserGroove (error), error);
            check (jung::text::startsWith (ge.getModel().id, "user-"));
            check (! p.engine.grooveEdited.load());
            if (! outputFolder().empty())
            {
                const auto file = outputFolder() / "jung_gui_groove_editor.png";
                std::error_code ec;
                std::filesystem::remove (file, ec);
                check (jung::kit::snapshot (w, file, 2.0f), "the editor's picture");
            }
            w.showGrooveEditor (false);
            check (! w.isShowingGrooveEditor());
        }
    }
};

FullStateSuite fullStateSuite;
GrooveModelSuite grooveModelSuite;
GrooveEditingPluginSuite grooveEditingPluginSuite;
} // namespace
