// JungShot (1.1.0, the makeasound plan's step 4): draws Jung's eacp window with no host, into PNG pictures, to look at
// and to compare with the JUCE window's. Never shipped.
//
//   JungShot <output folder> [preset index]
//
// Writes main.png (voice 1), voice8.png, bass.png, groove_editor.png, dialog.png at the window's normal size
// (1120 x 637 points, 2x = 2240 x 1274 pixels). The output folder must not be inside Google Drive.

#include "../Source/Window/JungWindow.h"
#include "../Source/Window/Kit/Snapshot.h"
#include "../Source/BuildPaths.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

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
    w.getDialogs().askText ("Save kit", "A name for the 8 voices as they are now:", "My Kit", "Save", {});
    shot ("dialog.png");
    return failed == 0 ? 0 : 1;
}
