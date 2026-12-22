// Output routing of presets and kits (0.17.0 / 0.23.0 / 0.108.0), preset keys (0.27.0) with the preset menus and
// Showoff 1 (0.58.0), and Showoff 2 (0.65.0) (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/KitStore.h"
#include "../../Source/Kits.h"
#include "../../Source/Presets.h"
#include "../../Source/Showoff.h"
#include "../../Source/State.h"
#include "../../Source/StateXml.h"
#include "../../Source/VoiceRoles.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"

#include <map>
#include <set>

using namespace jungtest;

namespace
{
// The window as the plug-in shows it, at design scale 1 (screenshots 2560 x 1456 at snapshot scale 2).
struct TestWindow
{
    explicit TestWindow (TestJung& p) : w ((jung::kit::setDesignScale (1.0f), p.engine), edits)
    {
        w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
        w.refreshNow();
    }
    jung::window::Edits edits;
    jung::window::JungWindow w;
};

int outputOf (TestJung& p, int v) { return (int) std::lround (p.getVoice (v, jung::id::output)); }

//==============================================================================
// 0.17.0: presets and kits route each voice to its own output on a Multi-Output instance.
struct OutputRoutingSuite final : Suite
{
    OutputRoutingSuite() : Suite ("Output routing of presets and kits", "R5") {}

    // 0.108.0: Multi-Output routes by role (VoiceRoles.h), was voice n on output n
    static int roleOut (TestJung& p, int v)
    {
        const bool sample = (int) std::lround (p.getVoice (v, jung::id::mode)) == (int) jung::VoiceMode::sample;
        return jung::roleOutput (jung::voiceRole (v, sample ? p.engine.getSamples().getSampleId (v) : std::string()), v);
    }
    void expectRouted (TestJung& p, bool multiOut, const std::string& what)
    {
        for (int v = 0; v < jung::numVoices; ++v)
            same (outputOf (p, v), multiOut ? roleOut (p, v) : 0, what + ", voice " + std::to_string (v + 1));
    }

    void run() override
    {
        section ("Stereo instance: every voice on Main");
        {
            TestJung p;
            p.setLayout (false);
            expectRouted (p, false, "new");
            p.engine.applyPreset (jung::presetIndex ("Classic Jungle"));
            expectRouted (p, false, "preset");
        }

        section ("Multi-Output enabled after the constructor: preset 0 follows the layout");
        {
            TestJung p;   // the constructor applies preset 0 while only Main is enabled
            expectRouted (p, false, "before the host's layout");
            p.setLayout (true);
            expectRouted (p, true, "after");
            p.setLayout (false);
            expectRouted (p, false, "back to stereo");
        }

        section ("Multi-Output: every preset and kit routes each voice by its role (0.108.0; was voice n to output n)");
        {
            TestJung p;
            p.setLayout (true);
            for (int i = 0; i < (int) jung::factoryPresets().size(); ++i)
            {
                p.setVoice (2, jung::id::output, 0.0f);   // a change the preset replaces
                p.engine.applyPreset (i);
                expectRouted (p, true, jung::factoryPresets()[(size_t) i].name);
            }
            for (const auto& k : jung::factoryKits())
            {
                p.setVoice (5, jung::id::output, 1.0f);
                check (p.engine.applyKit (k.id, true));
                expectRouted (p, true, std::string ("kit ") + k.id);
                check (! p.engine.isKitEdited(), "a kit as applied is not edited");
            }
        }

        section ("Hand-chosen outputs are not part of the kit; switching stereo <-> multi-output re-routes every voice");
        {
            TestJung p;
            p.setLayout (true);
            p.engine.applyKit ("classic", true);
            p.setVoice (1, jung::id::output, 0.0f);   // snare on Main
            check (! p.engine.isKitEdited(), "OUTPUT doesn't make a kit edited");
            p.engine.outputsChanged();                 // a layout notice, still multi-output
            same (outputOf (p, 1), 0, "the hand-chosen output stays within multi-output");
            p.setLayout (false);
            expectRouted (p, false, "switched to stereo");
            p.setLayout (true);
            expectRouted (p, true, "switched back to multi-output");
        }

        section ("0.23.0: the OUTPUTS switch decides, not the buses (an AU has all 8 enabled either way)");
        {
            // (The shell's fixed bus count and its layout calls are the shell's tests.) Every bus enabled, OUTPUTS Stereo:
            TestJung p;
            p.setLayout (true);
            p.set (jung::id::outputMode, 0.0f);
            p.engine.outputsChanged();
            check (! p.engine.isMultiOutput(), "OUTPUTS Stereo");
            expectRouted (p, false, "Stereo with every bus enabled");
            p.setVoice (1, jung::id::output, 4.0f);   // an Out chosen anyway (automation, an old song)
            auto out = render (p, { { 0.0, 1 } }, 0.3);
            check (peak (out, 0, 2) > 0.1f, "Stereo: the snare plays on Main");
            same (peak (out, 8, 2), 0.0f, "Stereo: nothing on Out 5");

            auto setSwitch = [&p] (bool multi)
            {
                p.set (jung::id::outputMode, multi ? 1.0f : 0.0f);
                p.engine.outputsChanged();   // the timer's job
            };
            setSwitch (true);
            check (p.engine.isMultiOutput());
            expectRouted (p, true, "switched to Multi");
            out = render (p, { { 0.0, 1 } }, 0.3);
            same (peak (out, 0, 2), 0.0f, "Multi: the snare is not on Main");
            check (peak (out, 2, 2) > 0.1f, "Multi: the snare plays on Out 2");
            p.engine.applyPreset (jung::presetIndex ("Classic Jungle"));
            check (p.engine.isMultiOutput(), "a preset keeps OUTPUTS");
            expectRouted (p, true, "a preset in Multi");
            p.engine.applyKit ("synth", true);
            expectRouted (p, true, "a kit in Multi");
            setSwitch (false);
            expectRouted (p, false, "back to Stereo");
            p.engine.applyPreset (jung::presetIndex ("Flats Push"));
            check (! p.engine.isMultiOutput(), "a preset keeps Stereo too");
            expectRouted (p, false, "a preset in Stereo");
        }
        {
            TestJung p;
            check (! p.engine.isMultiOutput(), "OUTPUTS defaults to Stereo");
        }

        section ("A song keeps OUTPUTS and its own outputs; songs from before 0.23.0 get OUTPUTS from what they saved");
        {
            auto save = [] (bool multi, std::function<void (TestJung&)> edit)
            {
                TestJung a;
                a.setLayout (multi);
                edit (a);
                return a.saveState();
            };
            auto load = [] (const std::vector<std::uint8_t>& song, bool multiBefore, TestJung& b)
            {
                b.setLayout (multiBefore);   // whatever the new instance had: the song decides
                b.loadState (song);
                b.engine.outputsChanged();
            };
            {
                TestJung b;
                load (save (true, [] (TestJung& a) { a.setVoice (7, jung::id::output, 3.0f); }), false, b);
                check (b.engine.isMultiOutput(), "a Multi song");
                same (outputOf (b, 7), 3, "its own choice");
                same (outputOf (b, 1), 1);
            }
            {
                TestJung b;
                load (save (false, [] (TestJung&) {}), true, b);
                check (! b.engine.isMultiOutput(), "a Stereo song");
                expectRouted (b, false, "a Stereo song");
            }
            // Older songs: no outMode parameter; 0.21.0-0.22.0 wrote outputs="stereo|multi".
            auto oldSong = [] (const char* outputsAttr, int voice8Out)
            {
                TestJung a;
                a.setVoice (7, jung::id::output, (float) voice8Out);
                auto tree = jung::state::build (a.params, {});
                if (auto* params = tree.child (jung::state::paramsTag); params != nullptr && ! params->children.empty())
                {
                    auto& list = params->children[0].children;
                    list.erase (std::remove_if (list.begin(), list.end(), [] (const jung::xml::Element& e)
                                                { return e.get ("id") == jung::id::outputMode; }),
                                list.end());
                }
                if (outputsAttr != nullptr)
                    tree.set (jung::state::outputsAttr, outputsAttr);
                return jung::xml::toBinary (tree);
            };
            struct Case { const char* attr; int out; bool multi; const char* what; };
            for (const auto& c : { Case { "multi", 0, true, "outputs=multi" }, Case { "stereo", 3, false, "outputs=stereo" },
                                   Case { nullptr, 3, true, "no attribute, voice 8 on Out 4" },
                                   Case { nullptr, 0, false, "no attribute, all on Main" } })
            {
                for (bool multiBefore : { false, true })
                {
                    TestJung b;
                    load (oldSong (c.attr, c.out), multiBefore, b);
                    check (b.engine.isMultiOutput() == c.multi, c.what);
                    same (outputOf (b, 7), c.out, std::string (c.what) + ": its own outputs");
                }
            }
        }

        section ("A user kit gets the host's outputs, not the ones it was saved with");
        {
            TestJung p;
            p.setLayout (false);
            std::string error;
            const auto id = p.engine.saveKitAs ("Routing Test", error);   // saved with every voice on Main
            check (! id.empty(), error);
            TestJung q;
            q.setLayout (true);
            check (q.engine.applyKit (id, true));
            expectRouted (q, true, "user kit");
            jung::deleteUserKit (id);
        }
    }
};

//==============================================================================
// Preset keys (0.27.0): with SWITCHING on, C3..B3 (60..71 since 0.29.0) load the presets of a key table.
struct PresetKeySuite final : Suite
{
    PresetKeySuite() : Suite ("Preset keys", "0.27.0") {}

    // A note-on on key k (C3 + k), through the plugin, then the timer's work.
    static void pressKey (TestJung& p, int k)
    {
        render (p, { Hit { 0.01, jung::JungEngine::presetKeyLow - jung::JungEngine::firstTestNote + k } }, 0.05);
        p.engine.applyPendingPresetKey();
    }
    static void setSwitch (TestJung& p, bool on) { p.set (jung::id::presetKeys, on ? 1.0f : 0.0f); }
    static bool tableIsUnique (TestJung& p)
    {
        std::set<int> seen;
        for (int k = 0; k < jung::JungEngine::numPresetKeys; ++k)
            if (const int preset = p.engine.getPresetForKey (k); preset >= 0 && ! seen.insert (preset).second)
                return false;
        return true;
    }
    // The genre a preset menu highlights: fillPresetMenu ticks the group of the preset it is filled for, which is the
    // box's choice (idOffset: the menu's item id = preset + idOffset). The kit's ComboBox doesn't expose the tick itself.
    static std::string highlighted (jung::kit::ComboBox& box, int idOffset)
    {
        const int g = box.getSelectedId() >= idOffset ? jung::window::presetGroupOf (box.getSelectedId() - idOffset) : -1;
        return g >= 0 ? std::string (jung::presetGroups()[(size_t) g].name) : std::string();
    }

    void run() override
    {
        const int numPresets = (int) jung::factoryPresets().size();
        constexpr int numKeys = jung::JungEngine::numPresetKeys;
        const auto& dflt = jung::defaultPresetKeyOrder();   // 1.1.4: the owner's order

        section ("Defaults: switch on (0.32.0), the owner's order (1.1.4: C3 = Big Apple .. B3 = Riddim Dubstep)");
        {
            TestJung p;
            check (p.engine.presetKeysOn(), "SWITCHING is on by default (0.32.0)");
            same (jung::JungEngine::presetKeyLow, 60);   // C3 since 0.29.0
            for (int k = 0; k < numKeys; ++k)
                same (p.engine.getPresetForKey (k), dflt[(size_t) k]);
            same (p.engine.getPresetForKey (0), jung::presetIndex ("Big Apple"));
            same (p.engine.getPresetForKey (5), jung::presetIndex ("Flats Push"));
            same (p.engine.getPresetForKey (11), jung::presetIndex ("Riddim Dubstep (Synth)"));
            std::set<int> unique (dflt.begin(), dflt.end());
            check (unique.size() == dflt.size() && unique.count (-1) == 0, "12 different presets, every name found");
        }

        section ("Switch off: C#3 changes nothing; on: it loads its preset, and the switch stays on");
        {
            TestJung p;
            p.setLayout (true);
            setSwitch (p, false);
            pressKey (p, 1);
            same (p.engine.currentPreset.load(), 0);
            setSwitch (p, true);
            pressKey (p, 1);
            same (p.engine.currentPreset.load(), dflt[1]);
            same (p.engine.getGrooves().getId(), std::string (jung::factoryPresets()[(size_t) dflt[1]].groove));
            check (p.engine.presetKeysOn(), "applying a preset keeps SWITCHING on");
            check (p.engine.isMultiOutput(), "and OUTPUTS");
            pressKey (p, 0);
            same (p.engine.currentPreset.load(), dflt[0], "C3: Big Apple");
            // The same key again keeps your edits (no reload).
            p.set (jung::id::swing, 0.6f);
            pressKey (p, 0);
            near (p.get (jung::id::swing), 0.6f, 0.01f);
        }

        section ("The table: no preset on two keys (a swap), none, default order");
        {
            TestJung p;
            p.engine.setPresetForKey (0, dflt[5]);
            same (p.engine.getPresetForKey (0), dflt[5]);
            same (p.engine.getPresetForKey (5), dflt[0], "key 5 had that preset: it gets key 0's old preset");
            check (tableIsUnique (p));
            p.engine.setPresetForKey (3, -1);
            same (p.engine.getPresetForKey (3), -1);
            p.engine.setPresetForKey (7, dflt[3]);   // that preset is on no key now: nothing to swap
            same (p.engine.getPresetForKey (7), dflt[3]);
            check (tableIsUnique (p));
            for (int i = 0; i < 500; ++i)
                p.engine.setPresetForKey (randomInt (numKeys), randomInt (numPresets + 1) - 1);
            check (tableIsUnique (p), "unique after 500 random choices");
            p.engine.setPresetForKey (99, 1);
            p.engine.setPresetForKey (0, 999);   // not a preset = none
            same (p.engine.getPresetForKey (0), -1);
            p.engine.resetPresetKeys();
            for (int k = 0; k < numKeys; ++k)
                same (p.engine.getPresetForKey (k), dflt[(size_t) k]);

            setSwitch (p, true);
            p.engine.setPresetForKey (4, -1);
            pressKey (p, 4);
            same (p.engine.currentPreset.load(), 0, "an empty key does nothing");
            p.engine.setPresetForKey (4, 9);
            pressKey (p, 4);
            same (p.engine.currentPreset.load(), 9);
        }

        section ("Preset keys win over pattern keys set that low; switched off they are pattern keys again");
        {
            TestJung p;
            p.set (jung::id::patternKeyLow, 48.0f);
            setSwitch (p, true);
            pressKey (p, 2);
            same (p.engine.playingPattern.load(), -1, "no pattern");
            same (p.engine.currentPreset.load(), dflt[2]);
            setSwitch (p, false);
            p.set (jung::id::patternKeyLow, 48.0f);   // the preset reset it to C3
            render (p, { Hit { 0.01, jung::JungEngine::presetKeyLow - jung::JungEngine::firstTestNote + 2 } }, 0.3);
            p.engine.applyPendingPresetKey();
            same (p.engine.playingPattern.load(), 2, "D2 launches pattern 3");
            same (p.engine.currentPreset.load(), dflt[2]);
        }

        section ("The song keeps the table (by name) and the switch; older songs get the default");
        {
            TestJung a;
            setSwitch (a, true);
            a.engine.setPresetForKey (0, 3);
            a.engine.setPresetForKey (11, -1);
            const auto song = a.saveState();
            TestJung b;
            b.loadState (song);
            check (b.engine.presetKeysOn());
            for (int k = 0; k < numKeys; ++k)
                same (b.engine.getPresetForKey (k), a.engine.getPresetForKey (k));

            // A hand-made table: an unknown name and a preset given twice leave those keys empty.
            auto tree = *jung::xml::fromBinary (song.data(), song.size());
            auto* keys = tree.child (jung::state::presetKeysTag);
            check (keys != nullptr && keys->children.size() >= 3, "the key table is saved");
            if (keys == nullptr || keys->children.size() < 3)
                return;
            keys->children[1].set (jung::state::presetAttr, "P34");
            keys->children[2].set (jung::state::presetAttr, keys->children[0].get (jung::state::presetAttr));
            TestJung c;
            c.loadState (jung::xml::toBinary (tree));
            same (c.engine.getPresetForKey (0), 3);
            same (c.engine.getPresetForKey (1), -1, "unknown name");
            same (c.engine.getPresetForKey (2), -1, "a preset already on C2");
            check (tableIsUnique (c));

            tree.removeChildren (jung::state::presetKeysTag);   // a song before 0.27.0
            TestJung d;
            d.engine.setPresetForKey (0, 4);
            d.loadState (jung::xml::toBinary (tree));
            for (int k = 0; k < numKeys; ++k)
                same (d.engine.getPresetForKey (k), dflt[(size_t) k]);
        }

        section ("The window: SWITCHING and Edit; the key editor swaps instead of doubling");
        {
            TestJung p;
            TestWindow t (p);
            auto& w = t.w;
            auto& sw = w.getSwitchPresetButton();
            check (sw.isVisible() && sw.getToggleState(), "on by default (0.32.0)");
            sw.click();
            check (! p.engine.presetKeysOn(), "the button sets the parameter");
            sw.click();
            check (p.engine.presetKeysOn());
            auto& panel = w.getPresetKeysPanel();
            check (! panel.isVisible());
            w.getPresetKeysEditButton().click();
            check (panel.isVisible());
            same (jung::window::PresetKeysPanel::keyName (0), std::string ("C3"));   // 0.29.0: C3..B3
            same (jung::window::PresetKeysPanel::keyName (11), std::string ("B3"));
            same (panel.getKeyBox (0).getText(), std::string ("Big Apple"));
            panel.getKeyBox (0).setSelectedId (dflt[6] + 2, true);   // F#3's preset on C3, as a user would
            same (p.engine.getPresetForKey (0), dflt[6]);
            same (p.engine.getPresetForKey (6), dflt[0]);
            same (panel.getKeyBox (6).getText(), std::string ("Big Apple"), "the menus follow the swap");
            panel.getKeyBox (3).setSelectedId (1, true);   // (none)
            same (p.engine.getPresetForKey (3), -1);
            check (tableIsUnique (p));
            if (! outputFolder().empty())
                check (jung::kit::snapshot (w, outputFolder() / "jung_gui_preset_keys.png", 2.0f), "jung_gui_preset_keys.png");
            panel.close();
            check (! panel.isVisible());
        }

        section ("Preset groups (0.57.0): every preset in exactly one genre group of 2 to 6; both menus use them");
        {
            std::map<std::string, int> seen;
            for (const auto& g : jung::presetGroups())
            {
                check (g.presets.size() >= 2 && g.presets.size() <= 6, std::string (g.name) + ": " + std::to_string ((int) g.presets.size()));
                for (const char* name : g.presets)
                {
                    check (jung::presetIndex (name) >= 0, std::string ("a real preset: ") + name);
                    ++seen[name];
                }
            }
            for (const auto& pr : jung::factoryPresets())
                same (seen[pr.name], 1, std::string (pr.name) + " in exactly one group");

            TestJung p;
            TestWindow t (p);
            auto& w = t.w;
            // The kit's ComboBox lists only its top-level items: every preset is in a sub-menu (none at the top; the key
            // table has "(none)" there), and every preset's item id gives its name.
            auto checkBox = [&] (jung::kit::ComboBox& box, int idOffset, int topLevel, const std::string& what)
            {
                same (box.getNumItems(), topLevel, what + ": every preset in a genre sub-menu");
                for (int i = 0; i < (int) jung::factoryPresets().size(); ++i)
                {
                    box.setSelectedId (i + idOffset, false);
                    same (box.getText(), std::string (jung::factoryPresets()[(size_t) i].name), what);
                }
            };
            checkBox (w.getPresetBox(), 1, 0, "preset menu");
            checkBox (w.getPresetKeysPanel().getKeyBox (0), 2, 1, "key table");
            w.getPresetBox().setSelectedId (1, false);   // the check above left the last one selected
            w.getPresetBox().setSelectedId (jung::presetIndex ("Tower of Shower") + 1, true);
            same (p.engine.currentPreset.load(), jung::presetIndex ("Tower of Shower"), "choosing from a sub-menu loads the preset");
        }

        section ("Preset menus (0.58.0): the current preset's genre is highlighted, and follows the preset");
        {
            TestJung p;
            TestWindow t (p);
            auto& w = t.w;
            same (highlighted (w.getPresetBox(), 1), std::string ("Fusion"), "Flats Push");
            p.engine.applyPreset (jung::presetIndex ("Riddim Dubstep (Synth)"));
            w.refreshNow();
            same (highlighted (w.getPresetBox(), 1), std::string ("Dubstep"));
            same (w.getPresetBox().getText(), std::string ("Riddim Dubstep (Synth)"));
            auto& panel = w.getPresetKeysPanel();
            panel.open();
            same (highlighted (panel.getKeyBox (1), 2), std::string ("Jungle"), "C#3 = Amino Jungle (Acoustic Kit)");
            panel.getKeyBox (1).setSelectedId (jung::presetIndex ("Big Apple") + 2, true);
            same (highlighted (panel.getKeyBox (1), 2), std::string ("Funk"), "follows the choice");
            panel.getKeyBox (3).setSelectedId (1, true);   // (none)
            same (highlighted (panel.getKeyBox (3), 2), std::string(), "no preset, no genre");
            panel.close();
        }

        section ("Preset menu (0.104.0): a choice highlights its genre at once; the timer never undoes a choice");
        {
            TestJung p;
            TestWindow t (p);
            auto& w = t.w;
            auto& box = w.getPresetBox();
            p.engine.applyPreset (jung::presetIndex ("Riddim Dubstep (Synth)"));
            w.refreshNow();
            same (highlighted (box, 1), std::string ("Dubstep"));
            // The user's report: Pushy II chosen from the menu, Dubstep still highlighted.
            box.setSelectedId (jung::presetIndex ("Fretless Fusion") + 1, true);   // (1.5.4: a preset every build has)
            same (p.engine.currentPreset.load(), jung::presetIndex ("Fretless Fusion"));
            same (highlighted (box, 1), std::string ("Fusion"), "the chosen preset's genre, at once");
            w.refreshNow();
            same (highlighted (box, 1), std::string ("Fusion"), "and after the timer");
            // The click that did nothing: the menu sets the box, the timer runs before the box's notification, then
            // the notification. Before 0.104.0 the timer put the old preset back and onChange loaded it again.
            box.setSelectedId (jung::presetIndex ("Big Apple") + 1, false);
            w.refreshNow();
            same (box.getSelectedId(), jung::presetIndex ("Big Apple") + 1, "the timer keeps the choice");
            box.onChange();
            same (p.engine.currentPreset.load(), jung::presetIndex ("Big Apple"), "the choice loads");
            same (highlighted (box, 1), std::string ("Funk"));
            // A preset loaded elsewhere (MIDI preset keys, Logic's menu) still shows.
            p.engine.applyPreset (jung::presetIndex ("Classic Jungle"));
            w.refreshNow();
            same (box.getText(), std::string ("Classic Jungle"));
            same (highlighted (box, 1), std::string ("Jungle"));
        }

        section ("Showoff (0.58.0): what is announced, the first times, nothing piling up");
        {
            using namespace jung::showoff;
            Detector d;
            Snapshot s;
            d.start (s);
            check (! d.update (s).has_value(), "nothing changed");
            auto title = [] (const std::optional<Message>& m) { return m ? m->title : std::string ("(none)"); };
            s.bassKeyPresses = 1;
            same (title (d.update (s)), std::string ("Bass ON!"));
            s.bassKeyPresses = 2;
            check (! d.update (s).has_value(), "only the first bass key");
            s.pattern = 0; s.drums = true;
            same (title (d.update (s)), std::string ("Drums ON!"));
            std::vector<std::string> choruses, breaks;
            for (int round = 0; round < 5; ++round)
            {
                s.pattern = 1;  d.update (s);                                          // a verse
                s.pattern = 5;  if (auto m = d.update (s)) choruses.push_back (m->title);   // verse -> chorus
                s.pattern = 10; if (auto m = d.update (s)) breaks.push_back (m->title);     // -> break
            }
            same (jung::text::join (choruses, "|"), std::string ("Chorus!|Here Comes the Chorus!|Lift Off!"), "the first 3 choruses");
            same (jung::text::join (breaks, "|"), std::string ("Break It Down!|Breakdown!|Drop!"), "the first 3 breaks");
            s.pattern = 6;
            check (! d.update (s).has_value(), "break -> chorus is no verse -> chorus");
            // A preset that also turns the drums synth: only the preset.
            s.presetSerial++; s.preset = jung::presetIndex ("Techstep (Synth)"); s.synthKit = true;
            auto m = d.update (s);
            same (title (m), std::string ("Into the Dark!"));
            check (m && jung::text::contains (m->subtitle, "Electronic D&B") && m->icon == Icon::electronic, m ? m->subtitle : std::string());
            check (! d.update (s).has_value(), "and no synth-drums message after it");
            s.synthKit = false;   // the KIT menu: real drums
            same (title (d.update (s)), std::string ("Real Drums!"));
            s.synthKit = true;
            same (title (d.update (s)), std::string ("Synth Drums!"), "every switch");
            s.polyLevel = 2;
            same (title (d.update (s)), std::string ("Extra Polyrhythm!"));
            s.polyLevel = 0; d.update (s); s.polyLevel = 1;
            check (! d.update (s).has_value(), "level 1 after level 2 was shown");
            s.styleLevel = 1;
            same (title (d.update (s)), std::string ("Full Throttle!"));
            s.modWheel = 0.5f;
            check (! d.update (s).has_value(), "the wheel's first use was its top");
            s.pitchWheel = 0.8f;
            same (title (d.update (s)), std::string ("Bend It Up!"));
            s.pitchWheel = -0.8f;
            same (title (d.update (s)), std::string ("Bend It Down!"), "up and down each once");
            s.pitchWheel = 0.9f;
            check (! d.update (s).has_value());
            // Switched off and on again: the counts start over, what is already going on is not announced.
            d.start (s);
            s.bassKeyPresses++;
            same (title (d.update (s)), std::string ("Bass ON!"), "first again");
            s.pattern = 1; d.update (s); s.pattern = 5;
            same (title (d.update (s)), std::string ("Chorus!"));
            {   // 0.59.0: bass pressure, the mod wheel's first use, the bass's kind
                Detector e;
                Snapshot t;
                t.bassKind = 1;
                e.start (t);
                t.modWheel = 0.3f;
                same (title (e.update (t)), std::string ("Turn It Up!"));
                t.styleLevel = 1;
                same (title (e.update (t)), std::string ("Full Throttle!"), "its top is a card of its own");
                t.bassPressureLevel = 1;
                same (title (e.update (t)), std::string ("Human Bass!"));
                t.bassPressureLevel = 2;
                same (title (e.update (t)), std::string ("Walking Bass!"));
                t.bassPressureLevel = 0; e.update (t); t.bassPressureLevel = 2;
                check (! e.update (t).has_value(), "once each");
                t.bassKind = 2;
                same (title (e.update (t)), std::string ("Upright Bass!"));
                t.bassKind = 1;
                same (title (e.update (t)), std::string ("Electric Bass!"));
                t.bassKind = 2;
                check (! e.update (t).has_value(), "the first time each");
                t.bassKind = 0;
                same (title (e.update (t)), std::string ("Synth Bass!"));
                t.presetSerial++; t.preset = jung::presetIndex ("Big Apple"); t.bassKind = 2;
                same (title (e.update (t)), std::string ("Big Apple Funk!"), "a preset's own bass change: the preset");
                check (! e.update (t).has_value());
                e.start (t);
                t.bassKind = 0;
                same (title (e.update (t)), std::string ("Synth Bass!"), "first again after switching on");
            }
            for (const auto& pr : jung::factoryPresets())
            {
                check (! groupOf (pr.name).empty(), pr.name);
                check (presetLine (pr.name) != pr.name, std::string ("a line for ") + pr.name);
            }
        }

        section ("Showoff (0.58.0): the toggle (off by default), a bass key through the plugin, every card drawn");
        {
            TestJung p;
            TestWindow t (p);
            auto& w = t.w;
            auto& button = w.getShowoffButton();
            check (button.isVisible() && ! button.getToggleState() && p.engine.showoffMode.load() == 0, "off by default");
            same (button.getButtonText(), std::string ("SHOWOFF"));
            render (p, { { 0.0, 40 - jung::JungEngine::firstTestNote } }, 0.1);   // a bass key while off
            w.refreshNow();
            check (! w.getShowoffOverlay().isShowing(), "off: nothing shown");
            button.click();   // 0.65.0: Off -> SHOWOFF 1
            check (p.engine.showoffMode.load() == 1 && button.getToggleState());
            same (button.getButtonText(), std::string ("SHOWOFF 1"));
            w.refreshNow();
            check (! w.getShowoffOverlay().isShowing(), "switching on announces nothing");
            render (p, { { 0.0, 43 - jung::JungEngine::firstTestNote } }, 0.1, 512, false);   // another bass key
            w.refreshNow();
            check (w.getShowoffOverlay().isShowing(), "a bass key after switching on");
            same (w.getShowoffOverlay().current().title, std::string ("Bass ON!"));
            check (! w.getShowoffOverlay().getInterceptsMouseClicks(), "the card never takes a click");
            p.engine.applyPreset (jung::presetIndex ("Big Apple"));
            w.refreshNow();
            same (w.getShowoffOverlay().current().title, std::string ("Big Apple Funk!"), "a new card replaces the old");
            if (! outputFolder().empty())
            {
                using jung::showoff::Icon;
                const std::pair<jung::showoff::Message, const char*> cards[] {
                    { { "Bass ON!", "The left hand sets the key, Jung plays the line", Icon::bass }, "bass" },
                    { { "Drums ON!", "Locked to the bar, in time with Logic", Icon::drums }, "drums" },
                    { { "Here Comes the Chorus!", "Ride cymbal up, energy up", Icon::chorus }, "chorus" },
                    { { "Break It Down!", "From the groove into the break", Icon::breakdown }, "break" },
                    { { "Real Drums!", "Sticks, skins and cymbals", Icon::acoustic }, "acoustic" },
                    { { "Synth Drums!", "Every drum straight from the oscillators", Icon::synth }, "synth" },
                    { { "Extra Polyrhythm!", "Press harder: kicks and snares on big triplets", Icon::polyrhythm }, "polyrhythm" },
                    { { "Full Throttle!", "Mod wheel to the top: rolls and double-time", Icon::rolls }, "rolls" },
                    { { "Bend It Up!", "The pitch wheel bends every drum, live", Icon::bend }, "bend" },
                    { { "Bend It Down!", "Down in pitch, down in the floor", Icon::bendDown }, "bend_down" },
                    { { "Turn It Up!", "The mod wheel brings in more notes", Icon::modWheel }, "mod_wheel" },
                    { { "Walking Bass!", "Press a bass key harder: walking lines and runs", Icon::bassPressure }, "bass_pressure" },
                    { { "Upright Bass!", "A double bass, plucked: wood and twang", Icon::upright }, "upright" },
                    { { "Synth Bass!", "Oscillators, filter and a sub underneath", Icon::synthBass }, "synth_bass" },
                    { { "Drill 'n' Bass!", "Fusion  \xc2\xb7  Pushy", Icon::fusion }, "fusion" },
                    { { "Original Junglist!", "Jungle  \xc2\xb7  Classic Jungle", Icon::jungle }, "jungle" },
                    { { "Keep It Rolling!", "Drum & Bass  \xc2\xb7  Rollers (Classic Kit)", Icon::dnb }, "dnb" },
                    { { "Circuit Two-Step!", "Electronic D&B  \xc2\xb7  Two-Step (Synth Kit)", Icon::electronic }, "electronic" },
                    { { "Wobble Wobble!", "Dubstep  \xc2\xb7  Wobble Dubstep (Synth)", Icon::dubstep }, "dubstep" },
                    { { "Sixteenth Note Heaven!", "Funk  \xc2\xb7  Tower of Shower", Icon::funk }, "funk" } };
                for (const auto& [msg, name] : cards)
                {
                    w.getShowoffOverlay().show (msg);
                    w.getShowoffOverlay().setFrozenAt (1000.0);
                    const auto file = outputFolder() / "showoff" / (std::string (name) + ".png");
                    std::error_code ec;
                    std::filesystem::create_directories (file.parent_path(), ec);
                    std::filesystem::remove (file, ec);
                    check (jung::kit::snapshot (w, file, 1.0f), file.filename().string());
                }
            }
        }
    }
};

//==============================================================================
// Showoff 2 (0.65.0): the stage with a drummer and a bassist.
struct ShowoffStageSuite final : Suite
{
    ShowoffStageSuite() : Suite ("Showoff 2", "R10") {}

    void run() override
    {
        using Stage = jung::window::ShowoffStage;
        section ("The button cycles Off, 1, 2, Off; in 2 the stage shows while playing and takes the messages");
        {
            TestJung p;
            TestWindow t (p);
            auto& w = t.w;
            auto& button = w.getShowoffButton();
            auto& stage = w.getShowoffStage();
            button.click();
            button.click();
            check (p.engine.showoffMode.load() == 2 && button.getToggleState());
            same (button.getButtonText(), std::string ("SHOWOFF 2"));
            w.refreshNow();
            check (! stage.isShowing(), "nothing playing: no stage");
            render (p, { { 0.0, 40 - jung::JungEngine::firstTestNote }, { 0.0, 72 - jung::JungEngine::firstTestNote } }, 1.0);
            w.refreshNow();
            check (stage.isShowing(), "a pattern and a bass key: the stage is up");
            check (jung::text::startsWith (stage.drumsText(), "drums: ") && ! jung::text::contains (stage.drumsText(), "waiting"), stage.drumsText());
            check (jung::text::startsWith (stage.bassText(), "bass: ") && ! jung::text::contains (stage.bassText(), "waiting"), stage.bassText());
            check (stage.getY() >= 56, "below the top bar");
            check (stage.getInterceptsMouseClicks(), "the card takes clicks (nothing hidden underneath is touched)");
            p.engine.applyPreset (jung::presetIndex ("Big Apple"));
            w.refreshNow();
            check (stage.hasMessage(), "a message goes to the strip");
            same (stage.currentMessage().title, std::string ("Big Apple Funk!"));
            check (! w.getShowoffOverlay().isShowing(), "no Showoff 1 card in mode 2");
            button.click();
            check (p.engine.showoffMode.load() == 0 && ! button.getToggleState() && ! stage.isVisible(), "back to Off");
            same (button.getButtonText(), std::string ("SHOWOFF"));
        }
        section ("Timing: up while playing, held 2 s after, faded by 2.35 s; hits move only the player that played");
        {
            jung::kit::setDesignScale (1.0f);
            Stage stage;
            stage.setBounds (0, 0, 1280, 672);
            Stage::Input in;
            in.title = "Verse 1";
            stage.update (in, 0.0);
            check (! stage.isShowing());
            in.drums = true;
            in.voiceHits[1] = 1;
            stage.update (in, 1000.0);
            check (stage.isShowing());
            same (stage.drumsText(), std::string ("drums: snare"));
            check (jung::text::contains (stage.bassText(), "waiting"), "the bassist waits");
            in.drums = false;
            stage.update (in, 1100.0);
            stage.update (in, 3000.0);
            check (stage.isShowing(), "held for 2 s");
            stage.update (in, 3200.0);
            check (stage.isShowing(), "fading");
            stage.update (in, 3500.0);
            check (! stage.isShowing(), "gone after the fade");
        }
        section ("0.65.2: a ghost note is a small tap, a backbeat a full stroke");
        {
            Stage stage;
            stage.setBounds (0, 0, 1280, 672);
            Stage::Input in;
            stage.update (in, 0.0);
            in.drums = true;
            in.voiceHits[4] = 1;              // the ghost voice
            in.voiceVelocity[4] = 0.35f;
            stage.update (in, 1000.0);
            const float ghostVoice = stage.snareStroke();
            in.voiceHits[1] = 1;              // a soft snare (a ghost on the snare voice)
            in.voiceVelocity[1] = 0.35f;
            stage.update (in, 2000.0);
            const float softSnare = stage.snareStroke();
            in.voiceHits[1] = 2;              // the backbeat
            in.voiceVelocity[1] = 1.0f;
            stage.update (in, 3000.0);
            const float backbeat = stage.snareStroke();
            note ("snare stroke: ghost voice " + jung::text::fixed (ghostVoice, 2) + ", soft snare " + jung::text::fixed (softSnare, 2)
                  + ", backbeat " + jung::text::fixed (backbeat, 2));
            check (ghostVoice > 0.0f && ghostVoice <= 0.35f, "the ghost voice: a small tap");
            check (softSnare > 0.0f && softSnare <= 0.35f, "a soft snare: a small tap");
            near (backbeat, 1.0f, 0.01f, "the backbeat: a full stroke");
        }
        if (! outputFolder().empty())
        {
            section ("Screenshots: both playing, drums only, bass only (test-output/showoff2)");
            TestJung p;
            TestWindow t (p);
            auto& w = t.w;
            w.getShowoffButton().click();
            w.getShowoffButton().click();
            auto& stage = w.getShowoffStage();
            auto shot = [&] (bool drums, bool bass, const char* name, bool withMessage, int cymbalVoice = 6)
            {
                stage.hideNow();
                Stage::Input in;
                in.title = drums ? "Chorus 5 \xc2\xb7 Ride Drive" : "Bass line \xc2\xb7 Fusion Funk";
                in.info = "Produce \xc2\xb7 132 BPM 4/4";
                in.bassKey = "E dorian";
                in.bassNote = 43;
                stage.update (in, 0.0);
                in.drums = drums;
                in.bass = bass;
                stage.update (in, 700.0);   // faded in before the hit (1.4.0)
                in.voiceHits[0] = in.voiceHits[1] = in.voiceHits[(size_t) cymbalVoice] = 1;
                in.bassHits = 1;
                if (withMessage)
                    stage.showMessage ({ "Here Comes the Chorus!", "Ride cymbal up, energy up", jung::showoff::Icon::chorus }, 500.0);
                stage.update (in, 1000.0);
                stage.update (in, 1020.0);   // a hit 20 ms ago: the strike pose
                const auto file = outputFolder() / "showoff2" / (std::string (name) + ".png");
                std::error_code ec;
                std::filesystem::create_directories (file.parent_path(), ec);
                std::filesystem::remove (file, ec);
                check (jung::kit::snapshot (w, file, 1.0f), file.filename().string());
            };
            shot (true, true, "both", true);
            shot (true, false, "drums_only", false);
            shot (false, true, "bass_only", true);
            shot (true, true, "hihat", false, 2);   // 0.65.1: the cymbal hand crosses to the hi-hat
        }
    }
};

OutputRoutingSuite outputRoutingSuite;
PresetKeySuite presetKeySuite;
ShowoffStageSuite showoffStageSuite;
} // namespace
