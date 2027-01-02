#include "SampleViewer.h"
#include "Dialogs.h"
#include "../Engine/ParamIds.h"
#include "../Engine/ZoneKinds.h"
#include "../Engine/BassVoice.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace jung::window
{
namespace
{
    constexpr float headH = 58, overviewH = 120, zoneViewH = 170, toolH = 30, gapY = 14;
    constexpr float mapLabelW = 92, mapRowH = 46;
    constexpr float handleGrab = 7;
    const Color shortTint = colours::argb (0xff45c6cf);   // the bass teal: takes for short notes
    const Color heldTint = colours::argb (0xfff2a33a);    // amber: takes for held notes

    std::string fixed (double v, int decimals)
    {
        char b[48];
        std::snprintf (b, sizeof (b), "%.*f", decimals, v);
        return b;
    }
    std::string signedText (int v) { return (v > 0 ? "+" : "") + std::to_string (v); }
    float toDb (double v) { return v > 1.0e-6 ? (float) (20.0 * std::log10 (v)) : -120.0f; }
    std::string dbText (float db) { return db <= -119.0f ? std::string ("silent") : fixed (db, 1) + " dB"; }
    std::string seconds (int frames, double rate) { return fixed (frames / rate, 3) + " s"; }
    std::string millis (int frames, double rate) { return std::to_string ((int) std::lround (1000.0 * frames / rate)) + " ms"; }
    bool isBlackKey (int note) { const int n = ((note % 12) + 12) % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
    bool startsWith (const std::string& s, const char* prefix) { return s.rfind (prefix, 0) == 0; }
}

//==============================================================================
// NumberBox

NumberBox::NumberBox (double lo, double hi, double stepSize) : min (lo), max (hi), step (stepSize)
{
}

Box NumberBox::textArea() const { return { 0.0f, 0.0f, std::min (86.0f, getWidth()), getHeight() }; }
Box NumberBox::upArea() const
{
    const float x = textArea().getRight() + 2.0f;
    return { x, 0.0f, std::max (0.0f, getWidth() - x), std::floor (getHeight() * 0.5f) };
}
Box NumberBox::downArea() const
{
    const auto u = upArea();
    return { u.x, u.getBottom(), u.w, getHeight() - u.getBottom() };
}

void NumberBox::setValue (double v, bool notify)
{
    v = std::clamp (std::round (v / step) * step, min, max);
    if (v == value)
        return;
    value = v;
    repaint();
    if (notify && onValueChange)
        onValueChange();
}

void NumberBox::change (double v) { setValue (v, true); }

void NumberBox::paint (Painter& g)
{
    const bool on = isEnabled();
    const auto t = textArea();
    g.setColour (colours::control);
    g.fillRect (t);
    g.setColour (colours::panelEdge);
    g.drawRect (t.reduced (0.5f), 1.0f);
    if (typing == nullptr)
    {
        g.setColour (on ? colours::text : colours::text.withAlpha (0.4f));
        g.setFont (font (13.0f));
        g.drawText (textOf ? textOf (value) : fixed (value, step < 1.0 ? 1 : 0), t.reduced (4.0f, 0.0f), kit::Align::centred);
    }
    for (int i = 0; i < 2; ++i)
    {
        const auto b = i == 0 ? upArea() : downArea();
        const bool lit = (i == 0 && pressed == Press::up) || (i == 1 && pressed == Press::down);
        g.setColour (lit ? colours::accent : colours::control);
        g.fillRect (b.reduced (0.5f));
        g.setColour (colours::panelEdge);
        g.drawRect (b.reduced (0.5f), 1.0f);
        g.setColour (lit ? colours::black : (on ? colours::text : colours::dimText.withAlpha (0.5f)));
        g.setFont (font (12.0f, true));
        g.drawText (i == 0 ? "+" : "-", b, kit::Align::centred, false);
    }
}

void NumberBox::resized()
{
    if (typing != nullptr)
        typing->setBounds (textArea());
}

void NumberBox::mouseDown (const kit::Mouse& m)
{
    dragged = false;
    dragStart = value;
    pressed = upArea().contains (m.position) ? Press::up : downArea().contains (m.position) ? Press::down
            : textArea().contains (m.position) ? Press::text : Press::none;
    repaint();
}

void NumberBox::mouseDrag (const kit::Mouse& m)
{
    if (pressed != Press::up && pressed != Press::down)
        return;
    // Dragging the buttons up / down moves the value a step per 4 points.
    const float dy = -m.distanceFromDragStartY();
    if (! dragged && std::abs (dy) < 4.0f)
        return;
    dragged = true;
    change (dragStart + std::trunc (dy / 4.0f) * step);
}

void NumberBox::mouseUp (const kit::Mouse& m)
{
    const auto was = pressed;
    pressed = Press::none;
    repaint();
    if (dragged)
        return;
    if (was == Press::up && upArea().contains (m.position))
        change (value + step);
    else if (was == Press::down && downArea().contains (m.position))
        change (value - step);
    else if (was == Press::text && textArea().contains (m.position))
        startTyping();
}

void NumberBox::startTyping()
{
    typing = std::make_unique<kit::TextField> (fixed (value, step < 1.0 ? 1 : 0));
    typing->setFont (font (13.0f));
    typing->onReturnKey = [this] { kit::callAsync (kit::ifAlive (watch, [this] { finishTyping (true); })); };
    typing->onEscapeKey = [this] { kit::callAsync (kit::ifAlive (watch, [this] { finishTyping (false); })); };
    addAndMakeVisible (*typing);
    typing->setBounds (textArea());
    typing->focus();
    typing->selectAll();
    repaint();
}

void NumberBox::finishTyping (bool keep)
{
    if (typing == nullptr)
        return;
    const auto text = typing->getText();
    removeChildComponent (*typing);
    typing.reset();
    repaint();
    if (! keep)
        return;
    char* end = nullptr;
    const double v = std::strtod (text.c_str(), &end);
    if (end != text.c_str())
        change (v);
}

//==============================================================================
// SampleViewer

SampleViewer::SampleViewer (Context& c) : context (c)
{
    setWantsKeyboardFocus (true);
    for (auto* b : { &doneButton, &undoButton, &redoButton, &revertButton, &saveButton, &saveAsButton,
                     &detectButton, &splitButton, &deleteButton, &heldButton })
        styleButton (*b);
    doneButton.onClick = [this] { requestClose(); };
    undoButton.onClick = [this] { undo(); };
    redoButton.onClick = [this] { redo(); };
    revertButton.onClick = [this] { revert(); };
    saveButton.onClick = [this]
    {
        std::string error;
        if (! save (error))
            showSaveError (error);
    };
    saveAsButton.onClick = [this] { askName(); };
#if defined (_WIN32)
    undoButton.setTooltip ("Undo the last change (Ctrl-Z)");
    redoButton.setTooltip ("Redo (Shift-Ctrl-Z)");
#else
    undoButton.setTooltip ("Undo the last change (Cmd-Z)");
    redoButton.setTooltip ("Redo (Shift-Cmd-Z)");
#endif
    revertButton.setTooltip ("Back to the sample as it is on disk");
    saveButton.setTooltip ("Save the changes into this user sample");
    saveAsButton.setTooltip ("Save as a new user sample, in Jung's own user folder; this voice then plays it");
    for (auto* b : { &doneButton, &undoButton, &redoButton, &revertButton, &saveButton, &saveAsButton })
        addAndMakeVisible (*b);

    detectButton.setTooltip ("Find this take's note and how far out of tune it is (sets ROOT and TUNE)");
    detectButton.onClick = [this] { detectSelected(); };
    splitButton.setTooltip ("Cut this zone in two at the split point (click in the zone view to set it)");
    splitButton.onClick = [this] { splitSelected (cursor); };
    deleteButton.setTooltip ("Remove this zone (Delete key)");
    deleteButton.onClick = [this] { deleteSelected(); };
    heldButton.setTooltip ("Keys audition the takes for held notes (on) or for short notes (off)");
    heldButton.setClickingTogglesState (true);
    heldButton.onClick = [this] { context.engine.auditionHeldTakes.store (heldButton.getToggleState()); repaint(); };
    for (auto* b : { &detectButton, &splitButton, &deleteButton, &heldButton })
        addAndMakeVisible (*b);

    rootBox.textOf = [] (double v) { return "root " + noteName ((int) v); };
    rootBox.setTooltip ("The note this take plays (its root): the bass pitches it from here");
    rootBox.onValueChange = [this] { const int v = (int) rootBox.getValue(); edit ([&] (EditState& s) { s.zones[(size_t) selected].root = v; }); };
    centsBox.textOf = [] (double v) { return "tune " + signedText ((int) v) + " c"; };
    centsBox.setTooltip ("A tune correction for this take, in cents (+ makes it higher)");
    centsBox.onValueChange = [this] { const float v = (float) centsBox.getValue(); edit ([&] (EditState& s) { s.zones[(size_t) selected].cents = v; }); };
    gainBox.textOf = [] (double v) { return "gain " + std::string (v > 0 ? "+" : "") + fixed (v, 1) + " dB"; };
    gainBox.setTooltip ("This zone's level");
    gainBox.onValueChange = [this] { const float v = (float) gainBox.getValue(); edit ([&] (EditState& s) { s.zones[(size_t) selected].gainDb = v; }); };
    reachBox.textOf = [] (double v) { return "reach " + std::to_string ((int) (v > 0 ? v : BassVoice::maxExtraShift)); };
    reachBox.setTooltip ("How many semitones farther a note may go for a take of its kind (short / held); 0 = the default 2");
    reachBox.onValueChange = [this] { const float v = (float) reachBox.getValue(); edit ([&] (EditState& s) { s.reach = v; }); };
    for (auto* s : { &rootBox, &centsBox, &gainBox, &reachBox })
        addAndMakeVisible (*s);

    tagBox.addItem ("no tag", 1);
    tagBox.addItem ("short notes", 2);
    tagBox.addItem ("held notes", 3);
    tagBox.setTooltip ("Which notes prefer this take: short ones, or held ones (a beat or more)");
    tagBox.onChange = [this] { const int v = tagBox.getSelectedId() - 2; edit ([&] (EditState& s) { s.zones[(size_t) selected].tag = v; }); };
    addAndMakeVisible (tagBox);
    // 0.89.0: zone scheme 2: the zone's kind; the held / short tags follow the kinds and the held choice
    for (int k = 0; k < zonekind::count; ++k)
        kindBox.addItem (zonekind::nameOf (k), k + 1);
    kindBox.setTooltip ("The take's kind. Ordinary notes play long, short and vibrato takes; fall, rise, slide, harmonic and "
                        "chord play only where a Groove note asks for them");
    kindBox.onChange = [this]
    {
        const int k = kindBox.getSelectedId() - 1;
        edit ([&] (EditState& s)
        {
            auto& z = s.zones[(size_t) selected];
            z.kind = k;
            if (k != zonekind::chord)
                z.chord = { -1, -1 };
            else if (z.chord[0] < 0)
                z.chord = { z.root, std::min (127, z.root + 7) };   // a new chord: a fifth above its root (change it in a recording tool)
        });
    };
    addHidden (kindBox);
    heldChoiceBox.addItem ("held: vibrato takes", 1);
    heldChoiceBox.addItem ("held: plain takes", 2);
    heldChoiceBox.setTooltip ("Which takes play held notes: a note's vibrato takes where it has any, else its long ones; or the reverse");
    heldChoiceBox.onChange = [this] { const int v = heldChoiceBox.getSelectedId() - 1; edit ([&] (EditState& s) { s.heldChoice = v; }); };
    addHidden (heldChoiceBox);
}

SampleViewer::~SampleViewer()
{
    stopTimer();
    context.engine.auditionSlot.store (-1);
}

bool SampleViewer::isBass() const { return slot == SampleManager::bassSlot; }
bool SampleViewer::canSave() const { return startsWith (sampleId, SampleLibrary::userPrefix); }

std::string SampleViewer::noteName (int note)
{
    static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int pc = ((note % 12) + 12) % 12;
    const int octave = (note - pc) / 12 - 1;   // MIDI 60 = C4 (middle C), 28 = E1
    return names[pc] + std::to_string (octave);
}

void SampleViewer::setSlices (int choice)
{
    if (slot >= numVoices)
        return;   // (1.12.0: a sound of a voice plays its zones, it has no SLICES)
    const auto pid = voiceParamKey (slot, id::slices);
    if ((int) std::lround (context.real (pid)) != choice)
        context.setRealOnce (pid, (float) choice);
}

bool SampleViewer::open (int newSlot)
{
    auto& engine = context.engine;
    auto& samples = engine.getSamples();
    const auto id = samples.getSampleId (newSlot);
    const auto info = engine.getLibrary().find (id);
    if (! info || samples.getStatus (newSlot) != SampleManager::Status::ok)
        return false;
    std::string error;
    auto loaded = SampleManager::load (*info, error);   // our own copy: the audio thread's is never touched
    if (loaded == nullptr || loaded->numFrames <= 0)
        return false;

    const bool sameSlot = newSlot == slot;
    slot = newSlot;
    sampleId = id;
    category = ! info->category.empty() ? info->category : (isBass() ? std::string ("Bass") : std::string ("Drums"));
    bpm = info->bpm;
    source = std::move (loaded);
    const auto& d = *source;
    mono.assign ((size_t) d.numFrames, 0.0f);
    for (int c = 0; c < d.numChannels; ++c)
        for (int i = 0; i < d.numFrames; ++i)
            mono[(size_t) i] += d.channels[c][(size_t) i] / (float) d.numChannels;

    int sliceCount = -1;
    sliceChoiceAtOpen = -1;
    if (slot < numVoices)
    {
        sliceChoiceAtOpen = (int) std::lround (context.real (voiceParamKey (slot, id::slices)));
        sliceCount = sliceCountFromChoice (sliceChoiceAtOpen);
    }
    state = saved = editStateFrom (d, isBass(), sliceCount);
    undoStack.clear();
    redoStack.clear();
    title = info->name;
    const std::string who = isBass() ? std::string ("the bass") : "voice " + std::to_string (voiceOfSlot() + 1);
    subtitle = "Played by " + who + "  -  " + (canSave() ? "User - " : "") + category + " / " + info->name
               + "  -  " + seconds (d.numFrames, d.sampleRate) + ", " + fixed (d.sampleRate / 1000.0, 1) + " kHz "
               + (d.numChannels > 1 ? "stereo" : "mono");
    if (! sameSlot)
        selected = 0;
    selected = std::clamp (selected, 0, (int) state.zones.size() - 1);
    cursor = -1;
    drag = Drag::none;
    changed (false);
    updateView();

    for (auto* c : std::initializer_list<kit::Component*> { &rootBox, &centsBox, &tagBox, &detectButton, &reachBox, &heldButton })
        c->setVisible (isBass());
    tagBox.setVisible (isBass() && ! kinded());   // 0.89.0
    kindBox.setVisible (kinded());
    heldChoiceBox.setVisible (kinded());
    resized();
    engine.auditionHeldTakes.store (heldButton.getToggleState());
    engine.auditionSlot.store (slot);
    lastAuditionCount = engine.auditionCount.load();
    startTimerHz (15);
    setVisible (true);
    toFront();
    grabKeyboardFocus();
    resized();
    repaint();
    return true;
}

void SampleViewer::close()
{
    if (slot >= 0 && (hasUnsavedEdits() || ! undoStack.empty()))
    {
        context.engine.getSamples().setSampleAsync (slot, sampleId);   // unsaved edits dropped: the voice plays its file again
        if (! isBass() && sliceChoiceAtOpen >= 0)
            setSlices (sliceChoiceAtOpen);
    }
    context.engine.auditionSlot.store (-1);
    stopTimer();
    setVisible (false);
    source.reset();
    mono.clear();
    mono.shrink_to_fit();
    zones.clear();
    state = saved = {};
    undoStack.clear();
    redoStack.clear();
    slot = -1;
}

void SampleViewer::showSaveError (const std::string& error)
{
    if (context.dialogs != nullptr)
        context.dialogs->message ("Jung", "Could not save: " + error, true);
}

void SampleViewer::requestClose()
{
    if (! hasUnsavedEdits())
    {
        close();
        return;
    }
    if (context.dialogs == nullptr)
        return;   // no card to ask with (tests): keep editing
    std::vector<Dialogs::Button> buttons;
    if (canSave())
        buttons.push_back ({ "Save", 1 });
    buttons.push_back ({ "Save As...", 2 });
    buttons.push_back ({ "Discard", 3 });
    buttons.push_back ({ "Keep editing", 0 });
    auto alive = watch.handle();
    context.dialogs->ask ("Unsaved changes",
                          "Save the changes to \"" + title + "\"? Without saving, the voice plays the sample as it was.",
                          std::move (buttons), [this, alive] (int result)
    {
        if (alive.expired())
            return;
        std::string error;
        if (result == 1)
        {
            if (save (error))
                close();
            else
                showSaveError (error);
        }
        else if (result == 2)
            kit::callAsync (kit::ifAlive (watch, [this] { askName(); }));   // after this card has closed
        else if (result == 3)
            close();
    });
}

void SampleViewer::askName()
{
    if (context.dialogs == nullptr)
        return;
    auto alive = watch.handle();
    context.dialogs->askText ("Save sample", "A name for the edited sample (a user sample, in " + category + "):",
                              uniqueUserSampleName (context.engine.getLibrary().getUserRoot(), category, title + " Edit"), "Save",
                              [this, alive] (int result, std::string name)
    {
        if (alive.expired() || result != 1)
            return;
        std::string error;
        if (! saveAs (name, error))
            kit::callAsync (kit::ifAlive (watch, [this, error] { showSaveError (error); }));
    });
}

bool SampleViewer::save (std::string& error)
{
    if (! canSave() || source == nullptr)
    {
        error = "only a user sample can be overwritten: use Save As";
        return false;
    }
    const auto path = sampleId.substr (sampleId.find (':') + 1);
    const auto slash = path.rfind ('/');
    const std::string cat = slash == std::string::npos ? std::string() : path.substr (0, slash);
    const std::string name = slash == std::string::npos ? path : path.substr (slash + 1);
    if (cat.empty())
    {
        error = "this sample is not in a folder: use Save As";
        return false;
    }
    auto& engine = context.engine;
    std::string id;
    const auto data = renderEdit (*source, state, sampleId);
    if (! writeUserSample (*data, engine.getLibrary().getUserRoot(), cat, name, bpm, id, error))
        return false;
    engine.rescanUserSamples();
    const int keep = selected;
    useSample (id);   // the file as saved (what Revert goes back to now)
    selected = keep;
    open (slot);
    return true;
}

int SampleViewer::voiceOfSlot() const
{
    return slot < SampleManager::firstSoundSlot ? slot : context.engine.homeOf (firstSound + slot - SampleManager::firstSoundSlot);
}

void SampleViewer::useSample (const std::string& id)
{
    context.engine.getSamples().setSampleSync (slot, id);
    if (slot < SampleManager::firstSoundSlot)
        return;
    auto list = context.engine.getSounds();   // 1.12.0: the sound names its sample
    if (const auto k = (size_t) (slot - SampleManager::firstSoundSlot); k < list.size())
    {
        list[k].sample = id;
        context.engine.setSounds (std::move (list));
    }
}

bool SampleViewer::saveAs (const std::string& wanted, std::string& error)
{
    if (source == nullptr)
        return false;
    auto& engine = context.engine;
    const auto name = uniqueUserSampleName (engine.getLibrary().getUserRoot(), category, wanted);
    std::string id;
    const auto data = renderEdit (*source, state, {});
    if (! writeUserSample (*data, engine.getLibrary().getUserRoot(), category, name, bpm, id, error))
        return false;
    engine.rescanUserSamples();
    const int keep = selected;
    useSample (id);
    selected = keep;
    open (slot);
    return true;
}

void SampleViewer::edit (const std::function<void (EditState&)>& change)
{
    if (state.zones.empty())
        return;
    auto next = state;
    change (next);
    if (next == state)
        return;
    undoStack.push_back (state);
    if (undoStack.size() > 200)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
    state = std::move (next);
    selected = std::clamp (selected, 0, (int) state.zones.size() - 1);
    changed (true);
}

void SampleViewer::undo()
{
    if (undoStack.empty())
        return;
    redoStack.push_back (state);
    state = undoStack.back();
    undoStack.pop_back();
    selected = std::clamp (selected, 0, (int) state.zones.size() - 1);
    changed (true);
}

void SampleViewer::redo()
{
    if (redoStack.empty())
        return;
    undoStack.push_back (state);
    state = redoStack.back();
    redoStack.pop_back();
    selected = std::clamp (selected, 0, (int) state.zones.size() - 1);
    changed (true);
}

void SampleViewer::revert()
{
    if (slot < 0)
        return;
    const bool wasEdited = hasUnsavedEdits() || ! undoStack.empty();
    if (! isBass() && sliceChoiceAtOpen >= 0)
        setSlices (sliceChoiceAtOpen);
    if (wasEdited)
        context.engine.getSamples().setSampleSync (slot, sampleId);
    state = saved;
    undoStack.clear();
    redoStack.clear();
    selected = std::clamp (selected, 0, (int) state.zones.size() - 1);
    changed (false);
}

bool SampleViewer::splitSelected (int frame)
{
    if (state.zones.empty() || source == nullptr)
        return false;
    const auto z = state.zones[(size_t) selected];
    const int minLen = (int) (0.005 * source->sampleRate);
    if (frame < z.start + minLen || frame > z.end - minLen)
        return false;
    edit ([&] (EditState& s)
    {
        auto first = z, second = z;
        first.end = frame;
        second.start = frame;
        s.zones[(size_t) selected] = first;
        s.zones.insert (s.zones.begin() + selected + 1, second);
    });
    cursor = -1;
    syncControls();
    return true;
}

bool SampleViewer::deleteSelected()
{
    if (state.zones.size() <= 1)
        return false;
    edit ([&] (EditState& s) { s.zones.erase (s.zones.begin() + selected); });
    return true;
}

bool SampleViewer::detectSelected()
{
    if (! isBass() || state.zones.empty() || source == nullptr)
        return false;
    const auto& z = state.zones[(size_t) selected];
    int root = 0;
    float cents = 0.0f;
    if (! detectRoot (*source, z.start, z.end, root, cents))
        return false;
    edit ([&] (EditState& s) { s.zones[(size_t) selected].root = root; s.zones[(size_t) selected].cents = cents; });
    return true;
}

bool SampleViewer::tagged() const
{
    return isBass() && (kinded() || std::any_of (state.zones.begin(), state.zones.end(), [] (const EditZone& z) { return z.tag >= 0; }));
}

bool SampleViewer::kinded() const
{
    return isBass() && std::any_of (state.zones.begin(), state.zones.end(), [] (const EditZone& z) { return z.kind != zonekind::none; });
}

void SampleViewer::changed (bool publish)
{
    if (source == nullptr)
        return;
    zones.clear();
    std::vector<int> kindTags;   // 0.89.0: with kinds, the tags follow them
    if (kinded())
    {
        std::vector<int> roots, kinds;
        for (const auto& e : state.zones)
        {
            roots.push_back (e.root);
            kinds.push_back (e.kind);
        }
        kindTags = zonekind::heldTags (roots, kinds, state.heldChoice >= 0 ? state.heldChoice : zonekind::heldVibrato);
    }
    for (const auto& e : state.zones)
    {
        Zone z;
        z.start = e.start;
        z.end = e.end;
        z.root = e.root;
        z.tag = kindTags.empty() ? e.tag : kindTags[zones.size()];
        z.kind = e.kind;
        z.chord = e.chord;
        const double gain = std::pow (10.0, e.gainDb / 20.0);
        double peak = 0.0, sum = 0.0;
        for (int i = std::max (0, e.start); i < std::min (e.end, source->numFrames); ++i)
        {
            const double v = mono[(size_t) i];
            peak = std::max (peak, std::abs (v));
            sum += v * v;
        }
        z.peakDb = toDb (peak * gain);
        z.rmsDb = toDb (e.end > e.start ? std::sqrt (sum / (e.end - e.start)) * gain : 0.0);
        zones.push_back (z);
    }
    // The map's view of the edited sample (no audio: pickZone reads only the zones' count, roots and tags).
    mapData.markers.clear();
    mapData.roots.clear();
    mapData.articulations.clear();
    mapData.articulationReach = state.reach;
    mapData.kinds.clear();
    const bool anyTag = tagged();
    for (size_t i = 0; i < state.zones.size(); ++i)
    {
        mapData.markers.push_back ((int) i);
        mapData.roots.push_back (state.zones[i].root);
        if (anyTag)
            mapData.articulations.push_back (std::max (0, zones[i].tag));
        if (! kindTags.empty())
            mapData.kinds.push_back (state.zones[i].kind);
    }

    if (publish)
    {
        context.engine.getSamples().publishEdited (slot, renderEdit (*source, state, sampleId));
        // A drum voice cut into equal parts, or not at all, plays the edited zones as markers now.
        if (! isBass() && state.zones.size() > 1)
            setSlices (sliceChoiceIndex (-1));
    }

    const auto n = std::to_string (zones.size());
    infoLine = isBass() ? n + (zones.size() == 1 ? " zone" : " zones") + (tagged() ? ", tagged for short / held notes" : "")
                        : n + (zones.size() == 1 ? " slice" : " slices");
    if (hasUnsavedEdits())
        infoLine += "  -  EDITED, not saved";
    syncControls();
    if (drag == Drag::none)
        updateView();
    repaint();
}

void SampleViewer::syncControls()
{
    const bool any = ! state.zones.empty();
    if (any)
    {
        const auto& z = state.zones[(size_t) selected];
        rootBox.setValue (std::max (0, z.root));
        centsBox.setValue (z.cents);
        gainBox.setValue (z.gainDb);
        tagBox.setSelectedId (z.tag + 2);
        kindBox.setSelectedId (z.kind + 1);
    }
    heldChoiceBox.setSelectedId ((state.heldChoice >= 0 ? state.heldChoice : zonekind::heldVibrato) + 1);
    tagBox.setVisible (isBass() && ! kinded());
    kindBox.setVisible (kinded());
    heldChoiceBox.setVisible (kinded());
    reachBox.setValue (state.reach);
    undoButton.setEnabled (! undoStack.empty());
    redoButton.setEnabled (! redoStack.empty());
    revertButton.setEnabled (hasUnsavedEdits() || ! undoStack.empty());
    saveButton.setEnabled (canSave() && hasUnsavedEdits());
    saveAsButton.setEnabled (any);
    deleteButton.setEnabled (state.zones.size() > 1);
    splitButton.setEnabled (cursor >= 0);
    reachBox.setEnabled (tagged());
}

void SampleViewer::selectZone (int z)
{
    if (state.zones.empty())
        return;
    selected = std::clamp (z, 0, (int) state.zones.size() - 1);
    cursor = -1;
    syncControls();
    updateView();
    repaint();
}

void SampleViewer::updateView()
{
    if (source == nullptr || state.zones.empty())
        return;
    const auto& z = state.zones[(size_t) selected];
    const int pad = std::max ((int) ((z.end - z.start) * 0.15), (int) (0.02 * source->sampleRate));
    viewFrom = std::max (0, z.start - pad);
    viewTo = std::min (source->numFrames, z.end + pad);
    if (viewTo <= viewFrom)
        viewTo = viewFrom + 1;
}

int SampleViewer::frameAt (float x) const
{
    const auto za = zoneArea();
    return viewFrom + (int) ((double) (x - za.x) * (viewTo - viewFrom) / std::max (1.0f, za.w));
}

float SampleViewer::xOf (int frame) const
{
    const auto za = zoneArea();
    return za.x + (float) std::floor ((double) (frame - viewFrom) * za.w / std::max (1, viewTo - viewFrom));
}

SampleViewer::MapEntry SampleViewer::mapFor (int note, bool held) const
{
    MapEntry e;
    if (state.zones.empty() || mapData.markers.empty())
        return e;
    std::vector<int> seen;
    for (int k = 0; k < 64; ++k)
    {
        const int z = BassVoice::pickZone (mapData, (float) note, held, (int64_t) k * 64);
        if (std::find (seen.begin(), seen.end(), z) == seen.end())
            seen.push_back (z);
    }
    e.zone = BassVoice::pickZone (mapData, (float) note, held, 0);
    e.shift = note - mapData.roots[(size_t) e.zone];
    if ((size_t) e.zone < mapData.kinds.size())
        e.kind = mapData.kinds[(size_t) e.zone];
    e.alternatives = (int) seen.size();
    return e;
}

void SampleViewer::timerCallback()
{
    const int count = context.engine.auditionCount.load();
    if (count != lastAuditionCount)
    {
        lastAuditionCount = count;
        const int z = context.engine.auditionZone.load();
        if (z >= 0 && z < (int) state.zones.size() && z != selected)
            selectZone (z);
    }
}

//==============================================================================
// Layout

Box SampleViewer::box() const { return getLocalBox().reduced (16.0f); }

Box SampleViewer::overviewArea() const
{
    const auto r = box().reduced (20.0f, 0.0f);
    return { r.x, r.y + headH + 18, r.w, box().h < 600.0f ? 70.0f : overviewH };   // (JungBass's window is lower)
}

Box SampleViewer::zoneArea() const
{
    const auto o = overviewArea();
    return { o.x, o.getBottom() + gapY + 22, o.w, box().h < 600.0f ? 106.0f : zoneViewH };
}

Box SampleViewer::toolArea() const
{
    const auto z = zoneArea();
    return { z.x, z.getBottom() + 6, z.w, toolH };
}

Box SampleViewer::detailArea() const
{
    const auto t = toolArea();
    const float top = t.getBottom() + gapY + 18;
    return { t.x, top, t.w, box().getBottom() - 12 - top };
}

Box SampleViewer::mapCell (int note, bool held) const
{
    const auto a = detailArea();
    const int n = mapHigh - mapLow + 1;
    const float w = (a.w - mapLabelW) / (float) n;
    const int row = (tagged() && held) ? 1 : 0;
    const float x0 = a.x + mapLabelW + std::round ((float) (note - mapLow) * w);
    const float x1 = a.x + mapLabelW + std::round ((float) (note - mapLow + 1) * w);
    return { x0, a.y + (float) row * (mapRowH + 4), x1 - x0 - 2, mapRowH };
}

Box SampleViewer::sliceCell (int z) const
{
    const auto a = detailArea();
    const int cols = 8;
    const float w = std::floor (a.w / (float) cols);
    return { a.x + (float) (z % cols) * w, a.y + (float) (z / cols) * 38, w - 4, 34 };
}

void SampleViewer::resized()
{
    const auto r = box();
    float x = r.getRight() - 20;
    auto place = [&] (kit::Component& c, float w) { x -= w; c.setBounds (Box { x, r.y + 14, w, 28 }); x -= 6; };
    place (doneButton, 80);
    place (saveAsButton, 92);
    place (saveButton, 64);
    x -= 10;
    place (revertButton, 70);
    place (redoButton, 58);
    place (undoButton, 58);

    const auto t = toolArea();
    float tx = t.x;
    auto tool = [&] (kit::Component& c, float w) { c.setBounds (Box { tx, t.y, w, t.h }); tx += w + 8; };
    if (isBass())
    {
        tool (rootBox, 136);
        tool (centsBox, 136);
    }
    tool (gainBox, 146);
    if (isBass())
    {
        if (kinded())   // 0.89.0
        {
            tool (kindBox, 110);
            tool (heldChoiceBox, 150);
        }
        else
            tool (tagBox, 120);
        tool (detectButton, 70);
    }
    tool (splitButton, 64);
    tool (deleteButton, 70);
    float rx = t.getRight();
    auto right = [&] (kit::Component& c, float w) { rx -= w; c.setBounds (Box { rx, t.y, w, t.h }); rx -= 8; };
    right (heldButton, 110);
    right (reachBox, 130);
}

//==============================================================================
// Drawing

Color SampleViewer::zoneColour (const Zone& z) const
{
    if (isBass())
        return z.tag == 1 ? heldTint : z.tag == 0 ? shortTint : colours::bass;
    return colours::voice (slot);
}

void SampleViewer::drawWave (Painter& g, Box r, int from, int to, Color colour) const
{
    const int columns = (int) r.w;
    if (to <= from || columns <= 0)
        return;
    const float mid = std::floor (r.getCentreY()), half = r.h * 0.5f - 2.0f;
    // Each pixel column spans the lowest and highest sample under it. 1.1.2: drawn as ONE outline (the columns' tops
    // left to right, their bottoms back), one fill instead of a rectangle per column.
    std::vector<float> tops ((size_t) columns), bottoms ((size_t) columns);
    for (int x = 0; x < columns; ++x)
    {
        const int a = from + (int) ((int64_t) (to - from) * x / columns);
        const int b = std::max (a + 1, from + (int) ((int64_t) (to - from) * (x + 1) / columns));
        float lo = 0.0f, hi = 0.0f;
        for (int i = std::max (0, a); i < std::min (b, to); ++i)
        {
            lo = std::min (lo, mono[(size_t) i]);
            hi = std::max (hi, mono[(size_t) i]);
        }
        tops[(size_t) x] = mid - hi * half - 0.5f;
        bottoms[(size_t) x] = mid - lo * half + 0.5f;
    }
    kit::PathBuilder wave;
    wave.moveTo ({ r.x, tops[0] });
    for (int x = 0; x < columns; ++x)
    {
        wave.lineTo ({ r.x + (float) x, tops[(size_t) x] });
        wave.lineTo ({ r.x + (float) x + 1.0f, tops[(size_t) x] });
    }
    for (int x = columns - 1; x >= 0; --x)
    {
        wave.lineTo ({ r.x + (float) x + 1.0f, bottoms[(size_t) x] });
        wave.lineTo ({ r.x + (float) x, bottoms[(size_t) x] });
    }
    wave.close();
    g.setColour (colour);
    g.fillPath (wave);
}

void SampleViewer::paint (Painter& g)
{
    g.fillAll (colours::black.withAlpha (0.6f));
    const auto r = box();
    g.setColour (colours::panel);
    g.fillRoundedRect (r, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRect (r.reduced (0.5f), 8.0f, 1.0f);
    if (source == nullptr)
        return;
    const auto& d = *source;
    const auto accentColour = isBass() ? colours::bass : colours::voice (slot);
    const float textW = undoButton.getX() - r.x - 30;

    // Header
    g.setColour (accentColour);
    g.setFont (font (16.0f, true));
    g.drawText ("SAMPLE ZONES  -  " + title, Box { r.x + 20, r.y + 12, textW, 22 });
    g.setColour (hasUnsavedEdits() ? colours::accent : colours::dimText);
    g.setFont (font (12.5f));
    g.drawText (subtitle + "  -  " + infoLine, Box { r.x + 20, r.y + 36, textW, 18 });

    // Overview: every zone
    const auto o = overviewArea();
    g.setColour (colours::text);
    g.setFont (font (12.0f, true));
    g.drawText ("THE WHOLE FILE", Box { o.x, o.y - 18, 160, 16 });
    g.setColour (colours::dimText);
    g.setFont (font (12.0f));
    g.drawText (isBass() && context.engine.bassOnly ? "Keys play the bass as they do outside this page: E1 is the low E string (41 Hz). Click a zone to hear it."
                 : isBass() ? "Keys play the bass as Logic names them: its E1 key plays E1 here (41 Hz, the lowest string). Click a zone to hear it."
                         : "Keys play the slices: C1 (MIDI 36) slice 1, C#1 slice 2, ... Click a slice to hear it.",
                Box { o.x + 160, o.y - 18, o.w - 160, 16 });
    g.setColour (colours::control);
    g.fillRect (o);
    const auto oxOf = [&] (int frame) { return o.x + std::floor ((float) ((double) frame * o.w / std::max (1, d.numFrames))); };
    for (size_t i = 0; i < zones.size(); ++i)   // parts of the file no zone plays stay dark
    {
        const auto& z = zones[i];
        const float x0 = oxOf (z.start), x1 = std::max (x0 + 1, oxOf (z.end));
        g.setColour (zoneColour (z).withAlpha ((int) i == selected ? 0.32f : (i % 2 == 0 ? 0.12f : 0.2f)));
        g.fillRect (Box { x0, o.y, x1 - x0, o.h });
        g.setColour (colours::panelEdge);
        g.drawVerticalLine (x0, o.y, o.getBottom());
    }
    drawWave (g, o, 0, d.numFrames, colours::text.withAlpha (0.7f));
    g.setFont (font (11.0f, true));
    for (size_t i = 0; i < zones.size(); ++i)
    {
        const float x0 = oxOf (zones[i].start), x1 = oxOf (zones[i].end);
        if (x1 - x0 >= 14)
        {
            g.setColour ((int) i == selected ? colours::text : colours::dimText);
            g.drawText (std::to_string (i + 1), Box { x0 + 1, o.y + 2, x1 - x0 - 2, 14 }, kit::Align::centred);
        }
    }

    if (! zones.empty())
    {
        const auto& z = zones[(size_t) selected];
        const auto& e = state.zones[(size_t) selected];
        g.setColour (colours::accent);
        g.drawRect (Box { oxOf (z.start), o.y, std::max (2.0f, oxOf (z.end) - oxOf (z.start)), o.h }.reduced (1.0f), 2.0f);

        // The selected zone, with a little of the file around it
        const auto za = zoneArea();
        const std::string head = (isBass() ? "ZONE " : "SLICE ") + std::to_string (selected + 1) + " OF " + std::to_string (zones.size());
        std::string line;
        if (isBass())
        {
            line += "root " + noteName (z.root);
            if (e.cents != 0.0f)
                line += " " + signedText ((int) e.cents) + " c";
            if (z.kind != zonekind::none)   // 0.89.0
            {
                line += std::string ("  -  ") + zonekind::nameOf (z.kind);
                if (z.kind == zonekind::chord && z.chord[0] >= 0)
                    line += " " + noteName (z.chord[0]) + "+" + noteName (z.chord[1]);
                line += zonekind::isSpecial (z.kind) ? " (only where a Groove note asks for it)"
                                                     : z.tag == 1 ? " (held notes)" : z.kind == zonekind::shortNote ? " (short notes)" : " (not the held choice)";
            }
            else if (z.tag >= 0)
                line += std::string ("  -  ") + (z.tag == 1 ? "a take for held notes (a beat or more)" : "a take for short notes");
            line += "  -  ";
        }
        line += seconds (z.start, d.sampleRate) + " to " + seconds (z.end, d.sampleRate) + " (" + millis (z.end - z.start, d.sampleRate)
                + ")  -  peak " + dbText (z.peakDb) + ", RMS " + dbText (z.rmsDb)
                + "      drag a handle to trim; click inside for the split point";
        g.setColour (colours::text);
        g.setFont (font (12.0f, true));
        g.drawText (head, Box { za.x, za.y - 20, 130, 16 });
        g.setColour (colours::dimText);
        g.setFont (font (12.5f));
        g.drawText (line, Box { za.x + 130, za.y - 20, za.w - 130, 16 });
        g.setColour (colours::control);
        g.fillRect (za);
        g.setColour (colours::panelEdge);
        g.drawHorizontalLine (std::floor (za.getCentreY()), za.x, za.getRight());
        const float x0 = std::clamp (xOf (z.start), za.x, za.getRight()), x1 = std::clamp (xOf (z.end), za.x, za.getRight());
        drawWave (g, za, viewFrom, viewTo, colours::dimText.withAlpha (0.35f));   // the file around it
        g.save();
        g.clipTo (Box { x0, za.y, std::max (1.0f, x1 - x0), za.h });
        drawWave (g, za, viewFrom, viewTo, zoneColour (z));
        g.restore();
        for (int frame : { z.start, z.end })
        {
            const float x = xOf (frame);
            if (x < za.x - 1 || x > za.getRight() + 1)
                continue;
            g.setColour (colours::accent);
            g.fillRect (Box { x - 1, za.y, 2, za.h });
            g.fillRect (Box { frame == z.start ? x : x - 8, za.y, 8, 14 });
        }
        if (cursor >= 0)
        {
            g.setColour (colours::text);
            const float x = xOf (cursor);
            for (float y = za.y; y < za.getBottom(); y += 6)
                g.drawVerticalLine (x, y, std::min (za.getBottom(), y + 3));
        }
    }

    if (isBass())
        drawMap (g);
    else
        drawSlices (g);
}

void SampleViewer::drawMap (Painter& g) const
{
    static const char* kindLetters[] { "L", "S", "V", "F", "R", "Sl", "H", "C" };   // 0.89.0
    const auto a = detailArea();
    const bool tags = tagged();
    g.setColour (colours::text);
    g.setFont (font (12.0f, true));
    g.drawText ("WHICH ZONE EACH NOTE PLAYS", Box { a.x, a.y - 18, 300, 16 });
    g.setColour (colours::dimText);
    g.setFont (font (12.0f));
    g.drawText ("zone number, and how many semitones it is pitched to reach the note (green: none or little, amber: 3-5, red: 6 or more)",
                Box { a.x + 230, a.y - 18, a.w - 230, 16 });

    for (int row = 0; row < (tags ? 2 : 1); ++row)
    {
        const bool held = row == 1;
        const auto first = mapCell (mapLow, held);
        g.setColour (row == 0 && tags ? shortTint : row == 1 ? heldTint : colours::text);
        g.setFont (font (11.5f, true));
        {
            // the row's label, centred on the row's height (one or two lines)
            const std::string label = tags ? (held ? "HELD NOTES\n(a beat or more)" : "SHORT NOTES") : "EVERY NOTE";
            const float lines = held && tags ? 2.0f : 1.0f, lineH = 14.5f;
            g.drawWrapped (label, Box { a.x, first.y + (mapRowH - lines * lineH) * 0.5f, mapLabelW - 6, lines * lineH });
        }
        for (int n = mapLow; n <= mapHigh; ++n)
        {
            const auto c = mapCell (n, held);
            const auto e = mapFor (n, held);
            const int s = std::abs (e.shift);
            const Color fill = colours::argb (s <= 2 ? 0xff3f7f4a : s <= 5 ? 0xff8a6a2a : 0xff8a3a32);
            const bool isSelected = e.zone == selected;
            g.setColour (fill.withAlpha (isSelected ? 1.0f : n < 28 ? 0.3f : 0.75f));   // below E1: never played by a bass line
            g.fillRect (c);
            if (isSelected)
            {
                g.setColour (colours::accent);
                g.drawRect (c.reduced (1.0f), 2.0f);
            }
            g.setColour (colours::text);
            g.setFont (font (11.5f, true));
            const std::string top = std::to_string (e.zone + 1) + (e.alternatives > 1 ? "*" : "")
                                    + (e.kind >= 0 && e.kind < zonekind::count ? std::string (" ") + kindLetters[e.kind] : std::string());
            g.drawText (top, c.withHeight (std::floor (c.h / 2)).translated (0, 3), kit::Align::centred);
            g.setFont (font (11.0f));
            g.drawText (e.shift == 0 ? std::string ("0") : signedText (e.shift),
                        c.withTrimmedTop (std::floor (c.h / 2)).translated (0, -3), kit::Align::centred);
        }
    }
    const auto last = mapCell (mapLow, tags);
    g.setFont (font (11.0f));
    for (int n = mapLow; n <= mapHigh; ++n)
    {
        const auto c = mapCell (n, tags);
        g.setColour (n % 12 == 0 || n == 28 ? colours::text : colours::dimText);
        if (! isBlackKey (n))
            g.drawText (noteName (n), Box { c.x - 4, last.getBottom() + 3, c.w + 8, 14 }, kit::Align::centred);
    }
    std::string foot = "* takes turns with an equal take    E1 = 41 Hz, the bass's lowest string: the bass lines play E1 and up";
    if (tags)
        foot += "    a note goes up to " + fixed (state.reach > 0.0f ? state.reach : BassVoice::maxExtraShift, 0)
                + " semitones farther for a take of its kind";
    g.setColour (colours::dimText);
    g.drawText (foot, Box { a.x + mapLabelW, last.getBottom() + 20, a.w - mapLabelW, 14 });
}

void SampleViewer::drawSlices (Painter& g) const
{
    const auto a = detailArea();
    const auto& d = *source;
    g.setColour (colours::text);
    g.setFont (font (12.0f, true));
    g.drawText ("SLICES (a pattern step picks one by number; the SLICES and SLICE controls pick them for single hits)",
                Box { a.x, a.y - 18, a.w, 16 });
    for (size_t i = 0; i < zones.size() && i < 32; ++i)
    {
        const auto c = sliceCell ((int) i);
        const auto& z = zones[i];
        g.setColour ((int) i == selected ? colours::voice (slot).withAlpha (0.35f) : colours::control);
        g.fillRoundedRect (c, 4.0f);
        if ((int) i == selected)
        {
            g.setColour (colours::accent);
            g.drawRoundedRect (c.reduced (1.0f), 4.0f, 2.0f);
        }
        g.setColour (colours::text);
        g.setFont (font (12.0f, true));
        g.drawText (std::to_string (i + 1), Box { c.x + 6, c.y + 2, 24, 30 });
        g.setColour (colours::dimText);
        g.setFont (font (11.0f));
        g.drawText (seconds (z.start, d.sampleRate) + ", " + millis (z.end - z.start, d.sampleRate), Box { c.x + 28, c.y + 2, c.w - 32, 15 });
        g.drawText ("peak " + dbText (z.peakDb), Box { c.x + 28, c.y + 17, c.w - 32, 15 });
    }
    if (zones.size() > 32)
    {
        g.setColour (colours::dimText);
        g.drawText ("(+ " + std::to_string (zones.size() - 32) + " more)", Box { a.x, sliceCell (31).getBottom() + 4, 200, 14 });
    }
}

//==============================================================================
// Mouse and keys

void SampleViewer::mouseMove (const kit::Mouse& m)
{
    bool now = false;
    if (zoneArea().contains (m.position) && ! state.zones.empty())
    {
        const auto& z = state.zones[(size_t) selected];
        now = std::abs (m.x() - xOf (z.start)) <= handleGrab || std::abs (m.x() - xOf (z.end)) <= handleGrab;
    }
    if (now != onHandle)
    {
        onHandle = now;
        setMouseCursor (now ? eacp::Graphics::MouseCursor::ResizeLeftRight : eacp::Graphics::MouseCursor::Default);
    }
}

void SampleViewer::mouseDown (const kit::Mouse& m)
{
    const auto pos = m.position;
    if (! box().contains (pos))
    {
        requestClose();   // a click on the backdrop
        return;
    }
    if (source == nullptr || state.zones.empty())
        return;
    auto& engine = context.engine;
    const auto o = overviewArea();
    if (o.contains (pos))
    {
        const int frame = (int) ((double) (pos.x - o.x) * source->numFrames / std::max (1.0f, o.w));
        for (size_t i = 0; i < state.zones.size(); ++i)
            if (frame >= state.zones[i].start && frame < state.zones[i].end)
            {
                selectZone ((int) i);
                engine.previewZone (slot, (int) i);
                break;
            }
        return;
    }
    if (zoneArea().contains (pos))
    {
        const auto& z = state.zones[(size_t) selected];
        if (std::abs (pos.x - xOf (z.start)) <= handleGrab)
            drag = Drag::start;
        else if (std::abs (pos.x - xOf (z.end)) <= handleGrab)
            drag = Drag::end;
        if (drag != Drag::none)
        {
            undoStack.push_back (state);   // the whole drag is one undo step
            redoStack.clear();
            return;
        }
        const int f = frameAt (pos.x);
        cursor = f > z.start && f < z.end ? f : -1;
        syncControls();
        repaint();
        return;
    }
    if (isBass())
    {
        for (int row = 0; row < (tagged() ? 2 : 1); ++row)
            for (int n = mapLow; n <= mapHigh; ++n)
                if (mapCell (n, row == 1).contains (pos))
                {
                    const int z = mapFor (n, row == 1).zone;
                    selectZone (z);
                    engine.previewZone (slot, z);
                }
    }
    else
        for (size_t i = 0; i < zones.size() && i < 32; ++i)
            if (sliceCell ((int) i).contains (pos))
            {
                selectZone ((int) i);
                engine.previewZone (slot, (int) i);
            }
}

void SampleViewer::mouseDrag (const kit::Mouse& m)
{
    if (drag == Drag::none || source == nullptr || undoStack.empty())
        return;
    const int minLen = (int) (0.005 * source->sampleRate);
    const int f = std::clamp (frameAt (m.x()), 0, source->numFrames);
    auto& zs = state.zones;
    auto& z = zs[(size_t) selected];
    const auto before = undoStack.back().zones;   // the zones when the drag began
    const auto& was = before[(size_t) selected];
    if (drag == Drag::start)
    {
        int lo = 0;
        const bool joined = ! isBass() && selected > 0 && before[(size_t) selected - 1].end == was.start;   // drum slices share an edge
        if (joined)
            lo = before[(size_t) selected - 1].start + minLen;
        z.start = std::clamp (f, lo, z.end - minLen);
        if (joined)
            zs[(size_t) selected - 1].end = z.start;
    }
    else
    {
        int hi = source->numFrames;
        const bool joined = ! isBass() && selected + 1 < (int) zs.size() && before[(size_t) selected + 1].start == was.end;
        if (joined)
            hi = before[(size_t) selected + 1].end - minLen;
        z.end = std::clamp (f, z.start + minLen, hi);
        if (joined)
            zs[(size_t) selected + 1].start = z.end;
    }
    changed (false);   // the picture follows; the sound is rendered when the drag ends
}

void SampleViewer::mouseUp (const kit::Mouse&)
{
    if (drag == Drag::none)
        return;
    drag = Drag::none;
    if (! undoStack.empty() && undoStack.back() == state)
        undoStack.pop_back();   // nothing moved
    else
        changed (true);
    updateView();
    repaint();
}

bool SampleViewer::keyPressed (const kit::Key& key)
{
    if (key.key == kit::Key::escape || key.key == kit::Key::returnKey)
    {
        requestClose();
        return true;
    }
    if (key.key == kit::Key::left || key.key == kit::Key::right)
    {
        selectZone (selected + (key.key == kit::Key::left ? -1 : 1));
        return true;
    }
    if (key.key == kit::Key::del || key.key == kit::Key::backspace)
        return deleteSelected();
    if (key.mods.command && key.key == 'z')
    {
        if (key.mods.shift)
            redo();
        else
            undo();
        return true;
    }
    return false;
}
} // namespace jung::window
