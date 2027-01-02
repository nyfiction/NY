// The checks of MugSynthTool.cpp (included at its end, so the helpers above are in scope).

namespace
{
// What a parameter holds after being set to `value` (clamped, snapped), without changing it.
float snappedLike (MS::Parameter& p, float v)
{
    const float before = p.getValue();
    p.setValue (v);
    const float after = p.getValue();
    p.setValue (before);
    return after;
}

std::string join (const std::vector<std::string>& v, const char* sep = " | ")
{
    std::string r;
    for (const auto& s : v) r += (r.empty() ? "" : sep) + s;
    return r;
}

// The XML inside a song saved by the JUCE builds (an 8-byte header, then the text).
std::string xmlOfJuceSong (const std::string& bytes) { return bytes.size() > 8 ? bytes.substr (8) : std::string(); }

// The <PARAM id="..." value="..."/> entries of that XML.
std::vector<std::pair<std::string, double>> paramsOfJuceSong (const std::string& xml)
{
    std::vector<std::pair<std::string, double>> r;
    for (size_t at = xml.find ("<PARAM "); at != std::string::npos; at = xml.find ("<PARAM ", at + 1))
    {
        const auto end = xml.find ("/>", at);
        const std::string tag = xml.substr (at, end - at);
        auto attr = [&tag] (const char* name) -> std::string
        {
            const std::string key = std::string (" ") + name + "=\"";
            const auto a = tag.find (key);
            if (a == std::string::npos) return {};
            const auto b = tag.find ('"', a + key.size());
            return tag.substr (a + key.size(), b - a - key.size());
        };
        r.push_back ({ attr ("id"), std::strtod (attr ("value").c_str(), nullptr) });
    }
    return r;
}

// Songs saved by the JUCE builds (Tools/fixtures/juce-songs, made by 1.3.0 before JUCE left the project): every
// parameter loads exactly as written in the song, the preset index comes back, a song from before 0.24.0 is migrated
// and keeps its User preset name (when that preset exists).
bool runJuceSongTests (const fs::path& songs)
{
    int files = 0, presetsBad = 0, notAsSaved = 0, values = 0;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator (songs, ec))
    {
        const auto name = entry.path().filename().string();
        const auto dash = name.find ("-preset");
        if (name.rfind ("song", 0) != 0 || dash == std::string::npos) continue;
        ++files;
        const int wantPreset = std::atoi (name.c_str() + dash + 7);
        const std::string bytes = readFile (entry.path());
        Synth m;
        if (! mug::ms::loadJuceState (m, bytes) || m.currentProgram() != wantPreset || ! m.currentUserPreset().empty())
            ++presetsBad;
        for (const auto& [pid, saved] : paramsOfJuceSong (xmlOfJuceSong (bytes)))
            if (auto* p = m.params.find (pid))
            {
                ++values;
                if (p->getValue() != snappedLike (*p, (float) saved)) ++notAsSaved;
            }
    }
    // Before 0.24.0: Narrow Pulse (wave 4), no PW values, preset 37, User preset "My Brass".
    const fs::path folder = fs::temp_directory_path() / "MugSynthTool-song-user-presets";
    fs::remove_all (folder, ec);
    const auto keep = UserPresetFiles::folderOverride();
    UserPresetFiles::folderOverride() = folder;
    const std::string old = readFile (songs / "song-pre0.24.mugsong");
    Synth without;
    const bool loadedWithout = mug::ms::loadJuceState (without, old);
    { Synth maker; maker.saveUserPreset ("My Brass"); }
    Synth with;
    const bool loadedWith = mug::ms::loadJuceState (with, old);
    fs::remove_all (folder, ec);
    UserPresetFiles::folderOverride() = keep;
    const bool oldGood = loadedWithout && loadedWith && with.currentProgram() == 37 && with.currentUserPreset() == "My Brass"
                      && without.currentUserPreset().empty() && value (with, mug::id::osc1Wave) == 3.0f
                      && value (with, mug::id::osc1Pw) == 10.0f && value (with, mug::id::osc2Pw) == 30.0f
                      && value (with, mug::id::cutoff) == 432.0f;
    const bool good = files >= 8 && presetsBad == 0 && notAsSaved == 0 && values > 1000 && oldGood;
    std::printf ("songs saved by the JUCE builds: %d songs, %d values, every one as saved: %s (%d differ); preset index wrong %d; "
                 "pre-0.24 song migrated, User preset name kept (dropped when the preset is gone): %s  %s\n",
                 files, values, notAsSaved == 0 ? "yes" : "NO", notAsSaved, presetsBad, oldGood ? "yes" : "NO",
                 good ? "ok" : "<-- FAIL");
    return good;
}

// The PNG's size, from its header.
std::pair<int, int> pngSize (const std::vector<unsigned char>& png)
{
    if (png.size() < 24) return { 0, 0 };
    auto be = [&png] (size_t at) { return (int) ((png[at] << 24) | (png[at + 1] << 16) | (png[at + 2] << 8) | png[at + 3]); };
    return { be (16), be (20) };
}

bool savePng (MugEditorMS& editor, const fs::path& file, float scale = 2.0f)
{
    editor.tick();
    return writeBytes (file, editor.snapshotPNG (scale));
}

bool runChecks (const fs::path& outDir, bool writeWavs, const fs::path& songs)
{
    auto wavFile = [&] (const fs::path& f) { return writeWavs ? f : fs::path(); };   // empty = don't write
    const auto emptyUserFolder = UserPresetFiles::folderOverride();
    bool ok = true;
    std::error_code ec;

    // Same check auval does: setting a parameter to its default and reading it back must give exactly the same number.
    // Also: names and defaults as ParamSpecs.h says.
    {
        Synth proc;
        int differ = 0;
        for (const auto& spec : mug::parameterSpecs())
        {
            auto* p = proc.params.find (spec.id);
            if (p == nullptr || p->name() != spec.name || p->defaultValue() != spec.def)
            {
                std::printf ("parameter %s: missing, or its name / default differs\n", spec.id);
                ++differ;
                continue;
            }
            // The Audio Unit passes plain values (auval sets each default and reads it back; Tools/validate.sh runs it).
            const float def = p->defaultValue();
            p->setValue (def);
            if (p->getValue() != def)
            {
                std::printf ("default round-trip mismatch: %s (%.9f -> %.9f)\n", p->name().c_str(), def, p->getValue());
                ++differ;
            }
        }
        std::printf ("parameters: %d, names / defaults / default round trip: %s\n", (int) proc.params.all().size(), differ == 0 ? "ok" : "FAILED");
        ok &= differ == 0;
    }

    // A new instance starts on Twin Horizons (0.8.0), and the preset index survives a save/restore of the song
    // state (so the menu shows the right name after reloading).
    {
        MugSynthMS fresh;
        const int th = mug::presetIndex ("Twin Horizons");
        bool good = fresh.currentProgram() == th && th > 0;
        for (const auto& [pid, v] : mug::factoryPresets()[(size_t) th].values)
        {
            auto* param = fresh.params.find (pid);
            good &= param != nullptr && std::abs (param->getValue() - v) < 1e-3f * (1 + std::abs (v));
        }
        Synth saver;
        const int android = mug::presetIndex ("Android");
        saver.setCurrentProgram (android);
        const std::string song = saver.saveState (MS::StateContext::Session);
        MugSynthMS loader;            // starts on Twin Horizons
        loader.loadState (song, MS::StateContext::Session);
        good &= android > 0 && loader.currentProgram() == android
             && value (loader, mug::id::cutoff) == value (saver, mug::id::cutoff);
        std::printf ("default preset: new instance = %s, state round trip keeps \"%s\": %s\n",
                     fresh.programName (fresh.currentProgram()).c_str(), loader.programName (loader.currentProgram()).c_str(),
                     good ? "ok" : "FAILED");
        ok &= good;
    }

    // Preset 0 must be exactly the parameter defaults (Synth relies on it).
    {
        MugSynthMS proc;
        proc.setCurrentProgram (0);
        bool good = true;
        for (const auto& p : proc.params.all())
            good &= p->getValue() == p->defaultValue();
        std::printf ("preset 0 (%s) = parameter defaults: %s\n", proc.programName (0).c_str(), good ? "ok" : "FAILED");
        ok &= good;
    }

    // PRESET menu (0.9.0 sub-menus; 0.10.0 tick fix): one sub-menu per category, every preset exactly once, no "Init".
    // When the menu opens, exactly the current preset's category is ticked and the preset is ticked inside it - also
    // right after choosing a preset in another category from the menu.
    {
        MugSynthMS proc;
        proc.setCurrentProgram (mug::presetIndex ("Android"));
        MugEditorMS editor (proc);
        editor.tick();
        bool good = true;
        std::string report, leaders;
        auto check = [&] (const std::string& wantCategory, const std::string& wantPreset)
        {
            std::vector<std::string> cats, ticked, tickedPresets;
            std::vector<std::string> seen;
            for (const auto& entry : editor.presetMenu())
            {
                cats.push_back (entry.text);
                if (entry.items.empty() && entry.text != "User") { good = false; continue; }
                // 0.19.0 / 0.20.0: some presets lead their category, in a fixed order
                const auto wantFirst = mug::presetsFirstInMenu (entry.text);
                if (! wantFirst.empty())
                {
                    std::vector<std::string> firstN;
                    for (size_t k = 0; k < wantFirst.size() && k < entry.items.size(); ++k) firstN.push_back (entry.items[k].first);
                    good &= firstN == std::vector<std::string> (wantFirst.begin(), wantFirst.end());
                    if (leaders.find (entry.text) == std::string::npos) leaders += entry.text + " starts " + join (firstN, ", ") + "; ";
                }
                if (entry.ticked) ticked.push_back (entry.text);
                for (const auto& [text, t] : entry.items)
                {
                    if (entry.text != "User") seen.push_back (entry.text + ": " + text);
                    if (t) tickedPresets.push_back (text);
                }
            }
            std::vector<std::string> all;
            for (const auto& p : mug::factoryPresets()) all.push_back (p.displayName());
            std::sort (all.begin(), all.end());
            std::sort (seen.begin(), seen.end());
            const auto has = [&cats] (const char* c) { return std::find (cats.begin(), cats.end(), c) != cats.end(); };
            good &= seen == all && ! has ("Init") && ! has ("Perc")   // Keys: gone in 0.14.0, back in 1.6.8 with new presets
                 && ticked == std::vector<std::string> { wantCategory } && tickedPresets == std::vector<std::string> { wantPreset }
                 && editor.presetBoxText() == wantPreset;
            report += join (cats, " ") + " | " + join (ticked, ",") + " > " + join (tickedPresets, ",") + "; ";
        };
        check ("Brass", "Android");
        // The user picks Cowbell from the menu; the panel's timer runs straight after.
        editor.choose (mug::presetIndex ("Cowbell") + 1);
        editor.tick();
        good &= proc.currentProgram() == mug::presetIndex ("Cowbell");
        check ("Drums", "Cowbell");
        // Every preset, chosen from the menu: loaded, and exactly its own category ticked.
        int fails = 0;
        std::string firstFail;
        const auto& presets = mug::factoryPresets();
        for (int i = 0; good && i < (int) presets.size(); ++i)
        {
            editor.choose (i + 1);
            editor.tick();
            const std::string before = report;
            const bool wasGood = good;
            check (presets[(size_t) i].category, presets[(size_t) i].name);
            report = before;
            if (! good || proc.currentProgram() != i)
            {
                ++fails;
                if (firstFail.empty()) firstFail = presets[(size_t) i].displayName();
            }
            good = wasGood;
        }
        good &= fails == 0;
        // Re-choosing the current preset reloads it (0.32.1): a tweaked knob goes back.
        const int cs = mug::presetIndex ("Crossed Squares");
        editor.choose (cs + 1);
        const float presetCut = value (proc, mug::id::cutoff);
        setParam (proc, mug::id::cutoff, 5000.0f);
        editor.choose (cs + 1);
        editor.tick();
        const bool reloadOk = value (proc, mug::id::cutoff) == presetCut && proc.currentProgram() == cs;
        good &= reloadOk;
        // 0.36.0: the menu opens and closes without a choice (Escape, or a click elsewhere).
        const int before = proc.currentProgram();
        const bool opened = editor.openPresetMenu() && editor.isPresetMenuOpen();
        savePng (editor, outDir / "mug_gui_menu.png");
        editor.closePresetMenu();
        const bool closeOk = opened && ! editor.isPresetMenuOpen() && proc.currentProgram() == before;
        good &= closeOk;
        std::printf ("preset menu opens and closes with no choice: %s\n", closeOk ? "yes" : "NO");
        std::printf ("preset menu: %s%s every preset chosen from the menu loads with its category ticked (%d of %d%s); "
                     "re-choosing a tweaked preset reloads it: %s; %s\n",
                     report.c_str(), leaders.c_str(), (int) presets.size() - fails, (int) presets.size(),
                     firstFail.empty() ? "" : (", first failure " + firstFail).c_str(), reloadOk ? "yes" : "no", good ? "ok" : "FAILED");
        ok &= good;
    }

    // The preset browser (1.4.14, PresetViews): two groupings, ROLE (the categories) and CHARACTER (presetCharacters);
    // every preset in one category of each; opened on the current preset's category in the chosen grouping, that tab
    // marked in both; a row's click loads it; < > step in the browser's order; a User preset's x sends it to the Trash.
    {
        bool good = true;
        std::string why;
        auto expect = [&] (const char* what, bool cond) { if (! cond) { good = false; why += std::string (what) + "; "; } };
        // every factory preset has a CHARACTER, and the table names no preset that isn't there
        const auto characters = mug::presetCharacters();
        int noCharacter = 0;
        std::map<std::string, int> perCharacter;
        for (const auto& pr : mug::factoryPresets())
        {
            const auto c = mug::presetCharacter (pr.name);
            if (std::find (characters.begin(), characters.end(), c) == characters.end()) { ++noCharacter; why += std::string (pr.name) + " has no character; "; }
            else ++perCharacter[c];
        }
        expect ("every preset has a character", noCharacter == 0);

        MugSynthMS proc;
        proc.setCurrentProgram (mug::presetIndex ("Glass Cathedral"));
        MugEditorMS editor (proc);
        editor.tick();
        // ROLE: opens on PAD, every row a Pad, Glass Cathedral among them; CHARACTER marked on MORPH
        expect ("opens", editor.openPresetMenu());
        const int padTab = editor.browserTab();
        expect ("ROLE opens on PAD", editor.browserAxis() == 0 && editor.browserTabLabel (0, padTab) == "PAD");
        expect ("PAD marked", editor.browserMarkedTab (0) == padTab);
        expect ("MORPH marked in CHARACTER", editor.browserTabLabel (1, editor.browserMarkedTab (1)) == "MORPH");
        const auto padRows = editor.browserRows();
        bool allPads = ! padRows.empty(), hasGc = false;
        for (int f : padRows)
        {
            allPads &= f >= 0 && std::string (mug::factoryPresets()[(size_t) f].category) == "Pad";
            hasGc |= f == mug::presetIndex ("Glass Cathedral");
        }
        expect ("PAD rows are the pads", allPads && hasGc);
        expect ("bar shows PAD", editor.presetBarCategory() == "PAD" && editor.presetBoxText() == "Glass Cathedral");
        savePng (editor, outDir / "mug_gui_presets.png");
        // CHARACTER: the toggle shows MORPH, every row a morph preset; the bar's category follows the grouping
        editor.setBrowserAxis (1);
        expect ("CHARACTER opens on MORPH", editor.browserAxis() == 1 && editor.browserTabLabel (1, editor.browserTab()) == "MORPH");
        bool allMorph = true;
        for (int f : editor.browserRows()) allMorph &= mug::presetCharacter (mug::factoryPresets()[(size_t) f].name) == "Morph";
        expect ("MORPH rows are the morph presets", allMorph && (int) editor.browserRows().size() == perCharacter["Morph"]);
        expect ("bar shows MORPH", editor.presetBarCategory() == "MORPH");
        savePng (editor, outDir / "mug_gui_presets_character.png");
        // a click on a row loads it and closes the browser
        const auto rows = editor.browserRows();
        const int pick = rows.size() > 2 ? rows[2] : -1;
        editor.browserClickRow (2);
        editor.tick();
        expect ("a row's click loads it", pick >= 0 && proc.currentProgram() == pick && ! editor.isPresetMenuOpen());
        // < >: the browser's order (the menu's: categories, each one's leaders first), wrapping round
        proc.setCurrentProgram (mug::presetIndex ("Basic Saws"));
        editor.tick();
        editor.stepPreset (1);
        const auto leadOrder = mug::presetMenuOrder ("Lead");
        const auto basicAt = std::find (leadOrder.begin(), leadOrder.end(), mug::presetIndex ("Basic Saws"));
        expect ("> steps in the menu's order", basicAt != leadOrder.end() && basicAt + 1 != leadOrder.end() && proc.currentProgram() == *(basicAt + 1));
        editor.stepPreset (-1);
        expect ("< steps back", proc.currentProgram() == mug::presetIndex ("Basic Saws"));
        // a User preset's x: to the Trash (a folder of the test's own), the sound kept, no longer "the User preset"
        const auto keepFolder = UserPresetFiles::folderOverride(), keepTrash = UserPresetFiles::trashOverride();
        const auto scratch = fs::temp_directory_path() / "mugsynth-browser-test";
        fs::remove_all (scratch);
        fs::create_directories (scratch / "presets");
        fs::create_directories (scratch / "trash");
        UserPresetFiles::folderOverride() = scratch / "presets";
        UserPresetFiles::trashOverride() = scratch / "trash";
        setParam (proc, mug::id::cutoff, 3333.0f);
        proc.saveUserPreset ("Gone Pad");
        editor.tick();
        expect ("saved", proc.currentUserPreset() == "Gone Pad" && fs::exists (scratch / "presets" / "Gone Pad.mugpreset"));
        editor.deleteUserPreset ("Gone Pad");
        expect ("to the Trash", ! fs::exists (scratch / "presets" / "Gone Pad.mugpreset") && fs::exists (scratch / "trash" / "Gone Pad.mugpreset"));
        expect ("forgotten, sound kept", proc.currentUserPreset().empty() && value (proc, mug::id::cutoff) == 3333.0f);
        UserPresetFiles::folderOverride() = keepFolder;
        UserPresetFiles::trashOverride() = keepTrash;
        fs::remove_all (scratch);
        std::string counts;
        for (const auto& c : characters) counts += c + " " + std::to_string (perCharacter[c]) + ", ";
        std::printf ("preset browser: ROLE / CHARACTER (%s), opens on the current preset's tab, marked in both, rows load, "
                     "< > step, x to the Trash: %s%s\n", counts.c_str(), good ? "ok" : "FAILED: ", why.c_str());
        ok &= good;
    }

    // User presets (0.20.0): SAVE / SAVE AS, enabled only after a change; save, overwrite, replace; load; a song
    // remembers the User preset. Uses a scratch folder, never the real presets.
    {
        const auto dir = fs::temp_directory_path() / "MugSynthTool-user-presets-test";
        fs::remove_all (dir, ec);
        UserPresetFiles::folderOverride() = dir;
        std::string report;
        bool good = true;
        auto expect = [&] (const char* what, bool cond) { if (! cond) { report += std::string (what) + " FAILED; "; good = false; } };
        auto cutoffHz = [] (MugSynthMS& p) { return value (p, mug::id::cutoff); };
        {
            Synth proc;
            MugEditorMS e (proc);
            e.tick();
            expect ("fresh preset unchanged", ! proc.isModifiedSincePresetLoad() && e.saveButtonText() == "SAVE AS" && ! e.isSaveEnabled());
            setParam (proc, mug::id::cutoff, 1234); e.tick();
            expect ("a change enables SAVE AS", proc.isModifiedSincePresetLoad() && e.isSaveEnabled());
            setParam (proc, mug::id::cutoff, 900); e.tick();
            expect ("moving back disables it", ! proc.isModifiedSincePresetLoad() && ! e.isSaveEnabled());
            setParam (proc, mug::id::cutoff, 1234); e.tick();
            savePng (e, outDir / "mug_gui_save_as.png");
            e.savePressed();
            expect ("SAVE AS asks for a name", e.openDialog() == MugEditorMS::Dialog::name && e.dialogNameText() == "Basic Saws");
            savePng (e, outDir / "mug_gui_save_name.png");
            e.nameChosen (1, "  Test Pad ");
            e.tick();
            expect ("saved and selected", fs::exists (UserPresetFiles::fileFor ("Test Pad")) && proc.currentUserPreset() == "Test Pad"
                                          && e.presetBoxText() == "Test Pad" && e.saveButtonText() == "SAVE" && ! e.isSaveEnabled()
                                          && e.openDialog() == MugEditorMS::Dialog::none);
            std::string tickedCat, tickedPreset;
            for (const auto& entry : e.presetMenu())
                if (entry.ticked)
                {
                    tickedCat = entry.text;
                    for (const auto& [text, t] : entry.items) if (t) tickedPreset = text;
                }
            expect ("menu: User > Test Pad ticked", tickedCat == "User" && tickedPreset == "Test Pad");
            setParam (proc, mug::id::cutoff, 2000); e.tick();
            e.savePressed();
            expect ("SAVE asks to overwrite", e.saveButtonText() == "SAVE" && e.openDialog() == MugEditorMS::Dialog::overwrite);
            savePng (e, outDir / "mug_gui_save_overwrite.png");
            e.overwriteChosen (1);
            proc.setCurrentProgram (0);
            expect ("factory preset clears User", proc.currentUserPreset().empty() && std::abs (cutoffHz (proc) - 900) < 1);
            expect ("load User preset", proc.loadUserPreset ("Test Pad") && std::abs (cutoffHz (proc) - 2000) < 1 && ! proc.isModifiedSincePresetLoad());
            // Save As with an existing name asks before replacing.
            proc.setCurrentProgram (0); setParam (proc, mug::id::cutoff, 500);
            e.nameChosen (1, "Test Pad");
            expect ("existing name asks to replace", e.openDialog() == MugEditorMS::Dialog::replace);
            e.replaceChosen (1, "Test Pad");
            expect ("replaced", proc.loadUserPreset ("Test Pad") && std::abs (cutoffHz (proc) - 500) < 1 && UserPresetFiles::names().size() == 1);
            // A song remembers the User preset; SAVE is enabled only if the song differs from it.
            const std::string clean = proc.saveState (MS::StateContext::Session);
            setParam (proc, mug::id::cutoff, 600);
            const std::string tweaked = proc.saveState (MS::StateContext::Session);
            Synth a, b;
            a.loadState (clean, MS::StateContext::Session);
            b.loadState (tweaked, MS::StateContext::Session);
            expect ("song keeps User preset", a.currentUserPreset() == "Test Pad" && ! a.isModifiedSincePresetLoad()
                                              && b.currentUserPreset() == "Test Pad" && b.isModifiedSincePresetLoad());
        }
        fs::remove_all (dir, ec);
        UserPresetFiles::folderOverride() = emptyUserFolder;
        std::printf ("user presets: SAVE AS off until a change, name dialog, save, menu tick, overwrite, replace, load, song state: %s%s\n",
                     report.c_str(), good ? "ok" : "FAILED");
        ok &= good;
    }

    // bright-filter features (0.11.0). Their defaults are the old sound (the per-preset numbers
    // below are unchanged); here each must actually do what it says.
    {
        bool good = true;
        // Share of the energy above 2 kHz (two 12 dB high-passes in series), relative to all of it.
        auto brightness = [] (const Audio& b)
        {
            mug::filters::HighPass12 h1, h2;
            const float g = mug::filters::HighPass12::coefficient (2000.0f, 48000.0);
            double hi = 0, all = 0;
            for (int n = 0; n < b.frames(); ++n)
            {
                const float x = b.at (0, n), y = h2.process (h1.process (x, g), g);
                hi += y * y; all += x * x;
            }
            return all > 0 ? hi / all : 0.0;
        };
        // 1. Filter Slope: 12 dB lets more of the harmonics above the cutoff through.
        Audio f24, f12;
        auto plain = [] (MugSynthMS& p) { setParam (p, mug::id::cutoff, 500); setParam (p, mug::id::contour, 0);
                                                 setParam (p, mug::id::emphasis, 0); };
        { Synth p; plain (p); render (p, {}, chord ({ 48, 55 }, 1.5), 2, &f24); }
        { Synth p; plain (p); setParam (p, mug::id::fSlope, 1);
          render (p, {}, chord ({ 48, 55 }, 1.5), 2, &f12); }
        const double bright = brightness (f12) / brightness (f24);
        // ... and stays sane at full emphasis and drive.
        Stats hot;
        { Synth p; setParam (p, mug::id::fSlope, 1); setParam (p, mug::id::emphasis, 1); setParam (p, mug::id::drive, 1);
          hot = render (p, {}, chord ({ 36, 48, 60, 72 }, 1.5), 2); }
        const bool slopeOk = bright > 4.0 && hot.finite && hot.peak < 1.5f;
        // 2. PWM: the LFO sweeping a square's width changes the sound.
        Audio sq, pwm;
        auto squareSetup = [] (MugSynthMS& p) { setParam (p, mug::id::osc1Wave, 2); setParam (p, mug::id::mixOsc2, 0);
                                                       setParam (p, mug::id::lfoRate, 2); setParam (p, mug::id::stLink, 1); };
        { Synth p; squareSetup (p); render (p, {}, chord ({ 48 }, 1.5), 2, &sq); }
        { Synth p; squareSetup (p); setParam (p, mug::id::lfoPw, 1); render (p, {}, chord ({ 48 }, 1.5), 2, &pwm); }
        const float pwmChange = relativeDifference (sq, pwm);
        const bool pwmOk = pwmChange > 0.05f;
        // 3. AT > Pitch: full pressure with AT > Pitch +100 % = +2 semitones (x 1.122 in frequency).
        auto pitchSetup = [] (MugSynthMS& p) { setParam (p, mug::id::osc1Wave, 0); setParam (p, mug::id::mixOsc2, 0);
                                                      setParam (p, mug::id::stLink, 1); setParam (p, mug::id::atFilter, 0);
                                                      setParam (p, mug::id::cutoff, 8000); setParam (p, mug::id::atPitch, 1); };
        Audio still, bent;
        { Synth p; pitchSetup (p); render (p, {}, chord ({ 57 }, 2.0), 2, &still); }
        { Synth p; pitchSetup (p); auto e = chord ({ 57 }, 2.0); addPressureRamp (e, 0.1, 0.4); render (p, {}, e, 2, &bent); }
        const double atRatio = crossingRate (bent, 1.0, 1.9) / crossingRate (still, 1.0, 1.9);
        const bool atOk = atRatio > 1.09 && atRatio < 1.16;
        // 4. Bend Range: the wheel fully up bends 2 semitones by default, 12 when set to 12.
        auto bendRatio = [&] (float range)
        {
            Player g;
            pitchSetup (g.proc);
            setParam (g.proc, mug::id::atPitch, 0);
            setParam (g.proc, mug::id::bendRange, range);
            g.at (0.0, Msg::on (1, 57, 100));
            g.at (0.5, Msg::bend (1, 16383));
            g.runUntil (1.5);
            return crossingRate (g.out, 1.0, 1.45) / crossingRate (g.out, 0.1, 0.45);
        };
        const double bend2 = bendRatio (2), bend12 = bendRatio (12);
        const bool bendOk = bend2 > 1.09 && bend2 < 1.16 && bend12 > 1.9 && bend12 < 2.1;
        good = slopeOk && pwmOk && atOk && bendOk;
        std::printf ("Bright-filter features: 12 dB energy above 2 kHz x%.1f (peak %.2f at full emphasis+drive) %s; PWM change %.0f%% %s; "
                     "AT > Pitch x%.3f %s; bend x%.3f (range 2) x%.3f (range 12) %s\n",
                     bright, hot.peak, slopeOk ? "ok" : "FAIL", pwmChange * 100.0f, pwmOk ? "ok" : "FAIL",
                     atRatio, atOk ? "ok" : "FAIL", bend2, bend12, bendOk ? "ok" : "FAIL");
        ok &= good;
    }

    // Oscillator stacks (0.12.0). STACK 1 = the old oscillator (all preset numbers unchanged);
    // here: PHASE really offsets the copies, SPREAD really detunes them, the level stays about
    // the same, and the cost stays small.
    {
        auto rms = [] (const Audio& b)
        {
            double e = 0;
            for (int n = 0; n < b.frames(); ++n) e += b.at (0, n) * b.at (0, n);
            return std::sqrt (e / std::max (1, b.frames()));
        };
        auto oneSaw = [] (MugSynthMS& p) { setParam (p, mug::id::mixOsc2, 0); setParam (p, mug::id::stLink, 1);
                                                  setParam (p, mug::id::stDrift, 0); setParam (p, mug::id::cutoff, 12000);
                                                  setParam (p, mug::id::contour, 0); setParam (p, mug::id::emphasis, 0);
                                                  setParam (p, mug::id::stFreePhase, 0); };
        // PHASE: two saws half a cycle apart = a saw an octave up (zero crossings double).
        Audio single, halfCycle, spread0, spread;
        { Synth p; oneSaw (p); render (p, {}, chord ({ 45 }, 1.5), 2, &single); }
        { Synth p; oneSaw (p); setParam (p, mug::id::osc1Stack, 1); setParam (p, mug::id::osc1Phase, 1);
          render (p, {}, chord ({ 45 }, 1.5), 2, &halfCycle); }
        const double phaseRatio = crossingRate (halfCycle, 0.5, 1.4) / crossingRate (single, 0.5, 1.4);
        // SPREAD: a 4-stack spread over 40 cents sounds different from an unspread one.
        { Synth p; oneSaw (p); setParam (p, mug::id::osc1Stack, 3); render (p, {}, chord ({ 45 }, 1.5), 2, &spread0); }
        { Synth p; oneSaw (p); setParam (p, mug::id::osc1Stack, 3); setParam (p, mug::id::osc1Spread, 40);
          render (p, {}, chord ({ 45 }, 1.5), 2, &spread); }
        const float spreadChange = relativeDifference (spread0, spread);
        const double levelRatio = rms (spread) / rms (single);   // a spread 4-stack vs one oscillator
        // Cost: Init chord with every oscillator a spread 4-stack vs plain, in multiples of real time.
        auto timeIt = [] (bool stacked, int voices = 8)
        {
            Synth p;
            if (stacked)
                for (const char* sid : { mug::id::osc1Stack, mug::id::osc2Stack, mug::id::osc3Stack }) setParam (p, sid, 3);
            for (const char* sid : { mug::id::osc1Spread, mug::id::osc2Spread, mug::id::osc3Spread }) setParam (p, sid, 30);
            if (stacked) setParam (p, mug::id::lfoSpread, 1.0f);   // 0.21.0: worst case includes the breathing stacks
            setParam (p, mug::id::mixOsc3, 0.5f);
            const auto t0 = std::chrono::steady_clock::now();
            std::vector<int> notes;
            for (int k = 0; k < voices; ++k)
                notes.push_back (voices == 8 ? std::array { 48, 52, 55, 59, 62, 65, 69, 72 }[(size_t) k] : 36 + 2 * k);
            render (p, {}, chord (notes, 3.5), 4);   // 8 voices (the old full count), or every voice (32 since 1.4.7)
            return 4.0 / secondsSince (t0);
        };
        const double plainSpeed = timeIt (false), stackSpeed = timeIt (true);
        const double plainFull = timeIt (false, mug::Engine::numVoices), stackFull = timeIt (true, mug::Engine::numVoices);
        std::printf ("all %d voices playing: plain %.1f%% of a core, all 4-stacks %.1f%% (must stay < 100%%): %s\n",
                     mug::Engine::numVoices, 100.0 / plainFull, 100.0 / stackFull, stackFull > 1.0 ? "ok" : "FAILED");
        ok &= stackFull > 1.0;
        // LFO > Spread (0.21.0): it must change a spread 4-stack, and do nothing to a plain oscillator.
        Audio breathing, plainSpread;
        { Synth p; oneSaw (p); setParam (p, mug::id::osc1Stack, 3); setParam (p, mug::id::osc1Spread, 40);
          setParam (p, mug::id::lfoSpread, 1.0f); setParam (p, mug::id::lfoRate, 2.0f); render (p, {}, chord ({ 45 }, 1.5), 2, &breathing); }
        { Synth p; oneSaw (p); setParam (p, mug::id::lfoSpread, 1.0f); render (p, {}, chord ({ 45 }, 1.5), 2, &plainSpread); }
        const float breathChange = relativeDifference (spread, breathing);
        const float plainBreath = relativeDifference (single, plainSpread);
        std::printf ("LFO > SPREAD: 4-stack changes %.0f%%, plain oscillator %.4f%%: %s\n", breathChange * 100.0f, plainBreath * 100.0f,
                     breathChange > 0.05f && plainBreath == 0.0f ? "ok" : "FAILED");
        ok &= breathChange > 0.05f && plainBreath == 0.0f;
        const bool good = phaseRatio > 1.9 && phaseRatio < 2.1 && spreadChange > 0.05f
                       && levelRatio > 0.6 && levelRatio < 1.6 && stackSpeed > 3.0;   // < 33% of one core, worst case (20 % until 1.4.8:
                                                                          // GitHub's shared Macs measured 21.8 % once)
        std::printf ("stacks: PHASE 1 on 2 saws = octave up x%.2f; SPREAD 40 ct change %.0f%%; 4-stack level x%.2f; "
                     "8 voices playing: plain %.1f%% of a core, all 4-stacks %.1f%%: %s\n",
                     phaseRatio, spreadChange * 100.0f, levelRatio, 100.0 / plainSpeed, 100.0 / stackSpeed, good ? "ok" : "FAILED");
        ok &= good;
    }

    // Stereo stacks (0.37.0): STEREO pans a stack's copies from left to right. (1) the mono sum stays the
    // same (exact at the oscillators; the filter's input saturation makes it "nearly"); (2) the sides now
    // differ and the correlation stays >= 0; (3) a PHASE-only stack (SPREAD 0), LINK on, and STACK 1 are
    // untouched, bit for bit.
    {
        float level = 1.0f;     // osc 1 level; quiet = the filter's input saturation stays out of it
        bool sameSides = true;  // Stereo Field FILTER / ENV OFFSET at 0: both sides' filters identical
        auto stackPatch = [&level, &sameSides] (MugSynthMS& p, float stack, float spread, float phase, float stereo, bool link)
        {
            setParam (p, mug::id::mixOsc1, level); setParam (p, mug::id::drive, 0);
            if (sameSides) { setParam (p, mug::id::stFilter, 0); setParam (p, mug::id::stEnv, 0); }
            setParam (p, mug::id::osc1Wave, 1); setParam (p, mug::id::mixOsc2, 0); setParam (p, mug::id::mixOsc3, 0);
            setParam (p, mug::id::stDetune, 0); setParam (p, mug::id::stDrift, 0); setParam (p, mug::id::cutoff, 6000);
            setParam (p, mug::id::osc1Stack, stack); setParam (p, mug::id::osc1Spread, spread);
            setParam (p, mug::id::osc1Phase, phase); setParam (p, mug::id::osc1Stereo, stereo);
            setParam (p, mug::id::stLink, link ? 1.0f : 0.0f);
        };
        auto renderWith = [&] (float stack, float spread, float phase, float stereo, bool link, Audio& out)
        {
            Synth p; stackPatch (p, stack, spread, phase, stereo, link);
            render (p, {}, chord ({ 48, 55 }, 2.0), 3, &out);
        };
        auto monoOf = [] (const Audio& b)
        {
            Audio m; m.resize (b.frames());   // the mono sum on both channels
            for (int n = 0; n < b.frames(); ++n)
            { const float v = b.at (0, n) + b.at (1, n); m.set (0, n, v); m.set (1, n, v); }
            return m;
        };
        auto sidesDiffer = [] (const Audio& b)
        {
            double d = 0, e = 0;
            for (int n = 0; n < b.frames(); ++n)
            { const double l = b.at (0, n), r = b.at (1, n); d += (l - r) * (l - r); e += (l + r) * (l + r); }
            return e > 0 ? std::sqrt (d / e) : 0.0;   // side / mid, as a ratio
        };
        auto corrOf = [] (const Audio& b)
        {
            double lr = 0, ll = 0, rr = 0;
            for (int n = 0; n < b.frames(); ++n)
            { const double l = b.at (0, n), r = b.at (1, n); lr += l * r; ll += l * l; rr += r * r; }
            return lr / std::sqrt (std::max (1e-30, ll * rr));
        };
        Audio c0, c1, ph0, ph1, lk0, lk1, one0, one1, half;
        renderWith (3, 30, 0, 0, false, c0); renderWith (3, 30, 0, 1, false, c1); renderWith (3, 30, 0, 0.5f, false, half);
        const float monoChange = relativeDifference (monoOf (c0), monoOf (c1));   // full level: saturation differs per side
        level = 0.05f;
        Audio q0, q1;
        renderWith (3, 30, 0, 0, false, q0); renderWith (3, 30, 0, 1, false, q1);
        const float quietChange = relativeDifference (monoOf (q0), monoOf (q1));
        level = 1.0f;
        sameSides = false;   // the default Stereo Field (FILTER 3 st, ENV OFFSET 10 %): the sides' filters differ a little
        Audio d0, d1;
        renderWith (3, 30, 0, 0, false, d0); renderWith (3, 30, 0, 1, false, d1);
        const float defaultChange = relativeDifference (monoOf (d0), monoOf (d1));
        auto level0 = [] (const Audio& b) { double e = 0; for (int n = 0; n < b.frames(); ++n) e += (double) b.at (0, n) * b.at (0, n); return std::sqrt (e); };
        const double defaultMonoDb = 20.0 * std::log10 (level0 (monoOf (d1)) / level0 (monoOf (d0)));   // < 0 would mean cancellation
        sameSides = true;
        const double sideOff = sidesDiffer (c0), sideOn = sidesDiffer (c1), sideHalf = sidesDiffer (half);
        const double corrOn = corrOf (c1);
        renderWith (1, 0, 1, 0, false, ph0); renderWith (1, 0, 1, 1, false, ph1);
        renderWith (3, 30, 0, 0, true, lk0);  renderWith (3, 30, 0, 1, true, lk1);
        renderWith (0, 30, 0, 0, false, one0); renderWith (0, 30, 0, 1, false, one1);
        const bool phaseSame = relativeDifference (ph0, ph1) == 0.0f, linkSame = relativeDifference (lk0, lk1) == 0.0f,
                   oneSame = relativeDifference (one0, one1) == 0.0f;
        const bool good = quietChange < 0.002f && monoChange < 0.02f && defaultChange < 0.08f && defaultMonoDb > -0.5 && sideOn > sideOff + 0.3 && sideHalf > sideOff && sideHalf < sideOn
                       && corrOn >= 0.0 && phaseSame && linkSame && oneSame;
        std::printf ("stereo stacks: 4 saws 30 ct, STEREO 100 %%: mono sum changes %.3f%% quiet, %.2f%% at full level (filter input saturation), %.2f%% with the default Stereo Field (sides filtered differently; mono level %+.2f dB); side/mid %.2f (50 %%: %.2f, 0: %.2f), corr %+.2f; "
                     "PHASE-only / LINK / STACK 1 unchanged: %s / %s / %s: %s\n",
                     quietChange * 100.0f, monoChange * 100.0f, defaultChange * 100.0f, defaultMonoDb, sideOn, sideHalf, sideOff, corrOn, phaseSame ? "yes" : "NO", linkSame ? "yes" : "NO",
                     oneSame ? "yes" : "NO", good ? "ok" : "FAILED");
        ok &= good;
    }

    // 24 dB Vintage ladder (0.34.0), measured on the filters themselves (48 kHz, 1 s each), against the
    // 24 dB ladder: (1) quiet signals: the same gain in the pass band; (2) self-oscillation at the same
    // pitch (tuning); (3) aliasing: a hard-driven 5 kHz sine, energy that is NOT at its harmonics
    // (the folded-back partials), lower; (4) per-stage saturation: the resonant peak compresses more
    // when played loud; (5) imperfections fixed per chain (same seed = identical, another = slightly
    // different); then in the synth: sane at full emphasis + drive, and the cost of 8 voices.
    {
        constexpr double fs = 48000.0;
        constexpr int N = 48000;
        bool pure = false;   // without the cutoff wander and noise floor (they would count as "inharmonic")
        auto run = [&] (int which, float amp, double hz, float cutoff, float k, uint32_t seed, std::vector<float>& out)
        {
            mug::filters::Ladder24 old;
            mug::filters::VintageLadder24 vin (seed);
            if (pure) vin.wanderDepth = vin.noiseLevel = 0.0f;
            out.assign ((size_t) (N + 4800), 0.0f);
            for (int n = 0; n < (int) out.size(); ++n)
            {
                const float x = amp * (float) std::sin (2.0 * kPi * hz * n / fs) + (n == 0 ? 0.01f : 0.0f);
                out[(size_t) n] = which == 0 ? old.process (x, cutoff, k, fs) : vin.process (x, cutoff, k, fs);
            }
            out.erase (out.begin(), out.begin() + 4800);   // settle (and skip the oversampler's latency)
        };
        auto rmsOf = [] (const std::vector<float>& v) { double e = 0; for (auto x : v) e += (double) x * x; return std::sqrt (e / (double) v.size()); };
        // Energy not explained by harmonics of f0 (least squares on sin / cos of each harmonic; 1 s = whole periods).
        auto inharmonicDb = [&] (const std::vector<float>& v, double f0)
        {
            double total = 0, harm = 0;
            for (auto x : v) total += (double) x * x;
            double mean = 0; for (auto x : v) mean += x; mean /= (double) v.size(); harm += mean * mean * (double) v.size();
            for (int h = 1; h * f0 < fs / 2; ++h)
            {
                double c = 0, sn = 0;
                for (size_t n = 0; n < v.size(); ++n)
                {
                    const double ph = 2.0 * kPi * h * f0 * (double) n / fs;
                    c += v[n] * std::cos (ph); sn += v[n] * std::sin (ph);
                }
                harm += 2.0 * (c * c + sn * sn) / (double) v.size();
            }
            return 10.0 * std::log10 (std::max (1e-20, total - harm) / total);
        };
        auto freqOf = [&] (const std::vector<float>& v)
        {
            int crossings = 0;
            for (size_t n = 1; n < v.size(); ++n) if ((v[n - 1] < 0) != (v[n] < 0)) ++crossings;
            return crossings * fs / (2.0 * (double) v.size());
        };
        std::vector<float> a, b;
        run (0, 0.01f, 200, 2000, 0, 1, a); run (1, 0.01f, 200, 2000, 0, 1, b);
        const double gainDb = 20.0 * std::log10 (rmsOf (b) / rmsOf (a));
        run (0, 0, 0, 1000, 4.1f, 1, a); run (1, 0, 0, 1000, 4.1f, 1, b);
        const double oscOld = freqOf (a), oscNew = freqOf (b);
        pure = true;
        // 4321 Hz: a whole number of cycles in 1 s, and 48000 is not a multiple of it, so folded partials
        // land between the harmonics (at 5000 Hz some land exactly on them and hide).
        run (0, 4.0f, 4321, 16000, 2.0f, 1, a); run (1, 4.0f, 4321, 16000, 2.0f, 1, b);
        const double aliasOld = inharmonicDb (a, 4321), aliasNew = inharmonicDb (b, 4321);
        pure = false;
        run (1, 4.0f, 4321, 16000, 2.0f, 1, b);
        const double aliasLive = inharmonicDb (b, 4321);   // with the wander: its slow sidebands, not aliasing
        auto squash = [&] (int which)   // gain loud vs quiet at the resonant peak, dB
        {
            std::vector<float> q, l;
            run (which, 0.02f, 1000, 1000, 3.6f, 1, q); run (which, 1.0f, 1000, 1000, 3.6f, 1, l);
            return 20.0 * std::log10 ((rmsOf (l) / 1.0) / (rmsOf (q) / 0.02));
        };
        const double squashOld = squash (0), squashNew = squash (1);
        std::vector<float> s1, s1b, s2;
        run (1, 0.3f, 220, 1500, 2.5f, 5, s1); run (1, 0.3f, 220, 1500, 2.5f, 5, s1b); run (1, 0.3f, 220, 1500, 2.5f, 6, s2);
        double diff = 0, ref = 0; bool same = s1 == s1b;
        for (size_t n = 0; n < s1.size(); ++n) { diff += (double) (s1[n] - s2[n]) * (s1[n] - s2[n]); ref += (double) s1[n] * s1[n]; }
        const double seedChange = std::sqrt (diff / ref);
        Stats hot;
        { Synth p; setParam (p, mug::id::fSlope, 2); setParam (p, mug::id::emphasis, 1); setParam (p, mug::id::drive, 1);
          hot = render (p, {}, chord ({ 36, 48, 60, 72 }, 1.5), 2); }
        auto timeIt = [] (int slope)
        {
            Synth p;
            setParam (p, mug::id::fSlope, (float) slope);
            const auto t0 = std::chrono::steady_clock::now();
            render (p, {}, chord ({ 48, 52, 55, 59, 62, 65, 69, 72 }, 3.5), 4);
            return 4.0 / secondsSince (t0);
        };
        const double speedOld = timeIt (0), speedNew = timeIt (2);
        const bool good = std::abs (gainDb) < 0.5 && std::abs (oscNew / oscOld - 1.0) < 0.06 && aliasNew < aliasOld - 10.0
                       && squashNew < squashOld - 1.0 && same && seedChange > 0.001 && seedChange < 0.3
                       && hot.finite && hot.peak < 1.5f && speedNew > 3.0;   // (< 33 % of a core; 20 % until 1.4.8)
        std::printf ("24 dB Vintage: quiet gain %+.2f dB vs ladder; self-oscillation %.0f Hz (ladder %.0f); aliasing %.1f dB (ladder %.1f); "
                     "loud resonance %+.1f dB (ladder %+.1f); another chain differs %.1f%%; peak %.2f at full emphasis+drive; "
                     "8 voices %.1f%% of a core (ladder %.1f%%) [with wander %.1f dB]: %s\n",
                     gainDb, oscNew, oscOld, aliasNew, aliasOld, squashNew, squashOld, seedChange * 100.0, hot.peak,
                     100.0 / speedNew, 100.0 / speedOld, aliasLive, good ? "ok" : "FAILED");
        ok &= good;
    }

    // Hall reverb (0.17.0): MIX 0 is bit-identical to no reverb (whatever TIME says); the tail
    // decays at the rate TIME asks for; its two sides are uncorrelated but never cancel; the
    // level added stays sensible.
    {
        auto dbIn = [] (const Audio& b, double from, double to)
        {
            return 10.0 * std::log10 (energy (b, from, to) / (to - from) + 1e-30);
        };
        auto tailCorr = [] (const Audio& b, double from, double to)
        {
            double lr = 0, ll = 0, rr = 0;
            for (int n = (int) (from * 48000); n < (int) (to * 48000); ++n)
            {
                const double l = b.at (0, n), r = b.at (1, n);
                lr += l * r; ll += l * l; rr += r * r;
            }
            return lr / std::sqrt (ll * rr + 1e-30);
        };
        auto shortNote = [] (MugSynthMS& p) { setParam (p, mug::id::aRelease, 0.02f); setParam (p, mug::id::stLink, 1); };
        Audio plain, mixZero, t2, t5, held0, held1;
        { Synth p; shortNote (p); render (p, {}, chord ({ 60 }, 0.2), 3, &plain); }
        { Synth p; shortNote (p); setParam (p, mug::id::revTime, 6.0f); render (p, {}, chord ({ 60 }, 0.2), 3, &mixZero); }
        // RT60 from the slope between two windows of the tail (after the dry note has gone).
        auto rt60 = [&] (float seconds, Audio& keep)
        {
            Synth p; shortNote (p);
            setParam (p, mug::id::revMix, 1.0f); setParam (p, mug::id::revTime, seconds);
            render (p, {}, chord ({ 60 }, 0.2), 8, &keep);
            const double a = 0.8, b = a + seconds * 0.4;
            const double slope = (dbIn (keep, a, a + 0.2) - dbIn (keep, b, b + 0.2)) / (b - a);   // dB per second
            return 60.0 / slope;
        };
        const double measured2 = rt60 (2.0f, t2), measured5 = rt60 (5.0f, t5);
        const double corr = tailCorr (t5, 0.8, 3.0);
        { Synth p; render (p, {}, chord ({ 48, 55, 60, 64 }, 2.0), 3, &held0); }
        { Synth p; setParam (p, mug::id::revMix, 1.0f); setParam (p, mug::id::revTime, 3.0f);
          render (p, {}, chord ({ 48, 55, 60, 64 }, 2.0), 3, &held1); }
        const double addedDb = dbIn (held1, 1.0, 2.0) - dbIn (held0, 1.0, 2.0);
        const bool silentOff = relativeDifference (plain, mixZero) == 0.0f;
        // WIDTH scales the hall too (0.17.1): tail correlation at WIDTH 0 / 100% / 200%.
        auto tailAtWidth = [&] (float width)
        {
            Synth p; shortNote (p);
            setParam (p, mug::id::revMix, 1.0f); setParam (p, mug::id::revTime, 5.0f); setParam (p, mug::id::stWidth, width);
            Audio b; render (p, {}, chord ({ 60 }, 0.2), 4, &b);
            return tailCorr (b, 0.8, 3.0);
        };
        const double w0 = tailAtWidth (0.0f), w1 = tailAtWidth (1.0f), w2 = tailAtWidth (2.0f);
        const bool widthOk = w0 > 0.99 && std::abs (w1 - corr) < 0.02 && w2 < w1 - 0.3;
        const bool good = silentOff && measured2 > 1.4 && measured2 < 2.6 && measured5 > 3.5 && measured5 < 6.5
                       && corr > -0.2 && corr < 0.5 && addedDb > 1.5 && addedDb < 6.0 && widthOk;
        std::printf ("reverb: MIX 0 identical %s; RT60 asked 2.0 s -> %.2f s, 5.0 s -> %.2f s; tail L/R corr %+.2f; "
                     "MIX 100%% adds %.1f dB to a held chord; WIDTH 0/100/200%% tail corr %+.2f/%+.2f/%+.2f: %s\n",
                     silentOff ? "yes" : "NO", measured2, measured5, corr, addedDb, w0, w1, w2, good ? "ok" : "FAILED");
        ok &= good;
    }

    // LFO DELAY and VOICE MODE (0.21.0).
    {
        auto windowDiff = [] (const Audio& a, const Audio& b, double from, double to)
        {
            double d = 0, base = 1e-20;
            for (int ch = 0; ch < 2; ++ch)
                for (int n = (int) (from * 48000); n < (int) (to * 48000); ++n)
                {
                    const double x = a.at (ch, n), y = b.at (ch, n);
                    d += (x - y) * (x - y); base += x * x;
                }
            return std::sqrt (d / base);
        };
        // LFO DELAY: a filter LFO (no pitch, so phases can't drift apart) fading in over 1 s.
        auto lfoRender = [] (float lfoFilter, float delay, Audio& keep)
        {
            Synth p;
            setParam (p, mug::id::stLink, 1); setParam (p, mug::id::stFreePhase, 0); setParam (p, mug::id::stDrift, 0);
            setParam (p, mug::id::lfoShape, 1); setParam (p, mug::id::lfoRate, 3.0f);
            setParam (p, mug::id::lfoFilter, lfoFilter); setParam (p, mug::id::lfoDelay, delay);
            render (p, {}, chord ({ 48 }, 2.5), 3, &keep);
        };
        Audio noLfo, fullLfo, delayed;
        lfoRender (0.0f, 0.0f, noLfo); lfoRender (0.8f, 0.0f, fullLfo); lfoRender (0.8f, 1.0f, delayed);
        const double early = windowDiff (noLfo, delayed, 0.0, 0.1), late = windowDiff (fullLfo, delayed, 1.3, 2.3),
                     lfoSize = windowDiff (noLfo, fullLfo, 1.3, 2.3);
        const bool delayOk = early < 0.1 && late < 0.05 && lfoSize > 0.3;
        std::printf ("LFO DELAY 1 s: first 0.1 s vs no LFO %.1f%%, after 1.3 s vs full LFO %.2f%% (the LFO itself %.0f%%): %s\n",
                     early * 100, late * 100, lfoSize * 100, delayOk ? "ok" : "FAILED");
        ok &= delayOk;

        // MONO / LEGATO: one voice; the newest key sounds; releasing it returns to the held key.
        auto sounding = [] (Player& g)
        {
            std::string r;
            const auto& vm = g.proc.getEngine().voiceMonitor;
            for (int i = 0; i < mug::Engine::numVoices; ++i)
                if (vm.state[i].load() != 0)
                    r += (r.empty() ? "" : " ") + std::to_string (vm.note[i].load()) + (vm.state[i].load() == 1 ? "" : "r");
            return r;
        };
        auto monoRun = [&] (int mode, std::vector<std::string>& seen, float& jump)
        {
            Player g;
            setParam (g.proc, mug::id::voiceMode, (float) mode);
            g.at (0.0, Msg::on (1, 48, 100));
            g.at (0.3, Msg::on (1, 55, 100));
            g.at (0.8, Msg::off (1, 55));
            g.at (1.3, Msg::off (1, 48));
            g.proc.getEngine().takeMaxAmpJump();
            for (double t : { 0.5, 1.0, 1.5 }) { g.runUntil (t); seen.push_back (sounding (g)); }
            jump = g.proc.getEngine().takeMaxAmpJump();
        };
        std::vector<std::string> poly, mono, legato; float jPoly = 0, jMono = 0, jLegato = 0;
        monoRun (0, poly, jPoly); monoRun (1, mono, jMono); monoRun (2, legato, jLegato);
        const bool voicesOk = poly[0] == "55 48" || poly[0] == "48 55";
        const bool monoOk = mono[0] == "55" && mono[1] == "48" && mono[2] == "48r"
                         && legato[0] == "55" && legato[1] == "48" && legato[2] == "48r";
        // LEGATO keeps the envelopes (no new attack); MONO restarts them from their current level.
        auto attackRun = [] (int mode)
        {
            Player g;
            setParam (g.proc, mug::id::voiceMode, (float) mode);
            setParam (g.proc, mug::id::aAttack, 0.3f); setParam (g.proc, mug::id::aDecay, 0.1f); setParam (g.proc, mug::id::aSustain, 0.3f);
            g.at (0.0, Msg::on (1, 48, 127));
            g.at (0.8, Msg::on (1, 50, 127));
            g.runUntil (1.4);
            return energy (g.out, 1.0, 1.2);
        };
        const double monoE = attackRun (1), legatoE = attackRun (2);
        const bool legatoOk = monoE > 2.0 * legatoE;
        std::printf ("VOICE MODE: poly [%s] | mono [%s] | legato [%s] (expected 55 / 48 / 48r); new note energy mono/legato x%.1f; "
                     "contour jumps %.3f / %.3f: %s\n",
                     join (poly).c_str(), join (mono).c_str(), join (legato).c_str(),
                     monoE / legatoE, jMono, jLegato,
                     voicesOk && monoOk && legatoOk && jMono < 0.03f && jLegato < 0.03f ? "ok" : "FAILED");
        ok &= voicesOk && monoOk && legatoOk && jMono < 0.03f && jLegato < 0.03f;

        // LOW MONO: two held notes on a 16' oscillator sound like one (only the lowest keeps it);
        // with only an 8' oscillator nothing changes at all.
        auto lowRun = [] (int mode, int range, Audio& keep)
        {
            Synth p;
            setParam (p, mug::id::voiceMode, (float) mode); setParam (p, mug::id::osc1Range, (float) range);
            setParam (p, mug::id::mixOsc2, 0.0f);
            std::vector<NoteEvent> e { { 0.0, 48, true }, { 0.5, 55, true }, { 2.0, 48, false }, { 2.0, 55, false } };
            render (p, {}, e, 3, &keep);
        };
        Audio polyLow, monoLow, poly8, mono8;
        lowRun (0, 1, polyLow); lowRun (3, 1, monoLow); lowRun (0, 2, poly8); lowRun (3, 2, mono8);
        const double lowRatio = std::sqrt (energy (monoLow, 1.0, 1.9) / energy (polyLow, 1.0, 1.9));
        const bool lowOk = lowRatio < 0.85 && relativeDifference (poly8, mono8) == 0.0f;
        std::printf ("LOW MONO: two held notes on a 16' oscillator, level vs poly x%.2f; 8' only: identical %s: %s\n",
                     lowRatio, relativeDifference (poly8, mono8) == 0.0f ? "yes" : "NO", lowOk ? "ok" : "FAILED");
        ok &= lowOk;

        // LOW MONO, lowest held key (0.22.0): hold C2, add C#3 above. The held lower note keeps its
        // 16' fundamental (drone stays); the upper note's 16' loses only its low end: its fundamental
        // (139 Hz, below the 250 Hz crossover) drops, its 4th harmonic (554 Hz) stays.
        auto tone = [] (const Audio& b, double f, double t0, double t1)
        {
            const int a0 = (int) (t0 * 48000), a1 = (int) (t1 * 48000);
            const double w = 2 * std::cos (2 * kPi * f / 48000);
            double s1 = 0, s2 = 0;
            for (int n = a0; n < a1; ++n) { const double s0 = 0.5 * (b.at (0, n) + b.at (1, n)) + w * s1 - s2; s2 = s1; s1 = s0; }
            return std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - w * s1 * s2)) / (a1 - a0);
        };
        auto heldRun = [] (int mode, Audio& keep)
        {
            Synth p;
            setParam (p, mug::id::voiceMode, (float) mode); setParam (p, mug::id::osc1Range, 1.0f);
            setParam (p, mug::id::mixOsc2, 0.0f); setParam (p, mug::id::cutoff, 5000.0f);
            setParam (p, mug::id::stLink, 1); setParam (p, mug::id::stFreePhase, 0);
            std::vector<NoteEvent> e { { 0.0, 48, true }, { 0.5, 61, true }, { 2.0, 48, false }, { 2.0, 61, false } };
            render (p, {}, e, 3, &keep);
        };
        Audio polyH, monoH;
        heldRun (0, polyH); heldRun (3, monoH);
        const double keepLow = tone (monoH, 65.41, 1.0, 1.9) / tone (polyH, 65.41, 1.0, 1.9),
                     upperFund = tone (monoH, 138.59, 1.0, 1.9) / tone (polyH, 138.59, 1.0, 1.9),
                     upperHarm = tone (monoH, 554.37, 1.0, 1.9) / tone (polyH, 554.37, 1.0, 1.9);
        const bool heldOk = keepLow > 0.9 && keepLow < 1.1 && upperFund < 0.5 && upperHarm > 0.85 && upperHarm < 1.15;
        std::printf ("LOW MONO lowest key: held C2 16' kept x%.2f, upper C#3 16' fundamental x%.2f, its 4th harmonic x%.2f: %s\n",
                     keepLow, upperFund, upperHarm, heldOk ? "ok" : "FAILED");
        ok &= heldOk;

        // LOW MONO chorus split (0.22.1): with Low Mono the chorus leaves < 250 Hz dry. A C1 on a
        // 16' saw: its 33 / 65 / 131 Hz partials keep their level with chorus I (Poly + chorus
        // for comparison), while the sound as a whole still changes.
        auto chorusRun = [] (int mode, int chorus, Audio& keep)
        {
            Synth p;
            setParam (p, mug::id::voiceMode, (float) mode); setParam (p, mug::id::osc1Range, 1.0f);
            setParam (p, mug::id::mixOsc2, 0.0f); setParam (p, mug::id::cutoff, 5000.0f);
            setParam (p, mug::id::stLink, 1); setParam (p, mug::id::stFreePhase, 0);
            setParam (p, mug::id::chorus, (float) chorus);
            render (p, {}, chord ({ 36 }, 2.5), 3, &keep);
        };
        Audio lm0, lm1, pm0, pm1;
        chorusRun (3, 0, lm0); chorusRun (3, 1, lm1); chorusRun (0, 0, pm0); chorusRun (0, 1, pm1);
        double worstSplit = 0, worstPoly = 0;
        for (double f : { 32.7, 65.41, 130.81 })
        {
            worstSplit = std::max (worstSplit, std::abs (std::log10 (tone (lm1, f, 0.5, 2.3) / tone (lm0, f, 0.5, 2.3))) * 20);
            worstPoly  = std::max (worstPoly,  std::abs (std::log10 (tone (pm1, f, 0.5, 2.3) / tone (pm0, f, 0.5, 2.3))) * 20);
        }
        const float splitChange = relativeDifference (lm0, lm1);
        const bool splitOk = worstSplit < 1.0 && splitChange > 0.05f;
        std::printf ("LOW MONO chorus split: bass partials (33-131 Hz) change at most %.2f dB (Poly + chorus: %.1f dB); "
                     "whole sound changes %.0f%%: %s\n", worstSplit, worstPoly, splitChange * 100, splitOk ? "ok" : "FAILED");
        ok &= splitOk;
    }

    // MORPH (1.4.11): Triangle -> Saw, Saw -> Square, Square -> Triangle; FAN across a stack; PW on Pulse instead.
    {
        // The shapes, straight from the oscillator: at full morph each must be the next wave (the square's triangle
        // a quarter cycle later; the saw's square upside down).
        auto wave = [] (mug::Wave w, float morph, double offset, float sign)
        {
            mug::Oscillator o;
            std::vector<float> v (9600);
            for (auto& x : v) x = sign * o.process (w, 220.0, 48000.0, 0.0f, offset, 0.3f, morph);
            return v;
        };
        auto diff = [] (const std::vector<float>& a, const std::vector<float>& b)
        {
            double d = 0, e = 0;
            for (size_t n = 0; n < a.size(); ++n) { d += (a[n] - b[n]) * (a[n] - b[n]); e += b[n] * b[n]; }
            return (float) std::sqrt (d / e);
        };
        using W = mug::Wave;
        const float triToSaw = diff (wave (W::triangle, 1, 0, 1), wave (W::saw, -1, 0, 1));
        const float sawToSq  = diff (wave (W::saw, 1, 0, 1), wave (W::square, -1, 0, -1));
        const float sqToTri  = diff (wave (W::square, 1, 0, 1), wave (W::triangle, -1, 0.75, 1));
        const float sawAt0   = diff (wave (W::saw, 0, 0, 1), wave (W::saw, -1, 0, 1));
        const float halfway  = diff (wave (W::triangle, 0.5f, 0, 1), wave (W::triangle, -1, 0, 1));

        auto morphRun = [] (float w, float morph, float stack, float fan, Audio& keep)
        {
            Synth p;
            setParam (p, mug::id::osc1Wave, w); setParam (p, mug::id::osc1Morph, morph);
            setParam (p, mug::id::osc1Stack, stack); setParam (p, mug::id::osc1Spread, 20.0f); setParam (p, mug::id::osc1Fan, fan);
            setParam (p, mug::id::mixOsc2, 0.0f); setParam (p, mug::id::mixOsc3, 0.0f);
            setParam (p, mug::id::cutoff, 8000.0f); setParam (p, mug::id::stFreePhase, 0);
            render (p, {}, chord ({ 48, 55 }, 1.0), 2, &keep);
        };
        Audio saw0, saw60, sq0, sq60, pul0, pul60, st0, stFan, one0, oneFan;
        morphRun (1, 0, 0, 0, saw0); morphRun (1, 0.6f, 0, 0, saw60);
        morphRun (2, 0, 0, 0, sq0);  morphRun (2, 0.6f, 0, 0, sq60);
        morphRun (3, 0, 0, 0, pul0); morphRun (3, 0.6f, 0, 0, pul60);
        morphRun (1, 0.5f, 3, 0, st0); morphRun (1, 0.5f, 3, 0.8f, stFan);
        morphRun (1, 0.5f, 0, 0, one0); morphRun (1, 0.5f, 0, 0.8f, oneFan);
        const float sawMove = relativeDifference (saw0, saw60), sqMove = relativeDifference (sq0, sq60),
                    pulseMove = relativeDifference (pul0, pul60), fanMove = relativeDifference (st0, stFan),
                    fanSingle = relativeDifference (one0, oneFan);

        // The panel: one cell, PW on a Pulse and MORPH on the other waves, each keeping its own value.
        Synth ps;
        MugEditorMS ed (ps);
        setParam (ps, mug::id::osc1Wave, 3); setParam (ps, mug::id::osc1Pw, 12.0f); setParam (ps, mug::id::osc1Morph, 0.4f);
        ed.tick();
        const bool pulseShowsPw = ! ed.morphKnobShown (0);
        setParam (ps, mug::id::osc1Wave, 1);
        ed.tick();
        const bool sawShowsMorph = ed.morphKnobShown (0);
        setParam (ps, mug::id::osc1Wave, 3);
        ed.tick();
        const bool kept = ! ed.morphKnobShown (0) && value (ps, mug::id::osc1Pw) == 12.0f && std::abs (value (ps, mug::id::osc1Morph) - 0.4f) < 1e-6f;

        const bool morphOk = triToSaw < 0.01f && sawToSq < 0.01f && sqToTri < 0.03f && sawAt0 == 0.0f && halfway > 0.1f
                             && sawMove > 0.05f && sqMove > 0.05f && pulseMove == 0.0f && fanMove > 0.02f && fanSingle == 0.0f
                             && pulseShowsPw && sawShowsMorph && kept;
        std::printf ("MORPH: Tri 100 %% = Saw (%.2f%%), Saw 100 %% = Square (%.2f%%), Square 100 %% = Triangle (%.2f%%), Saw 0 %% = Saw "
                     "(%.2f%%), Tri 50 %% differs %.0f%%; 60 %% changes Saw %.0f%% Square %.0f%%, Pulse %.1f%% (PW instead); FAN 80 %% "
                     "changes a 4-stack %.0f%%, one oscillator %.1f%%; panel PW on Pulse %s, MORPH on Saw %s, both kept %s: %s\n",
                     triToSaw * 100, sawToSq * 100, sqToTri * 100, sawAt0 * 100, halfway * 100, sawMove * 100, sqMove * 100,
                     pulseMove * 100, fanMove * 100, fanSingle * 100, pulseShowsPw ? "yes" : "NO", sawShowsMorph ? "yes" : "NO",
                     kept ? "yes" : "NO", morphOk ? "ok" : "FAILED");
        ok &= morphOk;
    }

    // PULSE WIDTH (0.24.0): one Pulse wave with a PW knob (5-50 %) and a stereo PW offset.
    {
        auto pwRun = [] (float wave, float pw, float stPw, bool link, Audio& keep)
        {
            Synth p;
            setParam (p, mug::id::osc1Wave, wave); setParam (p, mug::id::osc1Pw, pw);
            setParam (p, mug::id::mixOsc2, 0.0f); setParam (p, mug::id::mixOsc3, 0.0f);
            setParam (p, mug::id::cutoff, 8000.0f); setParam (p, mug::id::stFreePhase, 0);
            setParam (p, mug::id::stLink, link ? 1.0f : 0.0f);
            // LINK off with every other spread at 0, so PW L/R is the only difference between the sides
            for (auto* pid : { mug::id::stDetune, mug::id::stFilter, mug::id::stDrift, mug::id::stEnv,
                               mug::id::stLfoPhase, mug::id::stPing })
                setParam (p, pid, 0.0f);
            setParam (p, mug::id::stPw, stPw);
            render (p, {}, chord ({ 48, 55 }, 1.5), 2, &keep);
        };
        auto sideDiff = [] (const Audio& b)
        {
            double d = 0, e = 0;
            for (int n = 0; n < b.frames(); ++n)
            {
                const double l = b.at (0, n), r = b.at (1, n);
                d += (l - r) * (l - r); e += l * l + r * r;
            }
            return e > 0 ? d / e : 0.0;
        };
        Audio p10, p30, p50, sq10, sq30, st0, st20, lk20;
        pwRun (3, 10, 0, true, p10); pwRun (3, 30, 0, true, p30); pwRun (3, 50, 0, true, p50);
        pwRun (2, 10, 0, true, sq10); pwRun (2, 30, 0, true, sq30);
        pwRun (3, 25, 0, false, st0); pwRun (3, 25, 20, false, st20); pwRun (3, 25, 20, true, lk20);
        const float pwChange = relativeDifference (p10, p30), sqChange = relativeDifference (sq10, sq30),
                    halfVsSquare = relativeDifference (p50, sq30);
        const double side0 = sideDiff (st0), side20 = sideDiff (st20), sideLink = sideDiff (lk20);
        const bool pwOk = pwChange > 0.05f && sqChange == 0.0f && halfVsSquare == 0.0f
                          && side0 == 0.0 && side20 > 0.01 && sideLink == 0.0;
        std::printf ("PULSE WIDTH: PW 10 vs 30 %% changes %.0f%%, Square ignores PW (%.0f%%), Pulse 50 %% = Square (%.0f%%); "
                     "PW L/R 20: sides differ %.1f%% (0 at PW L/R 0: %.1f%%, with LINK: %.1f%%): %s\n",
                     pwChange * 100, sqChange * 100, halfVsSquare * 100, side20 * 100, side0 * 100, sideLink * 100,
                     pwOk ? "ok" : "FAILED");
        ok &= pwOk;

        // Songs from before 0.24.0 have no PW values: Narrow Pulse (wave 4) must load as Pulse at 10 %, Wide Pulse (3)
        // as Pulse at 30 %, PW L/R at 0, whatever the instance had before (a song saved then, Tools/fixtures).
        Synth dst;
        setParam (dst, mug::id::osc1Pw, 45.0f); setParam (dst, mug::id::osc2Pw, 45.0f); setParam (dst, mug::id::stPw, 12.0f);
        const bool loaded = mug::ms::loadJuceState (dst, readFile (songs / "song-pre0.24.mugsong"));
        auto val = [&dst] (const char* pid) { return value (dst, pid); };
        const bool migOk = loaded && val (mug::id::osc1Wave) == 3.0f && val (mug::id::osc1Pw) == 10.0f
                           && val (mug::id::osc2Wave) == 3.0f && val (mug::id::osc2Pw) == 30.0f
                           && val (mug::id::osc3Pw) == 30.0f && val (mug::id::stPw) == 0.0f;
        std::printf ("PULSE WIDTH old songs: Narrow Pulse -> Pulse %.0f %%, Wide Pulse -> Pulse %.0f %%, PW L/R %.0f: %s\n",
                     val (mug::id::osc1Pw), val (mug::id::osc2Pw), val (mug::id::stPw), migOk ? "ok" : "FAILED");
        ok &= migOk;

        // Env > PW and AT > PW (0.25.0): the filter contour and key pressure move the width.
        auto moverRun = [] (float envPw, float atPw, bool press, Audio& keep)
        {
            Synth p;
            setParam (p, mug::id::osc1Wave, 3); setParam (p, mug::id::mixOsc2, 0.0f); setParam (p, mug::id::mixOsc3, 0.0f);
            setParam (p, mug::id::cutoff, 8000.0f); setParam (p, mug::id::stLink, 1); setParam (p, mug::id::stFreePhase, 0);
            setParam (p, mug::id::atFilter, 0.0f);   // only AT > PW reacts to pressure
            setParam (p, mug::id::fAttack, 0.3f); setParam (p, mug::id::fDecay, 0.6f); setParam (p, mug::id::fSustain, 0.2f);
            setParam (p, mug::id::envPw, envPw); setParam (p, mug::id::atPw, atPw);
            auto e = chord ({ 48, 55 }, 1.5);
            if (press) addPressureRamp (e, 0.1, 1.0);
            render (p, {}, e, 2, &keep);
        };
        Audio m0, mEnv, mAt0, mAt, mAtNoPress;
        moverRun (0, 0, true, m0); moverRun (0.8f, 0, true, mEnv); moverRun (0, 0.8f, true, mAt);
        moverRun (0, 0, false, mAt0); moverRun (0, 0.8f, false, mAtNoPress);
        const float envChange = relativeDifference (m0, mEnv), atChange = relativeDifference (m0, mAt),
                    atIdle = relativeDifference (mAt0, mAtNoPress);
        const bool moverOk = envChange > 0.05f && atChange > 0.05f && atIdle == 0.0f;
        std::printf ("PULSE WIDTH movers: Env > PW changes %.0f%%, AT > PW with pressure %.0f%% (without pressure %.0f%%): %s\n",
                     envChange * 100, atChange * 100, atIdle * 100, moverOk ? "ok" : "FAILED");
        ok &= moverOk;
    }

    // MODULATION MATRIX (0.27.0). One patch in which every source moves (LFO 1 and 2, the mod
    // wheel at 100, a pressure ramp, velocity 90, contours with attacks, keys across 3 octaves) and
    // every destination is audible. Each new route at +60 % must change the sound and stay finite;
    // a row's depth at 0 must equal that row's amounts at 0; LFO 2's rate and wave must matter.
    {
        using Overrides = std::vector<std::pair<const char*, float>>;
        auto run = [] (const Overrides& extra)
        {
            Player g;
            auto& p = g.proc;
            const Overrides base { { mug::id::osc1Wave, 3 }, { mug::id::osc1Stack, 2 }, { mug::id::osc1Spread, 30 },
                                   { mug::id::osc2Wave, 3 }, { mug::id::stLink, 0 }, { mug::id::stFreePhase, 0 },
                                   { mug::id::stDrift, 0 }, { mug::id::stDetune, 0 }, { mug::id::emphasis, 0.2f },
                                   { mug::id::aAttack, 0.25f }, { mug::id::fAttack, 0.3f }, { mug::id::lfoFilter, 0.3f },
                                   { mug::id::lfoRate, 3.0f }, { mug::id::atVibrato, 0.6f } };
            for (const auto& [pid, v] : base)  setParam (p, pid, v);
            for (const auto& [pid, v] : extra) setParam (p, pid, v);
            g.at (0.0, Msg::cc (1, 1, 100));
            g.at (0.0, Msg::cc (1, 9, 110));   // 0.33.0: the ribbon off centre, so its routes act
            for (int n : { 43, 55, 64, 76 })
            {
                g.at (0.01, Msg::on (1, n, 90));
                g.at (1.2, Msg::off (1, n));
            }
            for (int k = 1; k <= 20; ++k)
                g.at (0.05 * k, Msg::pressure (1, std::min (127, k * 6)));
            g.runUntil (1.6);
            return g.out;
        };
        auto finite = [] (const Audio& b)
        {
            for (int c = 0; c < 2; ++c)
                for (int n = 0; n < b.frames(); ++n)
                    if (! std::isfinite (b.at (c, n))) return false;
            return true;
        };
        const auto base = run ({});
        int routes = 0, failed = 0;
        float weakest = 1.0e9f;
        std::string weakestName, failedNames;
        for (int r = 0; r < mug::mod::numSrc; ++r)
            for (int d = 0; d < mug::mod::numDst; ++d)
            {
                if (! mug::mod::possible (r, d) || mug::mod::legacyId (r, d) != nullptr)
                    continue;
                ++routes;
                // Morph (1.4.11) reshapes Triangle / Saw / Square, not the test patch's Pulses: give osc 2 a saw for it.
                const bool morph = d == mug::mod::morph;
                const auto out = run (morph ? Overrides { { mug::id::osc2Wave, 1 }, { mug::mod::cellId (r, d), 0.6f } }
                                            : Overrides { { mug::mod::cellId (r, d), 0.6f } });
                const float change = relativeDifference (morph ? run ({ { mug::id::osc2Wave, 1 } }) : base, out);
                if (change < weakest) { weakest = change; weakestName = mug::mod::cellId (r, d); }
                if (! finite (out) || change < 0.001f) { ++failed; failedNames += std::string (mug::mod::cellId (r, d)) + " "; }
            }
        const bool routesOk = failed == 0 && routes > 100;
        std::printf ("MOD MATRIX routes: %d new routes each change the sound (weakest %s %.2f%%)%s: %s\n", routes,
                     weakestName.c_str(), weakest * 100, failed ? (" FAILED: " + failedNames).c_str() : "",
                     routesOk ? "ok" : "FAILED");
        ok &= routesOk;

        const float depth0 = relativeDifference (run ({ { mug::mod::depthId (mug::mod::press), 0.0f } }),
                                                 run ({ { mug::id::atFilter, 0.0f }, { mug::id::atVibrato, 0.0f } }));
        const float depthHalf = relativeDifference (base, run ({ { mug::mod::depthId (mug::mod::press), 0.5f } }));
        const float rate = relativeDifference (base, run ({ { mug::id::lfo2Rate, 2.0f } }));
        const float shape = relativeDifference (base, run ({ { mug::id::lfo2Shape, 1 } }));
        const float wheel = relativeDifference (base, run ({ { mug::id::wheelVib, 0.0f } }));
        const bool depthOk = depth0 == 0.0f && depthHalf > 0.01f && rate > 0.01f && shape > 0.01f && wheel > 0.01f;
        std::printf ("MOD MATRIX depth / LFO 2: Pressure depth 0 = its amounts at 0 (%.0f%%), depth 50%% changes %.0f%%; "
                     "LFO 2 rate %.0f%%, wave %.0f%%; wheel vibrato amount %.0f%%: %s\n",
                     depth0 * 100, depthHalf * 100, rate * 100, shape * 100, wheel * 100, depthOk ? "ok" : "FAILED");
        ok &= depthOk;
    }

    // RIBBON (0.33.0): CC 9 (a touch strip). At the centre (64) nothing changes, exactly; with a
    // Ribbon > Pitch route of 100 % the right end bends up an octave and the left end down an octave;
    // without any ribbon route CC 9 changes nothing at all (other functionality untouched).
    {
        auto run = [] (float amount, int cc9)
        {
            Player g;
            setParam (g.proc, mug::id::stFreePhase, 0);
            setParam (g.proc, mug::id::osc1Wave, 0);   // one pure triangle, so zero crossings = pitch
            setParam (g.proc, mug::id::mixOsc2, 0); setParam (g.proc, mug::id::mixOsc3, 0); setParam (g.proc, mug::id::cutoff, 8000);
            setParam (g.proc, mug::mod::cellId (mug::mod::ribbon, mug::mod::pitch), amount);
            if (cc9 >= 0) g.at (0.0, Msg::cc (1, 9, cc9));
            g.at (0.01, Msg::on (1, 48, 100));
            g.runUntil (1.5);
            return g.out;
        };
        const auto plain = run (0.0f, -1), centre = run (1.0f, 64), up = run (1.0f, 127), down = run (1.0f, 0),
                   noRoute = run (0.0f, 127);
        const float centreDiff = relativeDifference (plain, centre), noRouteDiff = relativeDifference (plain, noRoute);
        const double upRatio = crossingRate (up, 0.5, 1.4) / crossingRate (plain, 0.5, 1.4);
        const double downRatio = crossingRate (down, 0.5, 1.4) / crossingRate (plain, 0.5, 1.4);
        const bool ribbonOk = centreDiff == 0.0f && noRouteDiff == 0.0f && upRatio > 1.9 && upRatio < 2.1
                           && downRatio > 0.47 && downRatio < 0.53;
        std::printf ("RIBBON (CC 9): centre changes %.4f%%, no route %.4f%%; Ribbon > Pitch 100%%: right end x%.3f, left end x%.3f: %s\n",
                     centreDiff * 100, noRouteDiff * 100, upRatio, downRatio, ribbonOk ? "ok" : "FAILED");
        ok &= ribbonOk;
    }

    // RIBBON touch glide (0.33.1): a finger landing far from where the strip was (a jump > 20 %) slides there
    // in ~150 ms instead of jumping; small moves after that follow at once; lifting (back to 64) glides too.
    {
        Player g;
        auto& r = g.proc.getEngine().ribbonDisplay;
        g.at (0.20, Msg::cc (1, 9, 127));   // touch at the right end
        g.runUntil (0.20); const float before = r.load();
        g.runUntil (0.275); const float mid = r.load();
        g.runUntil (0.40); const float landed = r.load();
        g.at (0.50, Msg::cc (1, 9, 121));   // the finger slides a little (5 % of the strip)
        g.runUntil (0.512); const float followed = r.load();
        g.at (0.60, Msg::cc (1, 9, 64));    // lift: back to the centre
        g.runUntil (0.675); const float midBack = r.load();
        g.runUntil (0.80); const float centre = r.load();
        const float slide = (121.0f - 64.0f) / 63.0f;
        const bool glideOk = before == 0.0f && mid > 0.3f && mid < 0.7f && landed == 1.0f
                          && std::abs (followed - slide) < 1.0e-6f && midBack > 0.2f && midBack < 0.7f && centre == 0.0f;
        std::printf ("RIBBON touch glide: halfway after 75 ms %.2f, landed %.2f; a small slide follows at once (%.3f of %.3f); "
                     "lift halfway %.2f, then centre %.2f: %s\n",
                     mid, landed, followed, slide, midBack, centre, glideOk ? "ok" : "FAILED");
        ok &= glideOk;
    }

    // RIBBON vibrato hold (0.33.2): with a Ribbon > Pitch route, the pitch vibrato pauses while the ribbon slides
    // (a step every 30 ms, like a real touch strip) and comes back once it rests. Measured against the same slide
    // with no vibrato at all: nearly equal during the slide, clearly different again 0.5 s after it.
    {
        auto run = [] (float vib, float ribbonPitch)
        {
            Player g;
            setParam (g.proc, mug::id::stFreePhase, 0); setParam (g.proc, mug::id::osc1Wave, 0);
            setParam (g.proc, mug::id::mixOsc2, 0); setParam (g.proc, mug::id::mixOsc3, 0); setParam (g.proc, mug::id::cutoff, 8000);
            setParam (g.proc, mug::id::lfoShape, 1); setParam (g.proc, mug::id::lfoRate, 5.0f); setParam (g.proc, mug::id::lfoPitch, vib);
            setParam (g.proc, mug::mod::cellId (mug::mod::ribbon, mug::mod::pitch), ribbonPitch);
            g.at (0.01, Msg::on (1, 60, 100));
            for (int k = 1; k <= 60; ++k)
                g.at (0.5 + 0.03 * k, Msg::cc (1, 9, 64 + k));   // ends at 2.3 s
            g.runUntil (3.6);
            return g.out;
        };
        // Pitch curves, not waveforms (the vibrato before the slide shifts the phase for good): one frequency per
        // cycle from upward zero crossings, in semitones; the RMS of held - dry at each held cycle.
        auto curve = [] (const Audio& b)
        {
            std::vector<std::pair<double, double>> c;
            double last = -1;
            for (int n = 1; n < b.frames(); ++n)
            {
                const float x0 = b.at (0, n - 1), x1 = b.at (0, n);
                if (x0 < 0.0f && x1 >= 0.0f)
                {
                    const double t = (n - 1 + x0 / (x0 - x1)) / 48000.0;
                    if (last > 0) c.push_back ({ 0.5 * (t + last), 12.0 * std::log2 (1.0 / (t - last) / 261.63) });
                    last = t;
                }
            }
            return c;
        };
        auto window = [&] (const Audio& a, const Audio& b, double t0, double t1)
        {
            const auto ca = curve (a), cb = curve (b);
            double sum = 0; int cnt = 0; size_t k = 0;
            for (const auto& [t, v] : ca)
            {
                if (t < t0 || t > t1) continue;
                while (k + 1 < cb.size() && cb[k + 1].first < t) ++k;
                if (k + 1 >= cb.size()) break;
                const double w = (t - cb[k].first) / (cb[k + 1].first - cb[k].first);
                const double ref = cb[k].second + w * (cb[k + 1].second - cb[k].second);
                sum += (v - ref) * (v - ref); ++cnt;
            }
            return cnt > 0 ? std::sqrt (sum / cnt) : 0.0;   // semitones
        };
        const auto held = run (1.0f, 1.0f), dry = run (0.0f, 1.0f), noRoute = run (1.0f, 0.0f), noRouteDry = run (0.0f, 0.0f);
        const double during = window (held, dry, 0.9, 2.3), after = window (held, dry, 2.9, 3.5);
        const double untouched = window (noRoute, noRouteDry, 0.9, 2.3);   // no Ribbon > Pitch route: vibrato stays
        const bool holdOk = during < 0.1 && after > 0.5 && untouched > 0.5;   // a 1 st sine vibrato is 0.71 st RMS
        std::printf ("RIBBON vibrato hold: pitch vs no vibrato while sliding %.3f st RMS, 0.6 s after %.2f st; without a Ribbon > Pitch "
                     "route the vibrato stays (%.2f st): %s\n", during, after, untouched, holdOk ? "ok" : "FAILED");
        ok &= holdOk;
    }

    // OSC 1/2 (0.31.0): a matrix destination that crossfades osc 1 against osc 2. LFO 1 at STEREO
    // LFO PHASE 180 moves the two layers to opposite sides: the sides must differ a lot, while the
    // mono sum (L + R) stays close to the unmodulated one (only the filter's soft saturation differs).
    {
        auto run = [] (float amount, Audio& keep)
        {
            Synth p;
            setParam (p, mug::id::stLink, 0); setParam (p, mug::id::stFreePhase, 0);
            for (auto* pid : { mug::id::stDetune, mug::id::stFilter, mug::id::stDrift, mug::id::stEnv, mug::id::stPing })
                setParam (p, pid, 0.0f);
            setParam (p, mug::id::stLfoPhase, 180); setParam (p, mug::id::lfoShape, 1); setParam (p, mug::id::lfoRate, 3.0f);
            setParam (p, mug::id::osc2Range, 1); setParam (p, mug::id::osc2Wave, 2); setParam (p, mug::id::mixOsc2, 1.0f);
            setParam (p, mug::id::mixOsc3, 0.0f); setParam (p, mug::id::cutoff, 6000); setParam (p, mug::id::drive, 0);
            setParam (p, mug::mod::cellId (mug::mod::lfo1, mug::mod::oscMix), amount);
            render (p, {}, chord ({ 57 }, 2.0), 2, &keep);
        };
        Audio off, on;
        run (0.0f, off); run (1.0f, on);
        double midD = 0, midE = 0, sideOn = 0, sideOff = 0;
        for (int n = 4800; n < 4 * 24000; ++n)
        {
            const double l0 = off.at (0, n), r0 = off.at (1, n), l1 = on.at (0, n), r1 = on.at (1, n);
            midD += ((l1 + r1) - (l0 + r0)) * ((l1 + r1) - (l0 + r0)); midE += (l0 + r0) * (l0 + r0);
            sideOn += (l1 - r1) * (l1 - r1); sideOff += (l0 - r0) * (l0 - r0);
        }
        const double midChange = midE > 0 ? midD / midE : 1.0, side = midE > 0 ? sideOn / midE : 0.0;
        const bool oscMixOk = sideOff == 0.0 && side > 0.2 && midChange < 0.25 * side;
        std::printf ("OSC 1/2: LFO 1 at 180 deg: side signal %.0f%% of the mono sum (0 without the route), mono sum changes %.1f%%: %s\n",
                     side * 100, midChange * 100, oscMixOk ? "ok" : "FAILED");
        ok &= oscMixOk;
    }

    // L/R LFO RATE (0.28.0): the right side's LFO 1 runs faster, so the sides' filter sweeps drift
    // in and out of step. Offset 0 keeps them in step (bit-identical sides); with LINK it is ignored.
    {
        auto run = [] (float offset, bool link, Audio& keep)
        {
            Synth p;
            setParam (p, mug::id::stLink, link ? 1.0f : 0.0f); setParam (p, mug::id::stFreePhase, 0);
            for (auto* pid : { mug::id::stDetune, mug::id::stFilter, mug::id::stDrift, mug::id::stEnv,
                               mug::id::stLfoPhase, mug::id::stPing })
                setParam (p, pid, 0.0f);
            setParam (p, mug::id::lfoFilter, 0.6f); setParam (p, mug::id::lfoRate, 1.0f);
            setParam (p, mug::id::stLfoRate, offset);
            render (p, {}, chord ({ 48, 55 }, 4.0), 4, &keep);
        };
        auto sideDiff = [] (const Audio& b, double t0, double t1)
        {
            double d = 0, e = 0;
            for (int n = (int) (t0 * 48000); n < (int) (t1 * 48000); ++n)
            {
                const double l = b.at (0, n), r = b.at (1, n);
                d += (l - r) * (l - r); e += l * l + r * r;
            }
            return e > 0 ? d / e : 0.0;
        };
        Audio off, on, linked;
        run (0.0f, false, off); run (0.25f, false, on); run (0.25f, true, linked);
        // 1 Hz vs 1.25 Hz: in step at the start, half a cycle apart after 2 s (most different)
        const double early = sideDiff (on, 0.2, 0.6), late = sideDiff (on, 1.8, 2.2);
        const bool lfoRateOk = sideDiff (off, 0.2, 3.8) == 0.0 && sideDiff (linked, 0.2, 3.8) == 0.0 && late > 4.0 * early && late > 0.05;
        std::printf ("L/R LFO RATE: +25%% at 1 Hz: sides differ %.1f%% early, %.1f%% after 2 s (0 at offset 0 and with LINK): %s\n",
                     early * 100, late * 100, lfoRateOk ? "ok" : "FAILED");
        ok &= lfoRateOk;

        // 0.28.1, bipolar: -25 % (left faster) must be +25 % with the sides swapped.
        Audio neg;
        run (-0.25f, false, neg);
        float mirror = 0.0f;
        for (int n = 0; n < neg.frames(); ++n)
            mirror = std::max ({ mirror, std::abs (neg.at (0, n) - on.at (1, n)),
                                           std::abs (neg.at (1, n) - on.at (0, n)) });
        const bool mirrorOk = mirror < 1.0e-6f && sideDiff (neg, 1.8, 2.2) > 0.05;
        std::printf ("L/R LFO RATE -25%% = +25%% mirrored (largest difference %.2g): %s\n", mirror, mirrorOk ? "ok" : "FAILED");
        ok &= mirrorOk;
    }

    // Pitch wheel, MPE-style (0.15.0): channel 1's wheel bends notes on every channel (Logic
    // spreads notes over channels 2-16 because Mug supports MPE; before 0.15.0 the wheel then bent
    // nothing). Another channel's bend moves only that channel's notes.
    {
        auto ratio = [] (int noteChannel, int wheelChannel)
        {
            Player g;
            setParam (g.proc, mug::id::osc1Wave, 0); setParam (g.proc, mug::id::mixOsc2, 0);
            setParam (g.proc, mug::id::stLink, 1);   setParam (g.proc, mug::id::cutoff, 8000);
            g.at (0.0, Msg::on (noteChannel, 57, 100));
            g.at (0.5, Msg::bend (wheelChannel, 16383));
            g.runUntil (1.5);
            return crossingRate (g.out, 1.0, 1.45) / crossingRate (g.out, 0.1, 0.45);
        };
        const double master = ratio (3, 1), own = ratio (3, 3), other = ratio (3, 4);
        const bool good = master > 1.09 && master < 1.16 && own > 1.09 && own < 1.16 && other > 0.99 && other < 1.01;
        std::printf ("pitch wheel: ch 1 wheel bends a ch 3 note x%.3f, ch 3 bend x%.3f, ch 4 bend leaves it x%.3f: %s\n",
                     master, own, other, good ? "ok" : "FAILED");
        ok &= good;
    }

    // Every parameter has a control on the panel (0.11.0: sliders, the slope switch, new knobs).
    {
        Synth proc;
        MugEditorMS editor (proc);
        std::string missing;
        for (const auto& spec : mug::parameterSpecs())
            if (! editor.showsParameter (spec.id))
                missing += std::string (missing.empty() ? "" : ", ") + spec.id;
        std::printf ("panel: %d parameters, %s\n", (int) proc.params.all().size(),
                     missing.empty() ? "every one has a control: ok" : ("missing: " + missing).c_str());
        ok &= missing.empty() && proc.params.all().size() == mug::parameterSpecs().size();
    }

    // Clicks (0.10.0): no preset's loudness contour may jump. Played like drums: hits released
    // early (in the decay), late (after it), retriggered fast on one key, and 34 keys at once
    // (more than the 32 voices, so voices get stolen).
    {
        const auto& presets = mug::factoryPresets();
        float worst = 0.0f;
        std::string worstName;
        for (int i = 0; i < (int) presets.size(); ++i)
        {
            std::vector<NoteEvent> e;
            for (int h = 0; h < 12; ++h)                        // early / late releases
                { e.push_back ({ h * 0.35, 48, true }); e.push_back ({ h * 0.35 + (h % 2 ? 0.03 : 0.3), 48, false }); }
            for (int h = 0; h < 16; ++h)                        // fast repeats (16ths at 120 bpm)
                { e.push_back ({ 4.5 + h * 0.125, 50, true }); e.push_back ({ 4.5 + h * 0.125 + 0.05, 50, false }); }
            for (int k = 0; k < mug::Engine::numVoices + 2; ++k)   // more keys than voices: voice stealing (32 since 1.4.7)
                { e.push_back ({ 7.0 + k * 0.01, 24 + k * 2, true }); e.push_back ({ 7.6, 24 + k * 2, false }); }
            Synth proc;
            proc.setCurrentProgram (i);
            render (proc, {}, e, 9);
            const float jump = proc.getEngine().takeMaxAmpJump();
            if (jump >= 0.03f)
                std::printf ("  click in %s: loudness contour jumped by %.3f\n", presets[(size_t) i].displayName().c_str(), jump);
            if (jump > worst) { worst = jump; worstName = presets[(size_t) i].displayName(); }
        }
        const bool good = worst < 0.03f;
        std::printf ("clicks: largest loudness-contour jump %.3f (%s; limit 0.03): %s\n",
                     worst, worstName.c_str(), good ? "ok" : "FAILED");
        ok &= good;
    }

    {
        Synth proc;
        ok &= report ("linked", (setParam (proc, mug::id::stLink, 1), render (proc, wavFile (outDir / "mug_linked.wav"))));
    }

    // Every factory preset: IDs must exist; render a phrase that suits the category.
    {
        const auto presetDir = outDir / "presets";
        if (writeWavs) fs::create_directories (presetDir);
        const auto& presets = mug::factoryPresets();
        std::printf ("%-28s %-30s %-40s %s\n", "", "no pressure", "with aftertouch ramp", "velocity 45 vs 127");
        for (int i = 0; i < (int) presets.size(); ++i)
        {
            // Fresh, identical processors for both renders, so the only difference is pressure.
            Synth proc, pressed;
            const auto& preset = presets[(size_t) i];
            for (const auto& [pid, value] : preset.values)
                if (proc.params.find (pid) == nullptr)
                {
                    std::printf ("preset %s uses unknown parameter id '%s'\n", preset.name, pid);
                    ok = false;
                }

            proc.setCurrentProgram (i);
            pressed.setCurrentProgram (i);
            const std::string cat (preset.category);
            std::vector<NoteEvent> events;
            if (cat == "Bass")                         events = sequence ({ 36, 36, 43, 34 }, 0.45, 0.02);
            else if (cat == "Lead")                    events = sequence ({ 60, 63, 67, 72, 70 }, 0.5, 0.05);
            else if (cat == "Pluck")  events = sequence ({ 60, 64, 67, 72, 67, 64, 60, 55 }, 0.25);
            else if (cat == "Drums")
            {
                // Repeated hits on the preset's suggested key (General MIDI drum map).
                const std::string name (preset.name);
                auto has = [&name] (const char* w) { return name.find (w) != std::string::npos; };
                const int key = has ("Kick") ? 36 : has ("Crack") ? 38 : has ("Snare") ? 40
                              : has ("Closed") ? 42 : has ("Open") ? 46 : has ("Tom") ? 45 : 56;
                events = hits (key, 16, 0.3, 0.12);
            }
            else                                       events = chord ({ 48, 55, 60, 64 }, 3.0);

            std::string base = preset.displayName();
            if (const auto colon = base.find (':'); colon != std::string::npos) base.replace (colon, 1, " -");
            char num[8]; std::snprintf (num, sizeof num, "%02d ", i);
            const fs::path file = presetDir / (num + base + ".wav");
            Audio baseAudio, pressedAudio;
            const auto s = render (proc, wavFile (file), events, 5, &baseAudio);

            auto pressedEvents = events;
            addPressureRamp (pressedEvents, 0.3, 1.3);   // channel aftertouch, held to the end
            const fs::path pressedFile = presetDir / (num + base + " (pressed).wav");
            const auto sp = render (pressed, wavFile (pressedFile), pressedEvents, 5, &pressedAudio);
            const float reaction = relativeDifference (baseAudio, pressedAudio);

            // Velocity: the same phrase played hard (127) and soft (45).
            Audio hardAudio, softAudio;
            { Synth h; h.setCurrentProgram (i); render (h, {}, withVelocity (events, 127), 5, &hardAudio); }
            { Synth q; q.setCurrentProgram (i); render (q, {}, withVelocity (events, 45), 5, &softAudio); }
            const float velReaction = relativeDifference (hardAudio, softAudio);
            const double velLevel = std::sqrt (energy (softAudio, 0, 5) / (energy (hardAudio, 0, 5) + 1e-20));

            const bool good = s.finite && s.peak > 0.02f && s.peak < 1.0f
                           && sp.finite && sp.peak < 1.0f && sp.correlation > -0.1f && reaction > 0.05f
                           && velReaction > 0.05f;
            std::printf ("%-28s peak %.3f rms %.4f corr %+.2f | peak %.3f rms %.4f corr %+.2f  change %3.0f%%"
                         " | soft/hard level %.2f change %3.0f%%  %s\n",
                         preset.displayName().c_str(),
                         s.peak, 0.5f * (s.rmsL + s.rmsR), s.correlation,
                         sp.peak, 0.5f * (sp.rmsL + sp.rmsR), sp.correlation, reaction * 100.0f,
                         velLevel, velReaction * 100.0f,
                         good ? "" : "<-- FAIL");
            ok &= good;
        }
    }

    ok &= runPerKeyTests();
    ok &= runPedalTests();
    ok &= runWheelModeTests();
    ok &= runJuceSongTests (songs);

    // Voice monitor order: notes played top-down land in voice slots high-to-low; the monitor
    // must still show them low to high, free voices last, fading tail before a held same note.
    {
        Player p;
        p.at (0.00, Msg::on (1, 72, 100));
        p.at (0.01, Msg::on (1, 64, 100));
        p.at (0.02, Msg::on (1, 55, 100));
        p.at (0.03, Msg::on (1, 48, 100));
        p.at (0.10, Msg::off (1, 64));                         // 64 fades out...
        p.at (0.12, Msg::on (1, 64, 100));       // ...while 64 is pressed again
        p.runUntil (0.15);
        const int firstSlot = p.proc.getEngine().voiceMonitor.note[0].load();
        MugEditorMS editor (p.proc);
        struct Col { int note, state; };
        std::vector<Col> cols;
        for (const auto& [n, st] : editor.voiceMonitorColumns()) cols.push_back ({ n, st });
        std::string shown;
        bool ascending = true, freeLast = true, tailFirst = false;
        int prev = -1;
        bool seenFree = false;
        for (size_t i = 0; i < cols.size(); ++i)
        {
            const auto& c = cols[i];
            shown += (c.state == 0 ? std::string ("-") : std::to_string (c.note) + (c.state == 2 ? "r" : "")) + " ";
            if (c.state == 0) { seenFree = true; continue; }
            if (seenFree) freeLast = false;
            if (c.note < prev) ascending = false;
            if (c.note == 64 && c.state == 2 && i + 1 < cols.size() && cols[i + 1].note == 64 && cols[i + 1].state == 1)
                tailFirst = true;
            prev = c.note;
        }
        const bool good = firstSlot == 72 && ascending && freeLast && tailFirst;
        std::printf ("voice monitor order: voice slot 1 plays %d; columns shown: %s %s\n",
                     firstSlot, shown.c_str(), good ? "ok" : "<-- FAIL");
        ok &= good;
    }

    // Polyphonic aftertouch routing: pressure on a held key changes the sound; pressure on a
    // key that is not playing must change nothing at all.
    {
        auto events = chord ({ 60, 67 }, 2.5);
        Audio none, onHeld, onOther;
        { Synth p; render (p, {}, events, 3, &none); }
        { Synth p; auto e = events; addPressureRamp (e, 0.3, 1.0, 60); render (p, {}, e, 3, &onHeld); }
        { Synth p; auto e = events; addPressureRamp (e, 0.3, 1.0, 62); render (p, {}, e, 3, &onOther); }
        const float held = relativeDifference (none, onHeld), other = relativeDifference (none, onOther);
        const bool good = held > 0.05f && other == 0.0f;
        std::printf ("poly aftertouch: held key changes sound %.0f%%, unplayed key %.4f%%  %s\n",
                     held * 100.0f, other * 100.0f, good ? "ok" : "<-- FAIL");
        ok &= good;
    }

    // Velocity: loudness and envelope response, each checked in isolation (Init preset,
    // fresh processors so only the tested setting differs).
    {
        const auto events = chord ({ 48, 60, 64 }, 1.5);
        auto renderWith = [&] (int velocity, std::initializer_list<std::pair<const char*, float>> params)
        {
            Synth p;
            for (const auto& [pid, v] : params) setParam (p, pid, v);
            Audio out;
            render (p, {}, withVelocity (events, velocity), 2, &out);
            return out;
        };
        using namespace mug::id;

        // 1. Velocity fully off: soft and hard notes must be identical.
        const float off = relativeDifference (renderWith (127, { { velAmp, 0 }, { velFilterEnv, 0 } }),
                                              renderWith (30,  { { velAmp, 0 }, { velFilterEnv, 0 } }));
        // 2. Loudness at the default setting: soft notes quieter.
        const auto hard = renderWith (127, {}), soft = renderWith (30, {});
        const double loudRatio = std::sqrt (energy (soft, 0, 1.5) / energy (hard, 0, 1.5));
        // 3. Filter envelope: no effect at full velocity, darker (different) at low velocity.
        const float envAtFull = relativeDifference (renderWith (127, { { velAmp, 0 }, { velFilterEnv, 0 } }),
                                                    renderWith (127, { { velAmp, 0 }, { velFilterEnv, 1 } }));
        const float envAtSoft = relativeDifference (renderWith (30, { { velAmp, 0 }, { velFilterEnv, 0 } }),
                                                    renderWith (30, { { velAmp, 0 }, { velFilterEnv, 1 } }));
        // 4. Attack: slow attack (0.5 s); hard hits should get much louder in the first 100 ms.
        const auto fastHit = renderWith (127, { { velAmp, 0 }, { velFilterEnv, 0 }, { aAttack, 0.5f }, { fAttack, 0.5f }, { velAttack, 1 } });
        const auto softHit = renderWith (1,   { { velAmp, 0 }, { velFilterEnv, 0 }, { aAttack, 0.5f }, { fAttack, 0.5f }, { velAttack, 1 } });
        const double attackRatio = energy (fastHit, 0, 0.1) / (energy (softHit, 0, 0.1) + 1e-20);

        // 5. Contour > Pitch: with a 24 st sweep, the start of the note is much higher than later.
        const auto swept = renderWith (127, { { pitchEnv, 24 }, { fDecay, 0.1f }, { fSustain, 0 }, { mixOsc2, 0 },
                                              { cutoff, 18000 }, { contour, 0 }, { stLink, 1 } });
        const double sweepRatio = crossingRate (swept, 0.005, 0.03) / crossingRate (swept, 0.4, 0.6);
        // 6. Hi-Pass at 2 kHz removes most of a low saw chord's energy.
        const auto full = renderWith (127, {}), thin = renderWith (127, { { hpCutoff, 2000 } });
        const double hpRatio = std::sqrt (energy (thin, 0, 1.5) / energy (full, 0, 1.5));
        std::printf ("drum helpers: pitch sweep start/settled %.1fx | hi-pass 2 kHz keeps %.0f%% of level  %s\n",
                     sweepRatio, hpRatio * 100.0, (sweepRatio > 2.0 && hpRatio < 0.5) ? "ok" : "<-- FAIL");
        ok &= sweepRatio > 2.0 && hpRatio < 0.5;

        const bool good = off == 0.0f && loudRatio < 0.8 && envAtFull == 0.0f && envAtSoft > 0.05f && attackRatio > 4.0;
        std::printf ("velocity: off identical %s | soft/hard level %.2f | filter env at full %.4f%%, soft %.0f%% "
                     "| first-100ms energy hard/soft %.1fx  %s\n",
                     off == 0.0f ? "yes" : "NO", loudRatio, envAtFull * 100.0f, envAtSoft * 100.0f, attackRatio,
                     good ? "ok" : "<-- FAIL");
        ok &= good;
    }

    {
        Synth proc;   // defaults: LINK off, stereo spread on
        setParam (proc, mug::id::chorus, 1);
        setParam (proc, mug::id::dlyMix, 0.25f);
        ok &= report ("stereo", render (proc, wavFile (outDir / "mug_default.wav")));
    }

    // 1.5.1: the displays wait until their sound is heard: a reading shows the given number of ticks later, and each
    // piece of sound is drawn exactly once, also when the wait changes; the plug-in tells the clock its block size.
    {
        Player g;
        MugEditorMS editor (g.proc);
        auto noteShown = [&] { const auto c = editor.voiceMonitorColumns(); return c[0].second == 1 && c[0].first == 60; };
        const double tick = 1.0 / 30.0;
        const double before = g.proc.heardClock.secondsToWait (8000.0, tick);
        for (int i = 0; i < 4; ++i) editor.tickHeardLater (2);
        g.at (0.0, Msg::on (1, 60, 100));
        g.runUntil (0.032);   // 1536 samples, every 2nd fed to the waveform display
        std::string seen;
        for (int i = 0; i < 4; ++i)
        {
            editor.tickHeardLater (2);
            seen += noteShown() ? '1' : '0';
            seen += editor.waveSamplesShown() > 0 ? 'w' : '-';
        }
        const long once = editor.waveSamplesShown();
        editor.tickHeardLater (3);   // a longer wait shows the same reading again: its sound is not drawn twice
        const bool counted = once == 768 && editor.waveSamplesShown() == 768;
        editor.tickHeardLater (0);
        g.runUntil (0.064);
        editor.tickHeardLater (2);
        g.runUntil (0.096);
        editor.tickHeardLater (0);   // a shorter wait passes over a reading: its sound is not lost
        const bool kept = editor.waveSamplesShown() == 3 * 768;
        const double after = g.proc.heardClock.secondsToWait (8000.0, tick);   // (512 samples at 8 kHz: a wait on any device)
        g.proc.hostLatency (3.0);    // as Logic tells of slower tracks
        const double told = g.proc.heardClock.secondsToWait (8000.0, tick);
        const bool good = seen == "0-0-1w1w" && counted && kept && before == 0.0 && after > 0.0 && told > 2.9 && told > after;
        std::printf ("displays wait for the sound: a 2-tick wait shows %s, %ld of 2304 samples drawn, wait %.3f -> %.3f s, host says 3 s: %.3f s: %s\n",
                     seen.c_str(), editor.waveSamplesShown(), before, after, told, good ? "ok" : "FAILED");
        ok &= good;
    }

    // 1.6.2: the mod wheel's rings: every knob a wheel route moves shows where the wheel takes it (Super Android: CUTOFF up,
    // DRIVE up; nothing else); Basic Saws' wheel is a vibrato (MOD PITCH); wheel down: no rings.
    {
        auto wheelShot = [&] (const char* preset, int wheel, bool picture)
        {
            Player g;
            g.proc.setCurrentProgram (mug::presetIndex (preset));
            for (int n : { 57, 60, 64 }) g.at (0.0, Msg::on (1, n, 100));
            g.at (0.05, Msg::cc (1, 1, wheel));
            g.runUntil (0.3);
            MugEditorMS editor (g.proc);
            editor.tick();
            std::map<std::string, float> got;
            for (const char* pid : { mug::id::cutoff, mug::id::drive, mug::id::emphasis, mug::id::lfoPitch, mug::id::volume })
                got[pid] = editor.wheelTargetOf (pid);
            if (picture) ok &= savePng (editor, outDir / "mug_gui_wheel.png");
            return got;
        };
        const auto sa = wheelShot ("Super Android", 127, true), saDown = wheelShot ("Super Android", 0, false), bs = wheelShot ("Basic Saws", 127, false);
        const bool good = sa.at (mug::id::cutoff) > 0.0f && sa.at (mug::id::drive) > 0.0f && sa.at (mug::id::emphasis) < 0.0f
                       && sa.at (mug::id::lfoPitch) < 0.0f && sa.at (mug::id::volume) < 0.0f
                       && saDown.at (mug::id::cutoff) < 0.0f && saDown.at (mug::id::drive) < 0.0f
                       && bs.at (mug::id::lfoPitch) > 0.0f && bs.at (mug::id::cutoff) < 0.0f;
        std::printf ("mod wheel rings: Super Android CUTOFF -> %.2f, DRIVE -> %.2f, others none; wheel down none; Basic Saws MOD PITCH -> %.2f: %s\n",
                     sa.at (mug::id::cutoff), sa.at (mug::id::drive), bs.at (mug::id::lfoPitch), good ? "ok" : "FAILED");
        ok &= good;
    }

    // 1.7.0: the wheel and pressure marks are on every kind of control: with a wheel and a pressure route to every destination,
    // each knob, slider, fader and row they move shows where the wheel takes it and a dot per pressed key; released and the
    // wheel down: none. Picture mug_gui_marks.png.
    {
        namespace mod = mug::mod;
        using namespace mug::id;
        Player g;
        for (int d = 0; d < mod::numDst; ++d)
            for (int s : { (int) mod::wheel, (int) mod::press })
                if (const char* cell = mod::cellId (s, d)) setParam (g.proc, cell, s == mod::wheel ? 0.3f : 0.5f);
        for (const char* pid : { osc1Spread, osc2Spread, osc3Spread }) setParam (g.proc, pid, 30.0f);
        for (const char* pid : { osc2Morph, osc3Morph, lfoFilter, lfoAmp, drive, emphasis }) setParam (g.proc, pid, 0.2f);
        setParam (g.proc, lfoPitch, 1.0f);
        setParam (g.proc, osc1Wave, 3);
        setParam (g.proc, osc3Wave, 0);   // (a Pulse by default: PW, not MORPH)
        setParam (g.proc, mixOsc1, 0.5f);
        setParam (g.proc, mixOsc2, 0.6f);
        const char* moved[] { cutoff, emphasis, contour, drive, volume, lfoRate, lfo2Rate, lfoPitch, lfoFilter, lfoAmp, stDetune, stFilter,
                              mixOsc1, mixOsc2, osc1Pw, osc2Morph, osc3Morph, osc1Spread, osc2Spread, osc3Spread };
        for (int n : { 48, 55, 60 }) g.at (0.0, Msg::on (1, n, 100));
        g.at (0.1, Msg::keyPressure (1, 48, 110));
        g.at (0.1, Msg::keyPressure (1, 60, 55));
        g.at (0.1, Msg::cc (1, 1, 100));
        g.runUntil (0.4);
        MugEditorMS editor (g.proc);
        editor.tick();
        std::string missing;
        for (const char* pid : moved)
            if (editor.pressureDotsOn (pid) != 2 || editor.wheelTargetOf (pid) < 0.0f) missing += std::string (" ") + pid;
        const bool others = editor.pressureDotsOn (mixNoise) == 0 && editor.wheelTargetOf (mixNoise) < 0.0f && editor.pressureDotsOn (osc1Morph) == 0;
        ok &= savePng (editor, outDir / "mug_gui_marks.png");
        g.at (0.5, Msg::keyPressure (1, 48, 0));
        g.at (0.5, Msg::keyPressure (1, 60, 0));
        g.at (0.5, Msg::cc (1, 1, 0));
        g.runUntil (0.9);
        editor.tick();
        std::string left;
        for (const char* pid : moved)
            if (editor.pressureDotsOn (pid) != 0 || editor.wheelTargetOf (pid) >= 0.0f) left += std::string (" ") + pid;
        const bool good = missing.empty() && others && left.empty();
        std::printf ("wheel and pressure marks: %d controls of every kind marked (missing:%s), unmoved ones not %d, gone at rest (left:%s): %s\n",
                     (int) std::size (moved), missing.empty() ? " none" : missing.c_str(), others, left.empty() ? " none" : left.c_str(), good ? "ok" : "FAILED");
        ok &= good;
    }

    // 1.7.0: the mixer: each source's meter follows its own fader, the output's both sides move; and faders and rows by real
    // mouse events: a drag from the cap, Shift = 4 times finer, no jump, a double-click's default, a click on the travel.
    {
        namespace gk = eacp::Graphics;
        using namespace mug::id;
        auto metersWith = [] (std::initializer_list<std::pair<const char*, float>> values)
        {
            Player g;
            for (const auto& [pid, v] : values) setParam (g.proc, pid, v);
            g.at (0.0, Msg::on (1, 60, 100));
            g.runUntil (0.3);
            MugEditorMS editor (g.proc);
            editor.tick();
            return editor.mixerMeters();
        };
        bool good = true;
        const char* mix[] { mixOsc1, mixOsc2, mixOsc3, mixNoise };
        std::string shown;
        for (int only = 0; only < 4; ++only)
        {
            const auto m = metersWith ({ { mix[0], only == 0 ? 1.0f : 0.0f }, { mix[1], only == 1 ? 1.0f : 0.0f },
                                         { mix[2], only == 2 ? 1.0f : 0.0f }, { mix[3], only == 3 ? 1.0f : 0.0f } });
            for (int i = 0; i < 4; ++i) good &= (m[(size_t) i] > 5) == (i == only);
            good &= m[4] > 5 && m[5] > 5;
            shown += " " + std::to_string (m[(size_t) only]);
        }
        const auto silent = metersWith ({ { volume, -36.0f } }), loud = metersWith ({ { volume, 6.0f } });
        good &= silent[4] < loud[4] && silent[0] == loud[0];

        Synth proc;
        MugEditorMS editor (proc);
        auto send = [&] (gk::MouseEventType type, float x, float y, bool shift)
        {
            gk::MouseEvent e;
            e.pos = e.downPos = { x, y };
            e.type = type;
            e.modifiers.shift = shift;
            editor.view().dispatchMouseEvent (e);
        };
        auto drag = [&] (float x, float y, float dx, float dy, bool shift)
        {
            send (gk::MouseEventType::Down, x, y, shift);
            for (int i = 1; i <= 4; ++i) send (gk::MouseEventType::Dragged, x + dx * (float) i / 4, y + dy * (float) i / 4, shift);
            send (gk::MouseEventType::Up, x + dx, y + dy, shift);
        };
        // OSC 2's fader: its slot at x 580, 1 at y 92, 0 at y 166
        setParam (proc, mixOsc2, 0.5f);
        editor.tick();
        drag (580, 131, 0, -18.5f, false);
        const float full = value (proc, mixOsc2);
        setParam (proc, mixOsc2, 0.5f);
        editor.tick();
        drag (580, 131, 0, -18.5f, true);
        const float fine = value (proc, mixOsc2);
        drag (580, 166, 0, 0, false);
        const float clicked = value (proc, mixOsc2);
        good &= std::abs (full - 0.75f) < 0.01f && std::abs (fine - 0.5625f) < 0.01f && clicked < 0.01f;
        // STEREO FIELD's DRIFT row: x 48, name 60, so 0 at x 116 and 1 at 172; its middle y 386 + 60 + 5 * 23.5
        setParam (proc, stDrift, 0.0f);
        editor.tick();
        drag (116, 564, 28, 0, false);
        const float row = value (proc, stDrift);
        good &= std::abs (row - 0.5f) < 0.02f;
        std::printf ("mixer: meters alone%s, output %d -> %d; fader drag 0.50 -> %.2f, Shift -> %.4f, a click at 0 -> %.2f, a row 0 -> %.2f: %s\n",
                     shown.c_str(), silent[4], loud[4], full, fine, clicked, row, good ? "ok" : "FAILED");
        ok &= good;
    }

    // 32 voices (1.4.7): 13 keys held, one released: the voice monitor widens to 16 columns with the count line.
    {
        Player g;
        for (int k = 0; k < 13; ++k) g.at (0.0, Msg::on (1, 36 + 3 * k, 100));
        g.at (0.06, Msg::keyPressure (1, 48, 110));
        g.at (0.28, Msg::off (1, 72));
        g.runUntil (0.32);
        MugEditorMS editor (g.proc);
        ok &= savePng (editor, outDir / "mug_gui_voices.png");
    }

    // The panel: a held chord played top-down (the voice monitor sorts it), per-key pressure on two keys, one key
    // released (its column shows "release"); then the help panel and the modulation matrix.
    {
        Player g;
        setParam (g.proc, mug::id::chorus, 1);
        setParam (g.proc, mug::id::dlyMix, 0.25f);
        for (int n : { 64, 60, 55, 48 }) g.at (0.0, Msg::on (1, n, 100));
        g.at (0.06, Msg::keyPressure (1, 48, 110));
        g.at (0.06, Msg::keyPressure (1, 60, 55));
        g.at (0.28, Msg::off (1, 64));
        g.runUntil (0.32);
        MugEditorMS editor (g.proc);
        bool good = savePng (editor, outDir / "mug_gui.png");
        {
            // 1.4.13: the header's waveform display shows the chord that just played, filling its screen.
            editor.tick();
            const int pts = editor.waveDisplayPoints();
            const float tall = editor.waveDisplayHeight();
            const bool waveOk = pts >= 300 && tall > 0.6f && tall <= 1.0f;
            std::printf ("waveform display: %d points, %.0f%% of its height: %s\n", pts, tall * 100, waveOk ? "ok" : "FAILED");
            good &= waveOk;
        }
        {
            // Cost (1.4.3): the 30 Hz timer must not build vector shapes while nothing changes; a moved knob builds
            // only its own arcs (none, one or two).
            editor.tick();
            const int b0 = MugEditorMS::shapeBuildCount();
            for (int i = 0; i < 60; ++i) editor.tick();
            const int idle = MugEditorMS::shapeBuildCount() - b0;
            setParam (g.proc, mug::id::cutoff, 1500.0f);   // CUTOFF carries pressure dots in this picture
            editor.tick();
            const int moved = MugEditorMS::shapeBuildCount() - b0 - idle;
            for (int i = 0; i < 30; ++i) editor.tick();
            const int after = MugEditorMS::shapeBuildCount() - b0 - idle - moved;
            std::printf ("vector shapes built: %d in 60 idle ticks, %d after moving CUTOFF, %d in 30 ticks after: %s\n",
                         idle, moved, after, idle == 0 && after == 0 && moved <= 4 ? "ok" : "FAILED");
            good &= idle == 0 && after == 0 && moved <= 4;
            setParam (g.proc, mug::id::cutoff, 800.0f);
            editor.tick();
        }
        editor.showHelp (true);
        good &= editor.isHelpShown() && savePng (editor, outDir / "mug_gui_help.png");
        editor.showHelp (false);
        editor.showAbout (true);
        good &= editor.isAboutShown() && ! editor.isHelpShown() && savePng (editor, outDir / "mug_gui_about.png");
        editor.showAbout (false);
        good &= ! editor.isAboutShown();
        {   // 1.6.9: a real click on the title opens the About card; its two links (recorded here, no browser opens); the hand
            // cursor; and with the card open the space bar still goes to the music app, Esc closes the card.
            namespace gk = eacp::Graphics;
            std::vector<std::string> opened;
            editor.onLink ([&opened] (const std::string& url) { opened.push_back (url); });
            auto send = [&] (gk::MouseEventType type, float x, float y)
            {
                gk::MouseEvent e;
                e.pos = e.downPos = { x, y };
                e.type = type;
                editor.view().dispatchMouseEvent (e);
            };
            auto hand = [&] (std::array<float, 2> at)
            {
                send (gk::MouseEventType::Moved, at[0], at[1]);
                return editor.view().getMouseCursor().getShape() == gk::MouseCursor::PointingHand;
            };
            auto click = [&] (std::array<float, 2> at)
            {
                send (gk::MouseEventType::Moved, at[0], at[1]);
                send (gk::MouseEventType::Down, at[0], at[1]);
                send (gk::MouseEventType::Up, at[0], at[1]);
            };
            auto key = [&] (uint16_t code, const char* ch, bool down)
            {
                gk::KeyEvent e;
                e.keyCode = code; e.characters = ch; e.charactersIgnoringModifiers = ch;
                e.type = down ? gk::KeyEventType::Down : gk::KeyEventType::Up;
                return editor.view().dispatchKeyEvent (e);
            };
            const auto at = editor.aboutCentres();
            const bool titleHand = hand (at[0]);
            click (at[0]);
            const bool titleOpens = editor.isAboutShown();
            const bool handOnly = hand (at[1]) && hand (at[2]) && ! hand ({ 548, 330 });   // the last: plain text in the card
            click (at[1]);
            click (at[2]);
            const bool links = opened == std::vector<std::string> { "https://niryaniv.com/", "https://niryaniv.com/apps/" };
            const bool spaceKept = key (gk::KeyCode::Space, " ", true) | key (gk::KeyCode::Space, " ", false);
            const bool stillOpen = editor.isAboutShown();
            const bool escCloses = key (gk::KeyCode::Escape, "\x1b", true) && ! editor.isAboutShown();
            key (gk::KeyCode::Escape, "\x1b", false);
            click (at[0]);
            click ({ 200, 500 });   // beside the card
            const bool outsideCloses = ! editor.isAboutShown() && opened.size() == 2;
            const bool ok = titleHand && titleOpens && handOnly && links && ! spaceKept && stillOpen && escCloses && outsideCloses;
            std::printf ("credits: title opens %d, links %d, hand cursor %d %d, space passed on %d, Esc closes %d, a click outside closes %d: %s\n",
                         titleOpens, links, titleHand, handOnly, ! spaceKept, escCloses, outsideCloses, ok ? "ok" : "FAILED");
            good &= ok;
            editor.showAbout (false);
        }
        editor.showModMatrix (true);
        good &= editor.isModMatrixShown() && savePng (editor, outDir / "mug_gui_mod.png");
        {   // keys (1.4.10, 1.8.3): every key the panel does not use reaches the music app, down and up, also while one of
            // Mug's own windows is open (the space bar is its play / stop). Esc closes the window and stays here, its release
            // too; the dialog that types a name keeps what is typed. The host here only writes down what it is handed.
            namespace gk = eacp::Graphics;
            struct KeyHost final : MakeASound::EditorHost
            {
                std::string got;
                bool resizeEditor (MakeASound::EditorSize) override { return false; }
                bool drawsResizeHandle() const override { return false; }
                bool unhandledKey (const gk::KeyEvent& e) override
                {
                    got += (e.type == gk::KeyEventType::Down ? "d" : "u") + std::to_string (e.keyCode) + " ";
                    return true;
                }
            } host;
            using Dialog = mug::ms::MugEditorMS::Dialog;
            editor.setHost (&host);
            auto send = [&] (uint16_t code, const char* ch, bool down, bool command = false, bool repeat = false)
            {
                gk::KeyEvent e;
                e.keyCode = code; e.characters = ch; e.charactersIgnoringModifiers = ch;
                e.type = down ? gk::KeyEventType::Down : gk::KeyEventType::Up;
                e.modifiers.command = command; e.isRepeat = repeat;
                editor.view().dispatchKeyEvent (e);
            };
            auto press = [&] (uint16_t code, const char* ch, bool command = false)   // what the host got of it
            {
                host.got.clear();
                send (code, ch, true, command);
                send (code, ch, true, command, true);
                send (code, ch, false, command);
                return host.got;
            };
            auto all = [] (uint16_t code) { const auto c = std::to_string (code) + " "; return "d" + c + "d" + c + "u" + c; };
            const uint16_t space = gk::KeyCode::Space, escape = gk::KeyCode::Escape, comma = gk::KeyCode::Comma, tab = gk::KeyCode::Tab;
            std::string wrong;
            auto expect = [&] (const char* window, const char* what, bool ok) { if (! ok) wrong += std::string (" [") + window + ": " + what + "]"; };
            int windows = 0;
            auto passesOn = [&] (const char* window, const std::function<void()>& open, const std::function<bool()>& isOpen)
            {
                open();
                expect (window, "opens", isOpen());
                expect (window, "space", press (space, " ") == all (space));
                expect (window, "a letter", press (gk::KeyCode::A, "a") == all (gk::KeyCode::A));
                expect (window, "Tab", press (tab, "\t") == all (tab));
                expect (window, "Cmd-comma", press (comma, ",", true) == all (comma));
                expect (window, "still open", isOpen());
                expect (window, "Esc closes and stays", press (escape, "\x1b").empty() && ! isOpen());
                ++windows;
            };
            editor.showModMatrix (false);
            expect ("nothing open", "space", press (space, " ") == all (space));
            expect ("nothing open", "Esc", press (escape, "\x1b") == all (escape));
            passesOn ("help", [&] { editor.showHelp (true); }, [&] { return editor.isHelpShown(); });
            passesOn ("About", [&] { editor.showAbout (true); }, [&] { return editor.isAboutShown(); });
            passesOn ("matrix", [&] { editor.showModMatrix (true); }, [&] { return editor.isModMatrixShown(); });
            passesOn ("presets", [&] { editor.openPresetMenu(); }, [&] { return editor.isPresetMenuOpen(); });
            passesOn ("delete?", [&] { editor.askToDelete ("Any"); }, [&] { return editor.isDeleteAsked(); });

            // the name dialog types, and a question (here "Replace it?") takes Return and Esc; a held Return answers only once
            const auto keepFolder = mug::ms::UserPresetFiles::folderOverride();
            const auto scratch = fs::temp_directory_path() / "mugsynth-keys-test";
            fs::remove_all (scratch);
            fs::create_directories (scratch);
            mug::ms::UserPresetFiles::folderOverride() = scratch;
            std::ofstream (scratch / "q z.mugpreset") << "<MugUserPreset name=\"q z\"><MugSynth/></MugUserPreset>";
            editor.savePressed();
            expect ("name", "opens", editor.openDialog() == Dialog::name);
            press (gk::KeyCode::Delete, "\x7f");
            host.got.clear();
            send (gk::KeyCode::Q, "q", true); send (gk::KeyCode::Q, "q", false);
            send (space, " ", true); send (space, " ", false);
            send (gk::KeyCode::Z, "z", true); send (gk::KeyCode::Z, "z", false);
            expect ("name", "types", host.got.empty() && editor.dialogNameText() == "q z");
            expect ("name", "Cmd-comma", press (comma, ",", true) == all (comma));
            expect ("name", "Return asks", press (gk::KeyCode::Return, "\r").empty() && editor.openDialog() == Dialog::replace);
            passesOn ("replace?", [] {}, [&] { return editor.openDialog() == Dialog::replace; });
            mug::ms::UserPresetFiles::folderOverride() = keepFolder;
            fs::remove_all (scratch);
            editor.setHost (nullptr);
            std::printf ("keys: %d windows pass on the space bar and all they don't use, the name dialog types:%s %s\n",
                         windows, wrong.c_str(), wrong.empty() ? "ok" : "FAILED");
            good &= wrong.empty();
            editor.showModMatrix (true);
        }
        {   // 1.4.16: the matrix's OCTAVE button steps the pitch wheel's range 2 -> 12 -> 24 -> 2; from another range it starts at 2
            float seen[4];
            for (float& v : seen) { editor.clickBendOctave(); v = value (g.proc, mug::id::bendRange); }
            setParam (g.proc, mug::id::bendRange, 7);
            editor.clickBendOctave();
            const float fromOther = value (g.proc, mug::id::bendRange);
            setParam (g.proc, mug::id::bendRange, 2);
            setParam (g.proc, mug::id::bendMode, 3);   // 1.6.0: ARP names the chord
            editor.tick();
            good &= savePng (editor, outDir / "mug_gui_arp.png");
            setParam (g.proc, mug::id::bendMode, 0);
            editor.tick();
            const bool octOk = seen[0] == 12 && seen[1] == 24 && seen[2] == 2 && seen[3] == 12 && fromOther == 2;
            std::printf ("OCTAVE button: range 2 -> %.0f -> %.0f -> %.0f -> %.0f, from 7 -> %.0f: %s\n",
                         seen[0], seen[1], seen[2], seen[3], fromOther, octOk ? "ok" : "FAILED");
            good &= octOk;
            editor.tick();
        }
        {   // 1.5.0: the panel's metal picture is built in, decodes, and is 2 pixels a point
            const int mw = editor.panelMetalWidth(), mh = editor.panelMetalHeight();
            const bool metalOk = mw == 2 * 1096 && mh == 2 * 628;
            std::printf ("panel metal: %d x %d: %s\n", mw, mh, metalOk ? "ok" : "FAILED");
            good &= metalOk;
        }
        {   // 1.4.17: the wheel's MODE switch: equal segments, each label with at least 10 px either side
            const float margin = editor.bendModeMargin();
            const bool marginOk = margin >= 10.0f;
            std::printf ("MODE switch: narrowest label margin %.1f px (at least 10): %s\n", margin, marginOk ? "ok" : "FAILED");
            good &= marginOk;
        }
        std::printf ("editor 1096 x 628 -> %s (+ help, matrix): %s\n", mug::ms::UserPresetFiles::utf8 (outDir / "mug_gui.png").c_str(), good ? "ok" : "FAILED");
        ok &= good;
    }

    // Getting Started guide screenshots (<out>/guide/main.png, help.png, mod.png), used by Tools/make_guide.sh, and
    // the GitHub release screenshot (<out>/release/screenshot.png, 1096 x 628; screenshot@2x.png for the websites). A pad preset with a chord held: notes
    // played top-down, pressure on two keys, the top note released, wheels and ribbon moved, so every display shows
    // something. Demo content only.
    {
        Player g;
        g.proc.setCurrentProgram (mug::presetIndex ("Twin Horizons"));
        for (int n : { 67, 60, 55, 48 }) g.at (0.0, Msg::on (1, n, 100));
        g.at (0.6, Msg::keyPressure (1, 48, 100));
        g.at (0.6, Msg::keyPressure (1, 60, 55));
        g.at (1.3, Msg::off (1, 67));
        g.at (1.2, Msg::bend (1, 8192 + 3000));     // 0.15.0: the wheels
        g.at (1.2, Msg::cc (1, 1, 70));             // mod wheel: arc on LFO 1 > PITCH
        g.at (1.2, Msg::cc (1, 9, 92));             // 0.33.1: the ribbon a little right (PLAYING)
        g.runUntil (1.45);

        const auto guideDir = outDir / "guide", releaseDir = outDir / "release";
        fs::create_directories (guideDir, ec);
        fs::create_directories (releaseDir, ec);
        MugEditorMS editor (g.proc);
        bool good = savePng (editor, guideDir / "main.png");
        editor.tick();
        const auto release = editor.snapshotPNG (1.0f);
        const auto [w, h] = pngSize (release);
        good &= w == 1096 && h == 628 && writeBytes (releaseDir / "screenshot.png", release);
        // (2026-12-20, the Apps Websites session with the owner's OK) the same picture drawn at 2x for the websites' galleries
        // (Retina, full screen); screenshot.png stays 1x, as the release page and its scripts expect
        const auto release2x = editor.snapshotPNG (2.0f);
        const auto [w2, h2] = pngSize (release2x);
        good &= w2 == 2192 && h2 == 1256 && writeBytes (releaseDir / "screenshot@2x.png", release2x);
        editor.showHelp (true);
        good &= savePng (editor, guideDir / "help.png");
        editor.showHelp (false);
        editor.showModMatrix (true);
        good &= savePng (editor, guideDir / "mod.png");
        editor.showModMatrix (false);
        editor.setBrowserAxis (1);   // 1.4.14: the preset browser, grouped by CHARACTER
        good &= editor.isPresetMenuOpen() && savePng (editor, guideDir / "presets.png");
        editor.setBrowserAxis (0);
        editor.closePresetMenu();
        std::printf ("guide screenshots -> %s; release screenshot %d x %d: %s\n", mug::ms::UserPresetFiles::utf8 (guideDir).c_str(), w, h, good ? "ok" : "FAILED");
        ok &= good;
    }

    // Pressure indicators (0.16.0): Super Android (pressure -> filter, loudness, vibrato, pitch, L/R spread) with poly
    // pressure on two keys of a held chord; saved as mug_gui_pressure.png.
    {
        Player g;
        g.proc.setCurrentProgram (mug::presetIndex ("Super Android"));
        for (int n : { 67, 60, 55, 48 }) g.at (0.0, Msg::on (1, n, 100));
        g.at (0.6, Msg::keyPressure (1, 48, 110));
        g.at (0.6, Msg::keyPressure (1, 60, 50));
        g.runUntil (1.2);
        MugEditorMS editor (g.proc);
        ok &= savePng (editor, outDir / "mug_gui_pressure.png");
    }
    return ok;
}
} // namespace
