// JungShot (1.1.0, the makeasound plan's step 4): draws Jung's eacp window with no host, into PNG pictures, to look at
// and to compare with the JUCE window's. Never shipped.
//
//   JungShot <output folder> [preset index]
//
// With --mattes (Skin/make_skin.sh): every layout on plain black and on plain white instead, for baking the metal.
//
// Writes main.png (voice 1), voice8.png, bass.png, groove_editor.png, dialog.png at the window's normal size
// (1120 x 637 points, 2x = 2240 x 1274 pixels). The output folder must not be inside Google Drive.

#include "../Source/Window/JungWindow.h"
#include "../Source/Window/BassWindow.h"
#include "../Source/Window/Skin.h"
#include "../Source/Window/Kit/Snapshot.h"
#include "../Source/BuildPaths.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

using namespace jung;

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: JungShot <output folder> [preset index]\n");
        return 2;
    }
    const std::filesystem::path out = argv[1];
    if (buildpaths::inCloudDrive (out))
    {
        std::fprintf (stderr, "refused: %s is inside Google Drive\n", jung::platform::utf8 (out).c_str());
        return 2;
    }
    std::filesystem::create_directories (out);

    ParamStore params;
    JungEngine engine (params);
    engine.prepare (48000.0, 512);
    engine.applyPreset (argc > 2 ? std::atoi (argv[2]) : 0);

    window::Edits edits;
    kit::setDesignScale (window::JungWindow::shownScale);
    window::JungWindow w (engine, edits);
    w.setBounds (kit::Box { 0, 0, window::JungWindow::width, window::JungWindow::height });
    w.refreshNow();

    int failed = 0;
    auto shot = [&] (const char* name)
    {
        w.refreshNow();
        if (! kit::snapshot (w, out / name, 2.0f)) { std::fprintf (stderr, "could not draw %s\n", name); ++failed; }
        else std::printf ("%s\n", jung::platform::utf8 (out / name).c_str());
    };
    // JungBass (1.11.0): its own engine and window
    ParamStore bassParams;
    JungEngine bassEngine (bassParams, true);
    bassEngine.prepare (48000.0, 512);
    bassEngine.selectProgram (argc > 2 ? std::atoi (argv[2]) : 0);
    window::BassWindow bw (bassEngine, edits);
    bw.setBounds (kit::Box { 0, 0, window::BassWindow::width, window::BassWindow::height });
    auto bassShot = [&] (const std::string& name)
    {
        bw.refreshNow();
        if (! kit::snapshot (bw, out / name, 2.0f)) { std::fprintf (stderr, "could not draw %s\n", name.c_str()); ++failed; }
        else std::printf ("%s\n", jung::platform::utf8 (out / name).c_str());
    };
    if (argc > 3 && std::string (argv[3]) == "--mattes")
    {
        // Every state whose letters and knobs the metal must stay calm under.
        for (const bool white : { false, true })
        {
            window::skin::matte = white ? window::colours::white : window::colours::black;
            const std::string tail = white ? "-white.png" : "-black.png";
            for (const bool second : { false, true })
            {
                const std::string n = second ? "2" : "1";
                for (int v = 0; v < numVoices; ++v)   // first every voice a sample, then a synth, on its own output
                    params.setReal (voiceParamKey (v, id::mode), second ? 0.0f : 1.0f);
                params.setReal (id::bass::mode, second ? 0.0f : 1.0f);
                params.setReal (id::outputMode, second ? 1.0f : 0.0f);
                w.selectVoice (0);
                shot (("drums" + n + tail).c_str());
                w.selectVoice (numVoices);
                shot (("bass" + n + tail).c_str());
                w.showGrooveEditor (true);
                shot (("groove" + n + tail).c_str());
                w.showGrooveEditor (false);
                bassParams.setReal (id::bass::mode, second ? 0.0f : 1.0f);
                bassShot ("jungbass" + n + tail);
            }
        }
        return failed == 0 ? 0 : 1;
    }
    w.selectVoice (0);
    shot ("main.png");
    w.selectVoice (7);
    shot ("voice8.png");
    w.selectVoice (numVoices);
    shot ("bass.png");
    w.selectVoice (0);
    w.showGrooveEditor (true);
    shot ("groove_editor.png");
    w.showGrooveEditor (false);
    params.setReal (id::playMode, 1.0f);   // 1.11.0
    engine.updateNoteMap();
    shot ("notes.png");
    params.setReal (id::playMode, 0.0f);
    w.selectVoice (0);
    w.getDialogs().askText ("Save kit", "A name for the 8 voices as they are now:", "My Kit", "Save", {});
    shot ("dialog.png");
    bassShot ("jungbass.png");
    bw.getSampleViewer().open (SampleManager::bassSlot);
    bassShot ("jungbass_zones.png");
    bw.getSampleViewer().close();
    bw.getImportPanel().open();
    bassShot ("jungbass_import.png");
    bw.getImportPanel().setVisible (false);
    bw.getAboutCard().show();
    bassShot ("jungbass_about.png");
    bw.getAboutCard().hide();
    bassParams.setReal (id::bass::mode, 0.0f);
    bassShot ("jungbass_synth.png");
    return failed == 0 ? 0 : 1;
}
