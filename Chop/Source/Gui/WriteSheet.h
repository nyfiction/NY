// The Write sheet (M5; 1.3.0 on eacp, shown inside the window): what will be written and where, before anything is.
//
//   Where:     0.23.0: a recording saved by the Record panel lives in its own folder: the cut files go beside it
//              (the default; any from an earlier Write there go to the Trash first). Or a new folder in Downloads
//              (Change... picks another place) with a copy of the recording. 0.55.0: a recording's folder is "Chop
//              <Mode> Notes N" (renamed at its first Write if the mode changed since it was saved); another file's is
//              "<its name> Notes" (writeNamesFor in Writer.h).
//   Held:      which long takes the zone file holds as held notes (the same choice as the window's menu)
//   Zone file: write "<base> Multi.wav" + ".json" or not
//   Preset:    0.35.0: the name of the preset this Write makes (the current preset's name when one is in use: Write
//              updates it); empty = no preset
//   What:      the counts (note WAVs, zones / held, left out) and the warnings, updated as the choices change
//
// It only collects the choices; the window writes (onWrite).

#pragma once

#include "Widgets.h"
#include "../Export/Writer.h"
#include <filesystem>
#include <functional>

namespace sc
{
struct WriteChoice
{
    std::filesystem::path folder;
    bool replace = false;   // the recording's own folder: its earlier cut files to the Trash first
    HeldChoice held = HeldChoice::vibratoElseLongPlain;
    bool zoneFile = true;
    std::string presetName;   // 0.35.0: the preset to make ("" none)
    std::string mode;         // 0.55.0: the instrument written in ("Bass")
    std::filesystem::path renameTo;   // 0.55.0: the recording's own folder renamed to this first
};
}

namespace sc::gui
{
class WriteSheet final : public Widget
{
public:
    WriteSheet (const std::filesystem::path& source, const Analysis& edited, HeldChoice held, const std::string& presetName = {},
                bool longTakeWarnings = true, const std::string& mode = "General");

    std::function<void (const WriteChoice&)> onWrite;
    std::function<void (HeldChoice)> onHeldChanged;
    std::function<void()> onCancel;

    void draw (Canvas&) override;
    void resized() override;
    bool key (const KeyEvent&);   // Return writes, Escape cancels

    static constexpr int width = 600, height = 510;
    WriteChoice choice() const;   // what Write would do now (the snapshot's --write uses the defaults)

private:
    void update();
    void setLocation (const std::filesystem::path& parent);
    void chooseLocation();
    void pickOwn (bool own);

    bool warnTakes = true;
    const std::filesystem::path source;
    const Analysis& analysis;
    std::filesystem::path location, own, next, renameTo;
    const std::string mode;
    std::string intro, locationText, whatText, warningsText, presetNote;
    Box introBox, whereBox, locationBox, whatBox, warningsBox, heldLabelBox, presetLabelBox, presetNoteBox;
    Button changeButton { "Change..." }, writeButton { "Write" }, cancelButton { "Cancel" };
    TickBox newFolder, ownFolder, zoneFile;
    ChoiceBox heldBox;
    TextField presetEditor;
};
} // namespace sc::gui
