#include "WriteSheet.h"
#include "../Presets/Presets.h"
#include "../Text.h"
#include "../AppFolders.h"
#include <eacp/Core/App/App.h>
#include <algorithm>
#include <cstdlib>

namespace sc::gui
{
namespace fs = std::filesystem;

WriteSheet::WriteSheet (const fs::path& src, const Analysis& edited, HeldChoice held, const std::string& presetName,
                        bool longTakeWarnings, const std::string& m)
    : warnTakes (longTakeWarnings), source (src), analysis (edited), mode (m)
{
    presetEditor.setText (presetName);
    presetEditor.setPlaceholder ("no preset");
    presetEditor.onChange = [this] (const std::string&) { update(); };
    presetEditor.onSubmit = [this] (const std::string&) { if (writeButton.active() && onWrite) onWrite (choice()); };
    presetEditor.onEscape = [this] { if (onCancel) onCancel(); };
    add (presetEditor);
    presetEditor.show (platform().writeMakesPresets);   // the web: Write makes files, no preset (the owner)
    changeButton.onClick = [this] { chooseLocation(); };
    add (changeButton);
    changeButton.show (platform().canChooseFolders);   // 2.10.0: the web has no folders to choose
    for (auto* t : { &newFolder, &ownFolder, &zoneFile })
    {
        t->textColour = look::text;
        t->textSize = 13.0f;
        add (*t);
    }
    newFolder.onToggle = [this] (bool) { pickOwn (false); };
    ownFolder.onToggle = [this] (bool) { pickOwn (true); };
    newFolder.setOn (true);
    own = ownSampleCutFolder (source);
    heldBox.setItems ({ { 1, "vibrato where a note has one, else long plain" }, { 2, "long plain where a note has one, else vibrato" } });
    heldBox.select (held == HeldChoice::longPlainOnly ? 2 : 1);
    heldBox.setHandlesMouseEvents (true);
    heldBox.onPick = [this] (int id)
    {
        heldBox.select (id);
        update();
        if (onHeldChanged)
            onHeldChanged (choice().held);
    };
    add (heldBox);
    zoneFile.setOn (true);
    zoneFile.onToggle = [this] (bool) { update(); };
    writeButton.onClick = [this] { if (onWrite) onWrite (choice()); };
    cancelButton.onClick = [this] { if (onCancel) onCancel(); };
    add (writeButton);
    add (cancelButton);
    setLocation (downloadsFolder());
}

void WriteSheet::pickOwn (bool inOwn)
{
    ownFolder.setOn (inOwn && ! own.empty());
    newFolder.setOn (! ownFolder.on);
    update();
}

void WriteSheet::setLocation (const fs::path& parent)
{
    location = parent;
    // 0.55.0: a recording (in its own "Chop <Mode> Notes N", or an older "Chop N") gets a new "Chop <Mode> Notes N";
    // any other file "<its name> Notes"
    const bool recording = ! own.empty() && (isSampleCutFolder (own) || isRecordingFolder (own));
    next = recording ? nextRecordingFolder (parent, mode) : nextNotesFolder (parent, source);
    std::string ownMode;
    renameTo = ! own.empty() && isRecordingFolder (own, &ownMode) && ownMode != mode && cutFilesIn (own, source).empty()
                   ? nextRecordingFolder (own.parent_path(), mode) : fs::path();
    std::string shown = parent.string();
#if ! defined (_WIN32)
    if (const auto home = folders::homeFolder().string(); ! home.empty() && text::startsWith (shown, home))
        shown = "~" + shown.substr (home.size());
#endif
    locationText = ! platform().writeLocationText.empty() ? platform().writeLocationText : "New folders go in: " + shown;
    intro = ! own.empty() ? "The recording has its own folder:" : "Into a new folder, with a copy of the recording:";
    newFolder.label = "New folder \"" + text::name (next) + "\"" + (! own.empty() ? " (a copy of the recording in it)" : "");
    const int earlier = ! own.empty() ? (int) cutFilesIn (own, source).size() : 0;
    ownFolder.label = "Beside it, in \"" + text::name (own) + "\""
                      + (! renameTo.empty() ? " (renamed \"" + text::name (renameTo) + "\")" : std::string())
                      + (earlier > 0 ? " (the " + std::to_string (earlier) + " files of an earlier Write go to the Trash)" : std::string());
    ownFolder.show (! own.empty());
    pickOwn (! own.empty());
    resized();
    update();
    repaint();
}

void WriteSheet::chooseLocation()
{
    if (const auto chosen = eacp::Apps::chooseDirectory(); chosen && fs::is_directory (*chosen))
        setLocation (*chosen);
}

WriteChoice WriteSheet::choice() const
{
    WriteChoice c;
    const bool inOwn = ! own.empty() && ownFolder.on;
    c.folder = inOwn ? own : next;
    c.replace = inOwn && ! cutFilesIn (own, source).empty();
    c.held = heldBox.selectedId == 2 ? HeldChoice::longPlainOnly : HeldChoice::vibratoElseLongPlain;
    c.zoneFile = zoneFile.on;
    c.presetName = platform().writeMakesPresets ? text::trim (presetEditor.text()) : std::string();
    c.mode = mode;
    c.renameTo = inOwn ? renameTo : fs::path();
    return c;
}

void WriteSheet::update()
{
    // 0.36.0: a preset is its zone file: with a preset name the zone file is written (ticked, locked)
    const bool preset = platform().writeMakesPresets && ! text::trim (presetEditor.text()).empty();
    if (preset)
        zoneFile.setOn (true);
    zoneFile.setActive (! preset);
    const auto c = choice();
    int write = 0, left = 0;
    for (const auto& n : analysis.notes)
        (n.excluded || n.root < 0 ? left : write) += 1;
    const auto tags = zoneTags (analysis, c.held);
    const int zones = (int) std::count_if (tags.begin(), tags.end(), [] (int t) { return t >= 0; });
    const int held = (int) std::count (tags.begin(), tags.end(), 1);
    const auto names = writeNamesFor (! c.renameTo.empty() ? c.renameTo : c.folder, source, c.mode);   // 0.55.0
    zoneFile.label = "Write the zone file for Jung (" + names.top + " Multi.wav + .json)";
    whatText = std::to_string (write) + " note WAVs (\"" + names.notes + " E1 long 1.wav\"...), in the recording's format\n";
    if (c.zoneFile)
        whatText += "the zone file for Jung: every take, " + std::to_string (zones) + " zones (" + std::to_string (held) + " held), each with its kind\n";
    whatText += std::string ("(the note WAVs and notes.json in \"") + cutNotesFolderName + "\"), the recording and log.txt\n"
              + std::to_string (left) + " note" + (left == 1 ? "" : "s") + " left out (listed in the log)";
    warningsText.clear();
    for (const auto& line : warnTakes ? warnings (analysis) : std::vector<std::string> {})
        warningsText += line + "\n";
    if (! warningsText.empty())
        warningsText = "Warnings:\n" + warningsText;
    writeButton.setActive (write > 0);
    presetNote = c.presetName.empty() ? "No preset is made."
                 : presets::load (c.presetName).factory ? "Yours, in place of the factory one (which stays)."
                 : presets::exists (c.presetName) ? "Updates that preset (the old one to the Trash)."
                                                  : "A new preset (in NY/Chop/Presets).";
    zoneFile.repaint();
    repaint();
}

bool WriteSheet::key (const KeyEvent& k)
{
    if (k.keyCode == KeyCode::Return)
    {
        if (writeButton.active() && onWrite)
            onWrite (choice());
        return true;
    }
    if (k.keyCode == KeyCode::Escape)
    {
        if (onCancel)
            onCancel();
        return true;
    }
    return false;
}

void WriteSheet::draw (Canvas& g)
{
    const auto r = area();
    g.colour (look::panel);
    g.fillRound (r, 10.0f);
    g.colour (look::panelLine);
    g.outlineRound (r.inset (0.5f), 10.0f, 1.0f);
    g.colour (look::text);
    g.text ("Write " + text::name (source), r.inset (18, 14).top (26), Type::strong (17.0f));
    g.text ("Where", whereBox, Type::strong (13.0f));
    g.text (intro, introBox, Type::plain (13.0f));
    g.text ("Held notes in the zone file:", heldLabelBox, Type::plain (13.0f));
    if (platform().writeMakesPresets)
        g.text ("Preset name:", presetLabelBox, Type::plain (13.0f));
    g.wrapped (whatText, whatBox, Type::plain (13.0f));
    g.colour (look::dimText);
    g.text (locationText, locationBox, Type::plain (13.0f), Align::left, 0.8f);
    if (platform().writeMakesPresets)
        g.text (presetNote, presetNoteBox, Type::plain (11.5f));
    g.colour (look::warn);
    g.wrapped (warningsText, warningsBox, Type::plain (13.0f));
}

void WriteSheet::resized()
{
    auto r = area().inset (18, 14);
    r.cutTop (26);
    r.cutTop (6);
    whereBox = r.cutTop (20);
    auto loc = r.cutTop (26);
    changeButton.place (loc.cutRight (90).inset (0, 1));
    locationBox = loc;
    introBox = r.cutTop (22);
    if (ownFolder.isVisible())
        ownFolder.place (r.cutTop (24));
    newFolder.place (r.cutTop (24));
    r.cutTop (10);
    auto heldRow = r.cutTop (26);
    heldLabelBox = heldRow.cutLeft (180);
    heldBox.place (heldRow);
    r.cutTop (4);
    zoneFile.place (r.cutTop (24));
    r.cutTop (8);
    auto presetRow = r.cutTop (26);
    presetLabelBox = presetRow.cutLeft (100);
    presetEditor.place (presetRow.cutLeft (220));
    presetRow.cutLeft (10);
    presetNoteBox = presetRow;
    r.cutTop (8);
    auto buttons = r.cutBottom (30);
    writeButton.place (buttons.cutRight (100));
    buttons.cutRight (10);
    cancelButton.place (buttons.cutRight (100));
    r.cutBottom (8);
    whatBox = r.cutTop (78);
    warningsBox = r;
}
} // namespace sc::gui
