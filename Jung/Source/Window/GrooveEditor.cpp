#include "GrooveEditor.h"
#include "Dialogs.h"
#include "../Engine/ZoneKinds.h"
#include "../Seq/GrooveParser.h"
#include "../Text.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace jung::window
{
namespace
{
    constexpr float pad = 10, rowH = 30, labelW = 120;
    const char* voiceNames[] { "1 kick", "2 snare", "3 closed hat", "4 open hat", "5 ghost", "6 tom", "7 ride", "8 break" };

    float velocityOf (char c)
    {
        return c == 'X' ? 1.0f : c == 'x' ? 0.8f : c == 'o' ? 0.6f : c == 'g' ? 0.35f : 0.0f;
    }

    // The next character of GrooveModel::cellCycle after c (the first if c isn't in it).
    char nextInCycle (char c)
    {
        const std::string order (GrooveModel::cellCycle);
        const auto at = order.find (c);
        return order[at == std::string::npos ? 0 : (at + 1) % order.size()];
    }

    std::string trimmed (const std::string& s)
    {
        const auto first = s.find_first_not_of (" \t\r\n");
        if (first == std::string::npos)
            return {};
        return s.substr (first, s.find_last_not_of (" \t\r\n") - first + 1);
    }

    std::string meterText (int num, int den) { return std::to_string (num) + "/" + std::to_string (den); }

    // fn only while the watched editor still exists
    template <typename Fn>
    auto whileAlive (const kit::Watch& w, Fn fn)
    {
        return [token = w.handle(), fn] (auto&&... args)
        {
            if (const auto t = token.lock(); t != nullptr && *t)
                fn (std::forward<decltype (args)> (args)...);
        };
    }
}

GrooveEditor::GrooveEditor (Context& c) : context (c)
{
    for (auto* l : { &grooveCaption, &patternCaption, &barsCaption, &layerCaption, &pressureCaption, &meterCaption, &meterInfo })
        addAndMakeVisible (*l);
    help.setText ("Click: add or remove a hit.  Shift-click: cycle X / x / o / g.  Drag: paint.  Right-click: velocity, slice.  "
                  "Bass row: click adds a note, drag sets its length, right-click: note, octave, slide.  "
                  "Edits play at once and stay in the song.");
    addAndMakeVisible (help);

    // The pattern's bass scale and register (0.29.0).
    addAndMakeVisible (bassCaption);
    {
        const auto scales = GrooveModel::scaleNames();
        for (size_t i = 0; i < scales.size(); ++i)
            bassScaleBox.addItem (scales[i], (int) i + 1);
    }
    bassScaleBox.setTooltip ("The bass line's scale when the bass keys give no third (one key, or root and fifth)");
    bassScaleBox.onChange = [this] { if (bassScaleBox.getSelectedId() > 0) setBassScale (bassScaleBox.getSelectedId() - 1); };
    for (int n = 20; n <= 48; ++n)
        bassLowBox.addItem ("from " + text::noteName (n, 3), n);
    bassLowBox.setTooltip ("The bass line's register: its root is this note or up to 11 semitones above");
    bassLowBox.onChange = [this] { if (bassLowBox.getSelectedId() > 0) setBassLow (bassLowBox.getSelectedId()); };
    addAndMakeVisible (bassScaleBox);
    addAndMakeVisible (bassLowBox);

    for (auto* t : { &grooveName, &patternName })
    {
        t->setFont (font (14.0f));
        addAndMakeVisible (*t);
    }
    grooveName.onReturnKey = grooveName.onFocusLost = [this]
    {
        const auto name = trimmed (grooveName.getText());
        if (! name.empty() && name != model.name)
        {
            pushUndo();
            model.name = name;
            apply (-2);
        }
    };
    patternName.onReturnKey = patternName.onFocusLost = [this]
    {
        auto& grid = model.patterns[(size_t) pattern];
        const auto name = trimmed (patternName.getText());
        if (name != grid.name)
        {
            pushUndo();
            grid.name = name;
            apply (-2);
        }
    };

    for (int i = 0; i < numPatterns; ++i)
    {
        auto& b = patternButtons[(size_t) i];
        b.setButtonText (std::to_string (i + 1));
        styleButton (b);
        b.setClickingTogglesState (false);
        b.onClick = [this, i] { selectPattern (i); };
        addAndMakeVisible (b);
    }

    for (size_t i = 0; i < meterTabs.size(); ++i)
    {
        auto& b = meterButtons[i];
        b.setButtonText (meterText (meterTabs[i].first, meterTabs[i].second));
        styleButton (b);
        b.onClick = [this, i] { selectMeter (meterTabs[i].first, meterTabs[i].second); };
        addAndMakeVisible (b);
    }

    for (int bars : { 1, 2, 4, 8, 16 })
        barsBox.addItem (std::to_string (bars), bars);
    barsBox.onChange = [this] { setBars (barsBox.getSelectedId()); };
    {
        int id = 1;
        for (const char* name : { "Base", "+  (mod wheel)", "++  (more mod wheel)" })
            layerBox.addItem (name, id++);
    }
    layerBox.onChange = [this] { if (layerBox.getSelectedId() > 0) setLayer (layerBox.getSelectedId() - 1); };
    addAndMakeVisible (barsBox);
    addAndMakeVisible (layerBox);
    {
        int id = 1;
        for (const char* name : { "Busier / triplets", "Busier / quintuplets", "Rolls / triplets", "Rolls / quintuplets",
                                   "Double-time / triplets", "Double-time / quintuplets" })
            pressureBox.addItem (name, id++);
    }
    pressureBox.setTooltip ("Style: what the top of the mod wheel adds to this pattern (busier = only the + / ++ layers, "
                            "rolls and stutters, or double-time). Tuplet: what aftertouch's polyrhythm uses.");
    pressureBox.onChange = [this] { if (pressureBox.getSelectedId() > 0) setPressureStyle (pressureBox.getSelectedId() - 1); };
    addAndMakeVisible (pressureBox);

    undoButton.onClick = [this] { undo(); };
    redoButton.onClick = [this] { redo(); };
    copyButton.onClick = [this] { copyPattern(); };
    pasteButton.onClick = [this] { pastePattern(); };
    clearButton.onClick = [this] { clearPattern(); };
    revertButton.onClick = [this] { revert(); };
    revertButton.setTooltip ("Go back to the Groove as its file has it (factory or user)");
    saveButton.onClick = [this]
    {
        std::string error;
        if (! saveAsUserGroove (error) && context.dialogs != nullptr)
            context.dialogs->message ("Jung", "Could not save: " + error, true);
    };
    saveButton.setTooltip ("Save this Groove (under its name) to your user Grooves, for any song");
    deleteButton.onClick = [this] { askToDelete(); };
    prevPage.onClick = [this] { page = std::max (0, page - 1); updateControls(); repaint(); };
    nextPage.onClick = [this]
    {
        const int pages = (model.patterns[(size_t) pattern].bars + 1) / 2;
        page = std::min (pages - 1, page + 1);
        updateControls();
        repaint();
    };
    for (auto* b : { &undoButton, &redoButton, &copyButton, &pasteButton, &clearButton, &revertButton, &saveButton,
                     &deleteButton, &prevPage, &nextPage })
    {
        styleButton (*b);
        addAndMakeVisible (*b);
    }

    reloadFromProcessor();
}

void GrooveEditor::askToDelete()
{
    if (context.dialogs == nullptr)
        return;
    const auto groove = model.id;
    context.dialogs->ask ("Delete user Groove",
                          "Move \"" + model.name + "\" to the Trash? Songs that use it keep their own copy.",
                          { { "Move to Trash", 1 }, { "Cancel", 0 } },
                          whileAlive (alive, [this, groove] (int result)
                          {
                              if (result != 1 || ! deleteUserGroove (groove))   // to the Trash (recoverable)
                                  return;
                              auto& e = context.engine;
                              ++e.userGrooveRevision;
                              e.selectFactoryGroove (factoryGrooves().front().id);
                              e.clearAllVariations();
                              reloadFromProcessor();
                          }));
}

void GrooveEditor::reloadFromProcessor()
{
    loadedJson = context.engine.getGrooves().getJson();
    loadModel (loadedJson);
    undoStack.clear();
    redoStack.clear();
    pattern = std::clamp (pattern, 0, numPatterns - 1);
    page = 0;
    updateControls();
    repaint();
}

void GrooveEditor::loadModel (const std::string& json)
{
    const int num = model.numerator, den = model.denominator;
    std::string error;
    if (auto m = GrooveModel::fromJson (json, error))
    {
        model = *m;
        if (const int set = model.findMeter (num, den); set >= 0)
            model.selectMeter (set);
    }
}

void GrooveEditor::selectMeter (int num, int den)
{
    int set = model.findMeter (num, den);
    if (set < 0)
    {
        pushUndo();
        set = model.addMeter (num, den);
        model.selectMeter (set);
        apply (-2);   // made from the main set as it plays in that meter: nothing to clear
    }
    model.selectMeter (set);
    page = 0;
    updateControls();
    repaint();
}

void GrooveEditor::updateControls()
{
    const auto& grid = model.patterns[(size_t) pattern];
    const auto main = model.snapshot (0);
    for (size_t i = 0; i < meterTabs.size(); ++i)
    {
        auto& b = meterButtons[i];
        const bool exists = model.findMeter (meterTabs[i].first, meterTabs[i].second) >= 0;
        b.setToggleState (model.numerator == meterTabs[i].first && model.denominator == meterTabs[i].second);
        b.setColours (colours::control, colours::accent, exists ? colours::text : colours::dimText, colours::black);
        b.setTooltip (exists ? "Edit the patterns written for " + meterText (meterTabs[i].first, meterTabs[i].second)
                             : "This Groove has no " + meterText (meterTabs[i].first, meterTabs[i].second) + " version yet: it plays the "
                                   + meterText (main.numerator, main.denominator)
                                   + " patterns fitted to the bar. Click to make one from them and edit it.");
    }
    {
        const int host = context.engine.hostMeter.load();
        const int hn = host / 100, hd = host % 100;
        meterInfo.setText ("Logic: " + meterText (hn, hd)
                           + (model.findMeter (hn, hd) >= 0 ? std::string()
                                                            : "  (no version: plays " + meterText (main.numerator, main.denominator)
                                                                  + " fitted)"));
    }
    bassScaleBox.setSelectedId (grid.bassScale + 1);
    bassLowBox.setSelectedId (std::clamp (grid.bassLow, 20, 48));
    if (! grooveName.hasFocus())
        grooveName.setText (model.name);
    if (! patternName.hasFocus())
        patternName.setText (grid.name);
    for (int i = 0; i < numPatterns; ++i)
        patternButtons[(size_t) i].setToggleState (i == pattern);
    barsBox.setSelectedId (grid.bars);
    layerBox.setSelectedId (layer + 1);
    pressureBox.setSelectedId (grid.pressure * 2 + grid.poly + 1);
    undoButton.setEnabled (! undoStack.empty());
    redoButton.setEnabled (! redoStack.empty());
    pasteButton.setEnabled (clipboard.has_value() && clipboardResolution == model.resolution);
    deleteButton.setEnabled (model.id.rfind ("user-", 0) == 0);
    const int pages = (grid.bars + 1) / 2;
    page = std::clamp (page, 0, std::max (0, pages - 1));
    prevPage.setEnabled (page > 0);
    nextPage.setEnabled (page < pages - 1);
}

void GrooveEditor::refresh()
{
    auto& e = context.engine;
    // Someone else changed the Groove (the Groove menu, a song load): follow it.
    if (e.getGrooves().getJson() != loadedJson)
        reloadFromProcessor();

    // Follow the meter Logic reports (0.25.0): when it changes, edit that meter's version (or the
    // main set if the Groove has none for it). A tab clicked by hand stays until Logic's changes.
    if (const int host = e.hostMeter.load(); host != followedHostMeter)
    {
        followedHostMeter = host;
        const int set = model.findMeter (host / 100, host % 100);
        model.selectMeter (set >= 0 ? set : 0);
        page = 0;
        updateControls();
        repaint();
    }

    const bool sameMeter = context.live.playingMeter == model.numerator * 100 + model.denominator;
    const float newPlayhead = sameMeter && context.live.playheadPattern == pattern ? context.live.playheadPosition : -1.0f;
    if (std::abs (newPlayhead - playhead) > 1.0e-4f)
    {
        playhead = newPlayhead;
        repaint();
    }
}

void GrooveEditor::selectPattern (int p)
{
    pattern = std::clamp (p, 0, numPatterns - 1);
    page = 0;
    updateControls();
    repaint();
}

void GrooveEditor::setLayer (int l)
{
    layer = std::clamp (l, 0, PatternGrid::numLayers - 1);
    updateControls();
    repaint();
}

void GrooveEditor::pushUndo()
{
    undoStack.push_back (model.toJson());
    if (undoStack.size() > 200)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void GrooveEditor::apply (int changedPattern)
{
    std::string error;
    const auto json = model.toJson();
    if (context.engine.applyGrooveEdit (json, changedPattern, error))
        loadedJson = context.engine.getGrooves().getJson();
    updateControls();
    repaint();
}

void GrooveEditor::setCellValue (int voice, int step, char c)
{
    if (model.cell (pattern, layer, voice, step) == c)
        return;
    pushUndo();
    model.setCell (pattern, layer, voice, step, c);
    apply (pattern);
    if (c != '.')
        context.engine.previewHit (voice, velocityOf (c));
}

// The bass row (0.29.0).
void GrooveEditor::previewBass (const GrooveModel::BassNote& n)
{
    BassStep step;
    step.degree = n.degree;
    step.octave = n.octave;
    step.accidental = n.accidental;
    Pattern p;
    p.bassScale = (Scale) model.patterns[(size_t) pattern].bassScale;
    p.bassLow = model.patterns[(size_t) pattern].bassLow;
    context.engine.previewBass (context.engine.bassNoteForPreview (step, p));
}

void GrooveEditor::setBassNote (const GrooveModel::BassNote& n)
{
    pushUndo();
    model.setBassNote (pattern, layer, n);
    apply (pattern);
}

void GrooveEditor::clickBass (int step, bool cycle)
{
    auto n = model.bassNoteAt (pattern, layer, step);
    if (n.start == step)
    {
        pushUndo();
        if (cycle)
        {
            n.velocity = nextInCycle (n.velocity);
            model.setBassNote (pattern, layer, n);
        }
        else
            model.removeBassNote (pattern, layer, step);
        apply (pattern);
        return;
    }
    if (n.start >= 0)   // inside a note: it ends here
    {
        n.length = step - n.start;
        setBassNote (n);
        return;
    }
    GrooveModel::BassNote added;
    added.start = step;
    added.length = 1;
    added.velocity = cycle ? 'X' : 'x';
    setBassNote (added);
    previewBass (added);
}

void GrooveEditor::setBassScale (int scale)
{
    if (model.patterns[(size_t) pattern].bassScale == scale)
        return;
    pushUndo();
    model.patterns[(size_t) pattern].bassScale = std::clamp (scale, 0, 7);
    apply (pattern);
}

void GrooveEditor::setBassLow (int note)
{
    if (model.patterns[(size_t) pattern].bassLow == note)
        return;
    pushUndo();
    model.patterns[(size_t) pattern].bassLow = std::clamp (note, 12, 72);
    apply (pattern);
}

void GrooveEditor::showBassMenu (int step, const kit::Mouse& mouse)
{
    const auto n = model.bassNoteAt (pattern, layer, step);
    kit::PopupMenu menu, degrees, octaves, accidentals, lengths, velocities, kinds;
    menu.addSectionHeader (n.start < 0 ? "Bass, step " + std::to_string (step + 1) : "Bass note, step " + std::to_string (n.start + 1));
    for (int d = 0; d < 7; ++d)
        degrees.addItem (10 + d, std::to_string (d + 1) + (d == 0 ? " (root)" : d == 2 ? " (3rd)" : d == 4 ? " (5th)" : d == 6 ? " (7th)" : ""),
                         true, n.start >= 0 && n.degree == d);
    for (int o = -2; o <= 2; ++o)
        octaves.addItem (22 + o, o == 0 ? std::string ("The register's")
                                        : (o > 0 ? "+" : "") + std::to_string (o) + (std::abs (o) == 1 ? " octave" : " octaves"),
                         true, n.start >= 0 && n.octave == o);
    accidentals.addItem (31, "Flat", true, n.start >= 0 && n.accidental < 0);
    accidentals.addItem (32, "None", true, n.start >= 0 && n.accidental == 0);
    accidentals.addItem (33, "Sharp", true, n.start >= 0 && n.accidental > 0);
    for (int len : { 1, 2, 3, 4, 6, 8, 12, 16, 24, 32 })
        lengths.addItem (100 + len, std::to_string (len) + (len == 1 ? " step" : " steps"), true, n.start >= 0 && n.length == len);
    static const char* velocityNames[] { "Accent (X)", "Normal (x)", "Soft (o)", "Ghost (g)" };
    const std::string vels ("Xxog");
    for (int i = 0; i < 4; ++i)
        velocities.addItem (40 + i, velocityNames[i], true, n.start >= 0 && n.velocity == vels[(size_t) i]);
    // 0.89.0: a zone kind the note asks for (played where the bass's sample has it: zone scheme 2; else an ordinary note)
    static const char* kindNames[] { "", "", "", "Fall", "Rise", "Slide (to a new note)", "Harmonic", "Chord (double stop), any" };
    kinds.addItem (60, "Ordinary note", true, n.start >= 0 && n.kind < 0);
    for (int k = zonekind::fall; k <= zonekind::chord; ++k)
        kinds.addItem (60 + k, kindNames[k], true, n.start >= 0 && n.kind == k && (k != zonekind::chord || n.chordInterval == 0));
    for (const auto& [id, iv, name] : { std::tuple<int, int, const char*> { 71, 7, "Chord: a fifth" }, { 72, 5, "Chord: a fourth" },
                                        { 73, 3, "Chord: a minor third" }, { 74, 4, "Chord: a major third" } })   // 0.91.0
        kinds.addItem (id, name, true, n.start >= 0 && n.kind == zonekind::chord && n.chordInterval == iv);
    if (n.start < 0)
        menu.addItem (1, "Add a note here");
    menu.addSubMenu ("Degree", std::move (degrees));
    menu.addSubMenu ("Octave", std::move (octaves));
    menu.addSubMenu ("Accidental", std::move (accidentals));
    menu.addSubMenu ("Length", std::move (lengths));
    menu.addSubMenu ("Velocity", std::move (velocities));
    menu.addSubMenu ("Sample zone kind", std::move (kinds));
    menu.addItem (2, "Slide from the previous note", true, n.start >= 0 && n.slide);
    menu.addItem (3, "Remove", n.start >= 0);
    menu.showAtMouse (*this, mouse, whileAlive (alive, [this, n, step] (int result)
    {
        if (result <= 0)
            return;
        if (result == 3)
        {
            pushUndo();
            model.removeBassNote (pattern, layer, step);
            apply (pattern);
            return;
        }
        auto note = n;
        if (note.start < 0)
        {
            note.start = step;
            note.length = 1;
        }
        if (result >= 10 && result < 17) note.degree = result - 10;
        else if (result >= 20 && result <= 24) note.octave = result - 22;
        else if (result >= 31 && result <= 33) note.accidental = result - 32;
        else if (result >= 40 && result < 44) note.velocity = "Xxog"[result - 40];
        else if (result > 100) note.length = result - 100;
        else if (result >= 60 && result <= 60 + zonekind::chord)
        {
            note.kind = result == 60 ? -1 : result - 60;
            note.chordInterval = 0;
        }
        else if (result >= 71 && result <= 74)   // 0.91.0: a chord of one interval
        {
            note.kind = zonekind::chord;
            note.chordInterval = result == 71 ? 7 : result == 72 ? 5 : result == 73 ? 3 : 4;
        }
        else if (result == 2) note.slide = ! note.slide;
        setBassNote (note);
        previewBass (note);
    }));
}

void GrooveEditor::clickCell (int voice, int step, bool cycle)
{
    const auto current = model.cell (pattern, layer, voice, step);
    char next = current == '.' ? 'x' : '.';
    if (cycle && current != '.')
        next = nextInCycle (current);
    else if (cycle)
        next = 'X';
    setCellValue (voice, step, next);
}

void GrooveEditor::undo()
{
    if (undoStack.empty())
        return;
    redoStack.push_back (model.toJson());
    loadModel (undoStack.back());
    undoStack.pop_back();
    apply (pattern);
}

void GrooveEditor::redo()
{
    if (redoStack.empty())
        return;
    undoStack.push_back (model.toJson());
    loadModel (redoStack.back());
    redoStack.pop_back();
    apply (pattern);
}

void GrooveEditor::copyPattern()
{
    clipboard = model.patterns[(size_t) pattern];
    clipboardResolution = model.resolution;
    updateControls();
}

void GrooveEditor::pastePattern()
{
    if (! clipboard || clipboardResolution != model.resolution)
        return;
    pushUndo();
    const auto name = model.patterns[(size_t) pattern].name;
    model.patterns[(size_t) pattern] = *clipboard;
    model.patterns[(size_t) pattern].name = name;
    apply (pattern);
}

void GrooveEditor::clearPattern()
{
    pushUndo();
    model.clearPattern (pattern);
    apply (pattern);
}

void GrooveEditor::setBars (int bars)
{
    if (bars <= 0 || bars == model.patterns[(size_t) pattern].bars)
        return;
    pushUndo();
    model.setBars (pattern, bars);
    apply (pattern);
}

void GrooveEditor::setPressureStyle (int item)
{
    item = std::clamp (item, 0, 5);
    const int style = item / 2, poly = item % 2;
    auto& grid = model.patterns[(size_t) pattern];
    if (style == grid.pressure && poly == grid.poly)
        return;
    pushUndo();
    grid.pressure = style;
    grid.poly = poly;
    apply (-2);   // the notes are unchanged: stored variations stay valid
}

void GrooveEditor::revert()
{
    std::string source;
    if (const auto* f = findFactoryGroove (model.id))
        source = f->json;
    for (const auto& u : listUserGrooves())
        if (u.id == model.id)
            source = u.json;
    if (source.empty())
        return;
    pushUndo();
    loadModel (source);
    apply (-1);
    context.engine.grooveEdited = false;
}

bool GrooveEditor::saveAsUserGroove (std::string& error)
{
    error.clear();
    const auto file = saveUserGroove (model, error);
    if (file.empty())
        return false;
    apply (-2);
    context.engine.grooveEdited = false;
    ++context.engine.userGrooveRevision;
    return true;
}

int GrooveEditor::stepsShown() const
{
    return std::min (2 * model.resolution, model.steps (pattern) - firstStepShown());
}

Box GrooveEditor::gridArea() const
{
    return getLocalBox().reduced (pad).withTrimmedTop (3 * rowH + 38).withTrimmedBottom (22);
}

bool GrooveEditor::cellAt (kit::Point pt, int& voice, int& step) const
{
    const auto g = gridArea().withTrimmedLeft (labelW);
    if (! g.contains (pt))
        return false;
    const int columns = 2 * model.resolution;
    voice = (int) std::floor ((pt.y - g.y) * (float) (bassRow + 1) / g.h);   // 8 voices, then the bass
    const int column = (int) std::floor ((pt.x - g.x) * (float) columns / g.w);
    step = firstStepShown() + column;
    return voice >= 0 && voice <= bassRow && column < stepsShown();
}

void GrooveEditor::paint (Painter& g)
{
    drawSectionTitle (g, getLocalBox(), "GROOVE EDITOR");
    const auto area = gridArea();
    const auto cells = area.withTrimmedLeft (labelW);
    g.setColour (colours::panel);   // the steps and the beat numbers lie on a flat bed, not on the metal
    g.fillRoundedRect (Box { cells.x - 4.0f, cells.y - 17.0f, cells.w + 8.0f, cells.h + 20.0f }, 4.0f);
    const int columns = 2 * model.resolution;
    const float cw = cells.w / (float) columns, rh = cells.h / (float) (bassRow + 1);
    const int perBeat = model.stepsPerBeat();
    const auto shade = colours::control.darker (0.25f);

    for (int v = 0; v < 8; ++v)
    {
        const float y = cells.y + (float) v * rh;
        g.setColour (colours::voice (v));
        g.fillRoundedRect (Box { area.x, y + rh * 0.5f - 5.0f, 10.0f, 10.0f }, 3.0f);
        g.setColour (colours::text);
        g.setFont (font (13.0f));
        g.drawText (voiceNames[v], Box { area.x + 18, std::floor (y), labelW - 22, std::floor (rh) }, kit::Align::left, false);

        for (int c = 0; c < columns; ++c)
        {
            const int step = firstStepShown() + c;
            const auto r = Box { cells.x + (float) c * cw, y, cw, rh }.reduced (1.5f);
            if (c >= stepsShown())
            {
                g.setColour (colours::background);
                g.fillRect (r);
                continue;
            }
            const bool beatShade = (step / perBeat) % 2 == 0;
            g.setColour (beatShade ? colours::control : shade);
            g.fillRoundedRect (r, 3.0f);

            // Lower layers, faint, when editing a density layer.
            for (int l = 0; l < layer; ++l)
                if (const auto ch = model.cell (pattern, l, v, step); ch != '.')
                {
                    g.setColour (colours::dimText.withAlpha (0.35f));
                    g.fillRoundedRect (r.reduced (cw * 0.25f, rh * 0.25f), 2.0f);
                }

            const auto ch = model.cell (pattern, layer, v, step);
            if (ch != '.')
            {
                const float vel = velocityOf (ch);
                const auto hue = colours::voice (v);
                const auto inner = r.reduced (2.0f).withTrimmedTop ((1.0f - vel) * (r.h - 6.0f));
                g.setColour (layer == 0 ? hue : hue.interpolatedWith (colours::white, 0.35f));
                g.fillRoundedRect (inner, 2.0f);
                if (ch == 'X')
                {
                    g.setColour (colours::white);
                    g.drawRoundedRect (r.reduced (1.0f), 3.0f, 1.5f);
                }
                if (layer == 0)
                    if (const auto s = model.slice (pattern, v, step); s != '.')
                    {
                        g.setColour (colours::black);
                        g.setFont (font (10.0f, true));
                        g.drawText (std::string (1, s), r.reduced (3.0f), kit::Align::topLeft, false);
                    }
            }
        }
    }

    // The bass row (0.29.0): notes as bars (height = velocity), labelled with their degree.
    {
        const float y = cells.y + (float) bassRow * rh;
        g.setColour (colours::bass);
        g.fillRoundedRect (Box { area.x, y + rh * 0.5f - 5.0f, 10.0f, 10.0f }, 3.0f);
        g.setColour (colours::text);
        g.setFont (font (13.0f));
        g.drawText ("B bass", Box { area.x + 18, std::floor (y), labelW - 22, std::floor (rh) }, kit::Align::left, false);
        for (int c = 0; c < std::min (columns, stepsShown()); ++c)
        {
            const int step = firstStepShown() + c;
            const auto r = Box { cells.x + (float) c * cw, y, cw, rh }.reduced (1.5f);
            g.setColour ((step / perBeat) % 2 == 0 ? colours::control : shade);
            g.fillRoundedRect (r, 3.0f);
        }
        auto drawNotes = [&] (int l, bool faint)
        {
            for (int c = 0; c < std::min (columns, stepsShown()); ++c)
            {
                const int step = firstStepShown() + c;
                const auto n = model.bassNoteAt (pattern, l, step);
                if (n.start < 0 || (n.start != step && c > 0))
                    continue;   // drawn from its start (or from the page's first column)
                const int from = std::max (n.start, firstStepShown());
                const int to = std::min (n.start + n.length, firstStepShown() + stepsShown());
                const float x0 = cells.x + (float) (from - firstStepShown()) * cw;
                const auto r = Box { x0, y, (float) (to - from) * cw, rh }.reduced (2.5f);
                const float vel = velocityOf (n.velocity);
                const auto bar = r.withTrimmedTop ((1.0f - vel) * (r.h - 8.0f));
                g.setColour (faint ? colours::dimText.withAlpha (0.35f)
                                   : (l == 0 ? colours::bass : colours::bass.interpolatedWith (colours::white, 0.35f)));
                g.fillRoundedRect (bar, 3.0f);
                if (! faint && n.velocity == 'X' && n.start == step)
                {
                    g.setColour (colours::white);
                    g.drawRoundedRect (r.expanded (1.0f), 3.0f, 1.5f);
                }
                if (! faint && n.start == step)
                {
                    std::string label = std::string (n.slide ? "~" : "") + (n.accidental < 0 ? "b" : n.accidental > 0 ? "#" : "")
                                        + std::to_string (n.degree + 1)
                                        + (n.octave > 0 ? std::string ((size_t) n.octave, '+') : std::string ((size_t) -n.octave, '-'));
                    if (n.kind >= 0)   // 0.89.0
                        label += std::string (" ") + zonekind::laneCharOf (n.kind, n.chordInterval);
                    g.setColour (colours::black);
                    g.setFont (font (11.0f, true));
                    g.drawText (label, r.reduced (3.0f, 1.0f), kit::Align::topLeft, false);
                }
            }
        };
        for (int l = 0; l < layer; ++l)
            drawNotes (l, true);
        drawNotes (layer, false);
    }

    // Bar and beat lines, step numbers.
    for (int c = 0; c <= std::min (columns, stepsShown()); ++c)
    {
        const int step = firstStepShown() + c;
        if (step % perBeat != 0)
            continue;
        const bool barLine = step % model.resolution == 0;
        g.setColour (barLine ? colours::accent.withAlpha (0.8f) : colours::panelEdge.brighter (0.3f));
        const float x = cells.x + (float) c * cw;
        g.fillRect (Box { x - (barLine ? 1.0f : 0.5f), cells.y - 14.0f, barLine ? 2.0f : 1.0f, cells.h + 14.0f });
        if (c < stepsShown())
        {
            g.setColour (barLine ? colours::accent : colours::dimText);
            g.setFont (font (11.0f));
            g.drawText (barLine ? "bar " + std::to_string (step / model.resolution + 1) : std::to_string (step % model.resolution / perBeat + 1),
                        Box { std::floor (x) + 3, cells.y - 15, 60, 13 }, kit::Align::left, false);
        }
    }

    // Playhead
    if (playhead >= 0.0f)
    {
        const double stepLen = (model.numerator * 4.0 / model.denominator) / model.resolution;
        const double step = playhead / stepLen - firstStepShown();
        if (step >= 0.0 && step < stepsShown())
        {
            g.setColour (colours::playing);
            g.fillRect (Box { cells.x + (float) step * cw - 1.0f, cells.y, 2.0f, cells.h });
        }
    }

    // Page indicator
    const int pages = (model.patterns[(size_t) pattern].bars + 1) / 2;
    const auto pageButton = prevPage.getBox();
    g.setColour (colours::dimText);
    g.setFont (font (12.0f));
    g.drawText ("page " + std::to_string (page + 1) + " / " + std::to_string (pages) + (context.engine.grooveEdited.load() ? "   (edited)" : ""),
                Box { pageButton.getRight() + 50, pageButton.y, 160, pageButton.h }, kit::Align::left, false);
}

void GrooveEditor::resized()
{
    const float top = pad + 22;
    grooveCaption.setBounds (Box { pad, top, 70, rowH });
    grooveName.setBounds (Box { pad + 60, top, 200, rowH - 4 });
    patternCaption.setBounds (Box { pad + 280, top, 70, rowH });
    for (int i = 0; i < numPatterns; ++i)   // verse / chorus / break
        patternButtons[(size_t) i].setBounds (Box { pad + 340 + (float) i * 32 + (i >= 4 ? 8 : 0) + (i >= 8 ? 8 : 0), top, 30, rowH - 4 });
    patternName.setBounds (Box { pad + 740, top, 180, rowH - 4 });
    barsCaption.setBounds (Box { pad + 935, top, 40, rowH });
    barsBox.setBounds (Box { pad + 975, top, 64, rowH - 4 });
    layerCaption.setBounds (Box { pad + 1050, top, 70, rowH });
    layerBox.setBounds (Box { pad + 1120, top, getWidth() - pad * 2 - 1120, rowH - 4 });

    const float row2 = top + rowH + 2;
    float x = pad;
    for (auto* b : { &undoButton, &redoButton, &copyButton, &pasteButton, &clearButton, &revertButton })
    {
        const float w = b == &clearButton ? 104 : 64;
        b->setBounds (Box { x, row2, w, rowH - 4 });
        x += w + 6;
    }
    saveButton.setBounds (Box { x + 10, row2, 112, rowH - 4 });
    deleteButton.setBounds (Box { saveButton.getRight() + 6, row2, 64, rowH - 4 });
    pressureCaption.setBounds (Box { deleteButton.getRight() + 20, row2, 70, rowH - 4 });
    pressureBox.setBounds (Box { pressureCaption.getRight(), row2, 190, rowH - 4 });
    prevPage.setBounds (Box { getWidth() - pad - 260, row2, 34, rowH - 4 });
    nextPage.setBounds (Box { prevPage.getRight() + 6, row2, 34, rowH - 4 });
    const float row3 = row2 + rowH + 2;
    meterCaption.setBounds (Box { pad, row3, 50, rowH - 4 });
    for (size_t i = 0; i < meterTabs.size(); ++i)
        meterButtons[i].setBounds (Box { meterCaption.getRight() + (float) i * 43, row3, 40, rowH - 4 });
    meterInfo.setBounds (Box { meterButtons.back().getRight() + 11, row3, 275, rowH - 4 });
    bassCaption.setBounds (Box { meterInfo.getRight() + 10, row3, 44, rowH - 4 });
    bassScaleBox.setBounds (Box { bassCaption.getRight(), row3, 120, rowH - 4 });
    bassLowBox.setBounds (Box { bassScaleBox.getRight() + 6, row3, 110, rowH - 4 });
    help.setBounds (Box { pad, getHeight() - pad - 20, getWidth() - 2 * pad, 18 });
}

void GrooveEditor::showCellMenu (int voice, int step, const kit::Mouse& mouse)
{
    kit::PopupMenu menu, slices;
    const auto current = model.cell (pattern, layer, voice, step);
    menu.addSectionHeader ("Voice " + std::to_string (voice + 1) + ", step " + std::to_string (step + 1));
    menu.addItem (1, "Accent (X)", true, current == 'X');
    menu.addItem (2, "Normal (x)", true, current == 'x');
    menu.addItem (3, "Soft (o)", true, current == 'o');
    menu.addItem (4, "Ghost (g)", true, current == 'g');
    menu.addItem (5, "Remove", current != '.');
    if (layer == 0)
    {
        slices.addItem (100, "Voice's own slice");
        for (int s = 0; s < 32; ++s)
            slices.addItem (101 + s, "Slice " + std::to_string (s + 1));
        menu.addSubMenu ("Slice (sample voices)", std::move (slices), current != '.');
    }
    menu.showAtMouse (*this, mouse, whileAlive (alive, [this, voice, step] (int result)
    {
        if (result >= 1 && result <= 5)
            setCellValue (voice, step, "Xxog."[result - 1]);
        else if (result >= 100)
        {
            pushUndo();
            model.setSlice (pattern, voice, step, result - 101);
            apply (pattern);
        }
    }));
}

void GrooveEditor::mouseDown (const kit::Mouse& e)
{
    int voice, step;
    if (! cellAt (e.position, voice, step))
        return;
    if (voice == bassRow)
    {
        dragVoice = -1;
        if (e.mods.isPopupMenu())
            showBassMenu (step, e);
        else
        {
            clickBass (step, e.mods.isShiftDown());
            const auto n = model.bassNoteAt (pattern, layer, step);
            dragBassStart = n.start == step ? step : -1;   // a note starts here: dragging sets its length
            lastDragStep = step;
        }
        return;
    }
    if (e.mods.isPopupMenu())
    {
        showCellMenu (voice, step, e);
        return;
    }
    clickCell (voice, step, e.mods.isShiftDown());
    dragVoice = voice;
    dragValue = model.cell (pattern, layer, voice, step);
    lastDragStep = step;
}

void GrooveEditor::mouseDrag (const kit::Mouse& e)
{
    int voice, step;
    if (dragBassStart >= 0)
    {
        if (! cellAt (e.position, voice, step) || step == lastDragStep)
            return;
        lastDragStep = step;
        auto n = model.bassNoteAt (pattern, layer, dragBassStart);
        if (n.start == dragBassStart && step >= n.start && step - n.start + 1 != n.length)
        {
            n.length = step - n.start + 1;   // one undo step for the whole drag
            model.setBassNote (pattern, layer, n);
            apply (pattern);
        }
        return;
    }
    if (dragVoice < 0 || ! cellAt (e.position, voice, step) || step == lastDragStep)
        return;
    lastDragStep = step;
    if (model.cell (pattern, layer, dragVoice, step) != dragValue)
    {
        model.setCell (pattern, layer, dragVoice, step, dragValue);   // one undo step for the whole drag
        apply (pattern);
    }
}

void GrooveEditor::mouseUp (const kit::Mouse&)
{
    dragVoice = -1;
    dragBassStart = -1;
}
} // namespace jung::window
