#include "SoundsPanel.h"
#include "Dialogs.h"
#include "../Samples/Importer.h"
#include "../Samples/ZoneEdit.h"
#include "../Text.h"

#include <algorithm>
#include <cmath>
#include <eacp/Core/App/App.h>

namespace jung::window
{
namespace
{
    constexpr float cardTop = 104.0f, cardX = 36.0f, cardW = 248.0f, cardH = 67.0f;
    constexpr float rowTop = 126.0f, rowPitch = 74.0f, rowH = 66.0f, cellX = 418.0f, cellRight = 1225.0f, addW = 34.0f;
    constexpr float knobY = 522.0f, menuY = 614.0f;
    constexpr float longest = 3000.0f;   // DECAY at its top = the whole recording
    constexpr int slicesPerLine = 8;

    struct RowName { const char *name, *hits; };
    constexpr RowName rowNames[] { { "Hard", "X  accents" }, { "Medium", "x  normal" }, { "Soft", "o  soft" }, { "Ghost", "g  ghosted" } };

    // The PLAYED BY PATTERNS menu: a part, or the second drum some parts ask for by slice
    struct PartItem { int item, part, from; float above; const char* text; };
    constexpr PartItem partItems[] { { 1, -1, 0, 0.0f, "Nothing" }, { 2, 0, 0, 0.0f, "Kick" }, { 3, 1, 0, 0.0f, "Snare" }, { 4, 2, 0, 0.0f, "Closed hi-hat" },
                                     { 5, 3, 0, 0.0f, "Open hi-hat" }, { 6, 3, 1, 2.0f, "Open hi-hat: by foot" }, { 7, 4, 0, 0.0f, "Soft snare" },
                                     { 8, 4, 2, 0.58f, "Soft snare: rimshots" }, { 9, 5, 0, 0.0f, "Tom" }, { 10, 6, 0, 0.0f, "Ride" },
                                     { 11, 7, 0, 0.0f, "Part 8 (floor tom, break...)" },
                                     { 12, 1, 16, 2.0f, "Snare: rolls" }, { 13, 3, 8, 2.0f, "Open hi-hat: half open" }, { 14, 6, 16, 2.0f, "Ride: bell" },
                                     { 15, 6, 20, 2.0f, "Ride: crash" }, { 16, 6, 26, 2.0f, "Ride: splash" } };   // (patterns ask for these by slice)
    const PartItem& partOf (const Sound& s)
    {
        for (const auto& p : partItems)
            if (p.part == s.part && p.from == s.from)
                return p;
        for (const auto& p : partItems)   // (another kit's numbers)
            if (p.part == s.part && (p.from > 0) == (s.from > 0))
                return p;
        return partItems[0];
    }

    std::string number (double v, int decimals) { return text::fixed (v, decimals); }
    std::string recordingsText (size_t n) { return std::to_string (n) + (n == 1 ? " recording" : " recordings"); }

    void drawPan (Painter& g, float x, float y, float pan, Color hue)   // where the sound sits, left to right
    {
        g.setColour (colours::dimText);
        g.setFont (font (11.0f));
        g.drawText ("L", Box { x - 12.0f, y - 7.0f, 8.0f, 14.0f }, kit::Align::left, false);
        g.drawText ("R", Box { x + 53.0f, y - 7.0f, 10.0f, 14.0f }, kit::Align::left, false);
        g.setColour (colours::argb (0xff080808));
        g.fillRoundedRect (Box { x, y - 2.5f, 48.0f, 5.0f }, 2.5f);
        g.setColour (colours::panelEdge);
        g.drawRoundedRect (Box { x, y - 2.5f, 48.0f, 5.0f }, 2.5f, 1.0f);
        g.fillRect (Box { x + 23.5f, y - 4.5f, 1.0f, 9.0f });
        g.setColour (hue);
        g.fillRoundedRect (Box { x + 24.0f + pan * 21.0f - 3.0f, y - 5.0f, 6.0f, 10.0f }, 1.5f);
    }

    bool audioFile (const std::string& path)
    {
        const auto ext = text::lower (platform::utf8 (platform::u8path (path).extension()));
        return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac";
    }
}

//==============================================================================
// NumberKnob

NumberKnob::NumberKnob (std::string text, float lowest, float highest, float usual, bool twoSided, float middle)
    : caption (std::move (text)), low (lowest), high (highest), normal (usual), bipolar (twoSided)
{
    if (middle > lowest && middle < highest)
        skew = std::log (0.5f) / std::log ((middle - lowest) / (highest - lowest));
}

float NumberKnob::toPosition (float v) const { return std::pow (std::clamp ((v - low) / (high - low), 0.0f, 1.0f), skew); }
float NumberKnob::fromPosition (float p) const { return low + (high - low) * std::pow (std::clamp (p, 0.0f, 1.0f), 1.0f / skew); }

void NumberKnob::paint (Painter& g)
{
    drawKnob (g, Box { 0.0f, 0.0f, getWidth(), 48.0f }, toPosition (value), bipolar, isEnabled());
    g.setFont (font (11.5f));
    g.setColour (colours::dimText);
    g.drawText (caption, Box { -6.0f, 48.0f, getWidth() + 12.0f, 15.0f }, kit::Align::centred, false);
    g.setColour (dragging ? colours::white : colours::text);
    g.drawText (textOf ? textOf (value) : number (value, 1), Box { -6.0f, 62.0f, getWidth() + 12.0f, 15.0f }, kit::Align::centred, false);
}

void NumberKnob::change (float v)
{
    v = std::clamp (v, low, high);
    if (v == value)
        return;
    if (! moved && onStart)
        onStart();
    moved = true;
    value = v;
    repaint();
    if (onChange)
        onChange (value);
}

void NumberKnob::mouseDown (const kit::Mouse&)
{
    dragging = true;
    moved = false;
    startPosition = toPosition (value);
    repaint();
}

void NumberKnob::mouseDrag (const kit::Mouse& m)
{
    if (dragging)
        change (fromPosition (startPosition + (m.distanceFromDragStartX() - m.distanceFromDragStartY()) * (m.mods.shift ? 0.1f : 1.0f) / 250.0f));
}

void NumberKnob::mouseUp (const kit::Mouse&)
{
    dragging = false;
    repaint();
}

void NumberKnob::mouseDoubleClick (const kit::Mouse&)
{
    moved = false;
    change (normal);
}

void NumberKnob::dragBy (float pixels)
{
    moved = false;
    change (fromPosition (toPosition (value) + pixels / 250.0f));
}

//==============================================================================
// SoundsPanel

SoundsPanel::SoundsPanel (Context& c) : context (c)
{
    setWantsKeyboardFocus (true);
    auto make = [this] (int i, const char* caption, float low, float high, float normal, bool bipolar, float middle, const char* tip,
                        std::function<std::string (float)> text, void (*apply) (SoundSettings&, float))
    {
        auto k = std::make_unique<NumberKnob> (caption, low, high, normal, bipolar, middle);
        k->textOf = std::move (text);
        k->setTooltip (tip);
        k->onStart = [this] { undoStack.push_back (context.engine.getSounds()); redoStack.clear(); };
        k->onChange = [this, apply] (float v)
        {
            auto list = context.engine.getSounds();
            if (selected < 0 || selected >= (int) list.size())
                return;
            apply (list[(size_t) selected].settings, v);
            context.engine.setSounds (std::move (list));
            undoButton.setEnabled (true);
            redoButton.setEnabled (false);
            repaint();
        };
        addAndMakeVisible (*k);
        knobs[(size_t) i] = std::move (k);
    };
    make (0, "LEVEL", -48.0f, 12.0f, 0.0f, false, -12.0f, "This sound's level, added to the voice's LEVEL",
          [] (float v) { return number (v, 1) + " dB"; }, [] (SoundSettings& s, float v) { s.levelDb = std::round (v * 10.0f) / 10.0f; });
    make (1, "PAN", -1.0f, 1.0f, 0.0f, true, 0.0f, "Where this sound sits, left to right, added to the voice's PAN (a tom to the left, the floor tom to the right)",
          [] (float v) { const int p = (int) std::lround (std::abs (v) * 100.0f); return p == 0 ? std::string ("centre") : std::to_string (p) + (v < 0.0f ? " % left" : " % right"); },
          [] (SoundSettings& s, float v) { s.pan = std::abs (v) < 0.01f ? 0.0f : std::round (v * 100.0f) / 100.0f; });
    make (2, "TUNE", -24.0f, 24.0f, 0.0f, true, 0.0f, "This sound's tuning in half steps, added to the voice's TUNE",
          [] (float v) { return number (v, 1) + " st"; }, [] (SoundSettings& s, float v) { s.tuneSemis = std::round (v * 10.0f) / 10.0f; });
    make (3, "DECAY", 20.0f, longest, longest, false, 400.0f, "How long it rings; at the top the whole recording",
          [] (float v) { return v >= longest - 5.0f ? std::string ("full") : std::to_string ((int) std::lround (v)) + " ms"; },
          [] (SoundSettings& s, float v) { s.decayMs = v >= longest - 5.0f ? 0.0f : v; });
    make (4, "LO-PASS", 100.0f, 20000.0f, 20000.0f, false, 2000.0f, "Takes the top off this sound. In many kits it opens the harder a hit is: this is where a soft one begins",
          [] (float v) { return v >= 19900.0f ? std::string ("open") : v >= 1000.0f ? number (v / 1000.0, 1) + " kHz" : std::to_string ((int) std::lround (v)) + " Hz"; },
          [] (SoundSettings& s, float v) { s.lowPassHz = v >= 19900.0f ? 20000.0f : v; });
    make (5, "VELOCITY", 0.0f, 1.0f, 0.7f, false, 0.0f, "How much quieter a ghosted hit is than a full one",
          [] (float v) { return std::to_string ((int) std::lround (-20.0 * std::log10 (std::max (0.01, 1.0 - v * (1.0 - 0.35 * 0.35))))) + " dB"; },
          [] (SoundSettings& s, float v) { s.velSens = v; });
    make (6, "HUMANIZE", 0.0f, 50.0f, 0.0f, false, 0.0f, "Every hit a little higher or lower, as real ones are",
          [] (float v) { const int n = (int) std::lround (v); return n == 0 ? std::string ("off") : std::to_string (n) + " cents"; },
          [] (SoundSettings& s, float v) { s.humanCents = v < 0.5f ? 0.0f : v; });

    for (const auto& p : partItems)
        partBox.addItem (p.text, p.item);
    partBox.setTooltip ("Which of the patterns' drums plays this sound. A sound that played it before gives it up");
    partBox.onChange = [this]
    {
        for (const auto& p : partItems)
            if (p.item == partBox.getSelectedId())
                edit ([&] (std::vector<Sound>& list)
                {
                    for (auto& s : list)
                        if (p.part >= 0 && s.part == p.part && &partOf (s) == &p)
                        {
                            s.part = -1;
                            s.from = 0;
                            s.above = 0.0f;
                        }
                    auto& s = list[(size_t) selected];
                    s.part = p.part;
                    s.from = p.from;
                    s.above = p.above;
                });
    };
    kindBox.addItem ("No key", 1);
    for (size_t i = 0; i < soundKinds().size(); ++i)
    {
        const auto& k = soundKinds()[i];
        kindBox.addItem (std::string (k.name) + (k.keys[0] != 0 ? std::string ("  (") + k.keys + ")" : std::string()), (int) i + 2);
    }
    kindBox.setTooltip ("What this sound is: in NOTES mode the keys of that drum play it. Any other key can have it too: choose it for the key there");
    kindBox.onChange = [this]
    {
        const int i = kindBox.getSelectedId() - 2;
        edit ([&] (std::vector<Sound>& list) { list[(size_t) selected].kind = i >= 0 ? soundKinds()[(size_t) i].id : ""; });
    };
    stopsBox.addItem ("its drum's last sound", 1);
    stopsBox.addItem ("this sound only", 2);
    stopsBox.addItem ("every sound in this voice", 3);
    stopsBox.setTooltip ("A drum has one sound at a time: a snare's ghosts and rimshots are the snare, a ride's bell is the ride; the two toms are two drums. The sound before fades away under the new hit. A hi-hat ends every sound in its voice at once");
    stopsBox.onChange = [this]
    {
        edit ([&] (std::vector<Sound>& list) { list[(size_t) selected].stops = (SoundStops) (stopsBox.getSelectedId() - 1); });
    };
    for (auto* b : std::initializer_list<kit::ComboBox*> { &partBox, &kindBox, &stopsBox })
        addAndMakeVisible (*b);

    undoButton.onClick = [this] { undo(); };
    redoButton.onClick = [this] { redo(); };
    revertButton.onClick = [this] { revert(); };
    revertButton.setTooltip ("Back to how the sounds were when this page opened");
    shareButton.onClick = [this] { if (onShare) onShare(); };
    shareButton.setTooltip ("Take the kit, with its own samples, to another computer");
    saveButton.onClick = [this] { if (onSaveKit) onSaveKit(); };
    saveButton.setTooltip ("Save the whole kit, its sounds included, as a user kit");
    doneButton.onClick = [this] { close(); };
    addButton.onClick = [this] { showAddMenu(); };
    addButton.setTooltip ("Another kind of sample in this voice: from the library, a file, or another voice");
    moveButton.onClick = [this] { showMoveMenu(); };
    moveButton.setTooltip ("This sound into another voice: its own LEVEL, OUTPUT and filter");
    removeButton.onClick = [this] { removeSelected(); };
    for (auto* b : { &undoButton, &redoButton, &revertButton, &shareButton, &saveButton, &doneButton, &addButton, &moveButton, &removeButton })
    {
        styleButton (*b);
        addAndMakeVisible (*b);
    }
}

Sound SoundsPanel::current() const
{
    const auto list = context.engine.getSounds();
    return selected >= 0 && selected < (int) list.size() ? list[(size_t) selected] : Sound {};
}

bool SoundsPanel::open (int newVoice)
{
    const auto mine = context.engine.soundsOfVoice (newVoice);
    if (mine.empty())
        return false;
    voice = newVoice;
    selected = mine.front();
    chosen = 0;
    opened = context.engine.getSounds();
    undoStack.clear();
    redoStack.clear();
    madeHere.clear();
    sampleShown.clear();
    lastHits = context.live.soundTriggers;
    lights.fill (0.0f);
    refresh();
    startTimerHz (30);
    setVisible (true);
    toFront();
    grabKeyboardFocus();
    resized();
    return true;
}

void SoundsPanel::close()
{
    stopTimer();
    setVisible (false);
    // The samples made on the way that nothing uses: the files this page wrote itself, moved to the Trash
    const auto list = context.engine.getSounds();
    bool gone = false;
    for (const auto& id : madeHere)
        if (std::none_of (list.begin(), list.end(), [&] (const Sound& s) { return s.sample == id; }))
            if (const auto info = context.engine.getLibrary().find (id))
                gone = platform::moveToTrash (info->file) || gone;
    madeHere.clear();
    if (gone)
        context.engine.rescanUserSamples();
    sample.reset();
    if (onClosed)
        onClosed();
}

//==============================================================================

void SoundsPanel::set (std::vector<Sound> list)
{
    context.engine.setSounds (std::move (list));
    auto mine = own();
    if (mine.empty())   // (undo of a move: the voice this page was about has none left)
    {
        const auto now = context.engine.getSounds();
        if (now.empty())
        {
            close();
            return;
        }
        voice = now.front().voice;
        mine = own();
    }
    if (std::find (mine.begin(), mine.end(), selected) == mine.end())
        selected = mine.front();
    refresh();
}

void SoundsPanel::edit (const std::function<void (std::vector<Sound>&)>& change)
{
    auto list = context.engine.getSounds();
    const auto before = list;
    if (selected < 0 || selected >= (int) list.size())
        return;
    change (list);
    if (list == before)
        return;
    undoStack.push_back (before);
    if (undoStack.size() > 200)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
    set (std::move (list));
}

void SoundsPanel::undo()
{
    if (undoStack.empty())
        return;
    redoStack.push_back (context.engine.getSounds());
    auto list = std::move (undoStack.back());
    undoStack.pop_back();
    set (std::move (list));
}

void SoundsPanel::redo()
{
    if (redoStack.empty())
        return;
    undoStack.push_back (context.engine.getSounds());
    auto list = std::move (redoStack.back());
    redoStack.pop_back();
    set (std::move (list));
}

void SoundsPanel::revert()
{
    if (context.engine.getSounds() == opened)
        return;
    undoStack.push_back (context.engine.getSounds());
    redoStack.clear();
    set (opened);
}

void SoundsPanel::select (int sound)
{
    if (sound == selected)
        return;
    selected = sound;
    chosen = 0;
    refresh();
}

bool SoundsPanel::addSound (const std::string& id)
{
    auto& e = context.engine;
    if (! e.getLibrary().find (id) || (int) e.getSounds().size() >= maxSounds)
        return false;
    edit ([&] (std::vector<Sound>& list)
    {
        auto s = makeSound (id, voice);
        s.settings.levelDb = list[(size_t) selected].settings.levelDb;   // about as loud as its neighbour
        list.push_back (s);
        selected = (int) list.size() - 1;
    });
    chosen = 0;
    refresh();
    return true;
}

bool SoundsPanel::takeFromVoice (int other)
{
    auto& e = context.engine;
    if (other == voice)
        return false;
    if (! e.voiceHasSounds (other) && ! e.giveVoiceSounds (other))   // (its own sample, with its settings)
        return false;
    edit ([&] (std::vector<Sound>& list)
    {
        for (size_t k = 0; k < list.size(); ++k)
            if (list[k].voice == other)
            {
                list[k].voice = voice;
                selected = (int) k;
            }
    });
    return true;
}

void SoundsPanel::moveTo (int other)
{
    auto& e = context.engine;
    if (other == voice || other < 0 || other >= numVoices)
        return;
    if (! e.voiceHasSounds (other) && ! e.getSamples().getSampleId (other).empty())
        e.giveVoiceSounds (other);   // what plays there stays, as its first sound
    context.setRealOnce (voiceParamKey (other, id::mode), (float) (int) VoiceMode::sample);
    edit ([&] (std::vector<Sound>& list) { list[(size_t) selected].voice = other; });
    voice = other;
    refresh();
}

void SoundsPanel::removeSelected()
{
    if (own().size() == 1)
    {
        context.engine.takeVoiceSounds (voice);
        close();
        return;
    }
    edit ([&] (std::vector<Sound>& list) { list.erase (list.begin() + selected); });
}

//==============================================================================
// Recordings

void SoundsPanel::loadPicture()
{
    const auto id = current().sample;
    if (id == sampleShown && sample != nullptr)
        return;
    sampleShown = id;
    sample.reset();
    shown.clear();
    shapes.clear();
    std::string error;
    if (const auto info = context.engine.getLibrary().find (id))
        sample = SampleManager::load (*info, error);   // our own copy: the audio thread's is never touched
    if (sample == nullptr)
        return;
    shown = recordings::of (*sample);
    byStrength = ! sample->strengths.empty() || shown.size() == 1;
    if (byStrength)
        std::stable_sort (shown.begin(), shown.end(), [] (const auto& a, const auto& b) { return a.row < b.row; });
    float top = 1.0e-6f;
    for (const auto& r : shown)
    {
        const int longestShown = std::min (r.end - r.start, (int) (1.2 * sample->sampleRate));
        std::vector<float> shape (158, 0.0f);
        for (size_t x = 0; x < shape.size(); ++x)
        {
            const int a = r.start + (int) ((long long) longestShown * (long long) x / (long long) shape.size()),
                      b = std::max (a + 1, r.start + (int) ((long long) longestShown * (long long) (x + 1) / (long long) shape.size()));
            for (int i = a; i < b && i < sample->numFrames; ++i)
                shape[x] = std::max (shape[x], std::abs (sample->channels[0][(size_t) i]));
            shape[x] *= sample->strengths.empty() ? 1.0f : 0.35f + 0.65f * recordings::strengths[r.row];   // (each is as loud in the file)
            top = std::max (top, shape[x]);
        }
        shapes.push_back (std::move (shape));
    }
    for (auto& s : shapes)
        for (auto& v : s)
            v /= top;
}

bool SoundsPanel::replaceSample (std::unique_ptr<SampleData> data, std::string& error)
{
    if (data == nullptr || selected < 0)
        return false;
    auto& e = context.engine;
    const auto root = e.getLibrary().getUserRoot();
    auto base = current().name;
    const auto name = uniqueUserSampleName (root, "Sounds", base);
    std::string id;
    if (! writeUserSample (*data, root, "Sounds", name, 0.0, id, error))
        return false;
    e.rescanUserSamples();
    madeHere.push_back (id);
    edit ([&] (std::vector<Sound>& list) { list[(size_t) selected].sample = id; list[(size_t) selected].written = false; });
    return true;
}

bool SoundsPanel::addRecording (const std::filesystem::path& file, int row, std::string& error)
{
    if (sample == nullptr || row < 0 || row >= recordings::numRows || ! byStrength)
    {
        error = "recordings by strength can't be added to this sample";
        return false;
    }
    const int count = (int) shown.size();
    if (count >= 32)
    {
        error = "this sound has 32 recordings already";
        return false;
    }
    if (! replaceSample (recordings::withAdded (*sample, file, recordings::strengths[row], error), error))
        return false;
    chosen = count;   // the new one is the file's last
    repaint();
    hear (selected, chosen);
    return true;
}

bool SoundsPanel::setRecordingRow (int zone, int row)
{
    std::string error;
    return sample != nullptr && replaceSample (recordings::withStrength (*sample, zone, recordings::strengths[std::clamp (row, 0, 3)]), error);
}

bool SoundsPanel::removeRecording (int zone)
{
    std::string error;
    if (sample == nullptr || ! replaceSample (recordings::without (*sample, zone), error))
        return false;
    chosen = 0;
    repaint();
    return true;
}

void SoundsPanel::hear (int sound, int zone)
{
    context.engine.previewZone (JungEngine::slotOfSound (sound), zone);
}

//==============================================================================

void SoundsPanel::refresh()
{
    loadPicture();
    const auto s = current();
    const float values[] { s.settings.levelDb, s.settings.pan, s.settings.tuneSemis, s.settings.decayMs > 0.0f ? s.settings.decayMs : longest,
                           s.settings.lowPassHz, s.settings.velSens, s.settings.humanCents };
    for (int i = 0; i < numKnobs; ++i)
        knobs[(size_t) i]->setValue (values[i]);
    partBox.setSelectedId (partOf (s).item);
    int kind = 1;
    for (size_t i = 0; i < soundKinds().size(); ++i)
        if (s.kind == soundKinds()[i].id)
            kind = (int) i + 2;
    kindBox.setSelectedId (kind);
    stopsBox.setSelectedId ((int) s.stops + 1);
    undoButton.setEnabled (! undoStack.empty());
    redoButton.setEnabled (! redoStack.empty());
    addButton.setEnabled ((int) context.engine.getSounds().size() < maxSounds);
    const bool only = own().size() == 1;
    removeButton.setButtonText (only ? "Back to one sample" : "Remove sound");
    removeButton.setTooltip (only ? "An ordinary voice again, with this sample and its settings" : "Takes this sound out of the voice (Undo brings it back)");
    resized();
    repaint();
}

void SoundsPanel::timerCallback()
{
    const auto& hits = context.live.soundTriggers;
    bool dirty = false;
    for (size_t k = 0; k < hits.size(); ++k)
    {
        const float l = hits[k] != lastHits[k] ? 1.0f : lights[k] * 0.8f;
        lastHits[k] = hits[k];
        dirty = dirty || std::abs (l - lights[k]) > 0.02f;
        lights[k] = l < 0.03f ? 0.0f : l;
    }
    if (current().sample != sampleShown || (selected >= 0 && context.engine.soundsOfVoice (voice).empty()))   // another preset, the sample editor
    {
        if (own().empty())
        {
            close();
            return;
        }
        if (const auto mine = own(); std::find (mine.begin(), mine.end(), selected) == mine.end())
            selected = mine.front();
        refresh();
    }
    else if (dirty)
        repaint();
}

//==============================================================================
// Places

float SoundsPanel::cardPitch() const
{
    const float room = card().getBottom() - 20.0f - 34.0f - 9.0f - cardTop;
    return std::min (76.0f, room / (float) std::max<size_t> (1, own().size()));
}

Box SoundsPanel::cardArea (int place) const { return { cardX, cardTop + cardPitch() * (float) place, cardW, std::min (cardH, cardPitch() - 5.0f) }; }

int SoundsPanel::takesIn (int row) const
{
    return (int) std::count_if (shown.begin(), shown.end(), [row] (const auto& r) { return r.row == row; });
}

float SoundsPanel::cellWidth() const
{
    int most = byStrength ? 1 : std::min (slicesPerLine, (int) shown.size());
    if (byStrength)
        for (int r = 0; r < recordings::numRows; ++r)
            most = std::max (most, takesIn (r));
    return std::min (172.0f, (cellRight - cellX - (byStrength ? addW : 0.0f)) / (float) most - 6.0f);
}

Box SoundsPanel::recordingArea (int index) const
{
    const float w = cellWidth();
    if (! byStrength)
        return { cellX + (float) (index % slicesPerLine) * (w + 6.0f), rowTop + (float) (index / slicesPerLine) * rowPitch, w, rowH };
    int take = 0;
    for (int i = 0; i < index; ++i)
        take += shown[(size_t) i].row == shown[(size_t) index].row ? 1 : 0;
    return { cellX + (float) take * (w + 6.0f), rowTop + (float) shown[(size_t) index].row * rowPitch, w, rowH };
}

Box SoundsPanel::addArea (int row) const { return { cellX + (float) takesIn (row) * (cellWidth() + 6.0f), rowTop + (float) row * rowPitch, addW, rowH }; }

int SoundsPanel::rowAt (kit::Point p) const
{
    if (! byStrength || p.x < main().x || p.x > main().getRight())
        return -1;
    const int row = (int) std::floor ((p.y - rowTop) / rowPitch);
    return p.y >= rowTop && row < recordings::numRows ? row : -1;
}

void SoundsPanel::paint (Painter& g)
{
    g.fillAll (colours::black.withAlpha (0.72f));
    const auto r = card();
    g.setColour (colours::panel);
    g.fillRoundedRect (r, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRect (r.reduced (0.5f), 8.0f, 1.0f);

    const auto hue = colours::voice (voice);
    const auto list = context.engine.getSounds();
    const auto mine = own();
    size_t total = 0;
    std::vector<size_t> counts;
    for (const int k : mine)
    {
        const auto info = context.engine.getLibrary().find (list[(size_t) k].sample);
        counts.push_back (info ? std::max<size_t> (1, info->markers.size()) : 0);
        total += counts.back();
    }
    g.setColour (hue);
    g.setFont (font (18.0f, true));
    g.drawText ("SOUNDS  -  VOICE " + std::to_string (voice + 1) + "   " + soundsNameOf (list, voice), Box { 36.0f, 28.0f, 620.0f, 24.0f }, kit::Align::left);
    g.setColour (colours::dimText);
    g.setFont (font (13.0f));
    g.drawText (std::to_string (mine.size()) + (mine.size() == 1 ? " sound, " : " sounds, ") + recordingsText (total)
                    + "  -  the voice's LEVEL, PAN, TUNE, OUTPUT, FILTER and MODULATION stay in the main window",
                Box { 36.0f, 51.0f, 740.0f, 20.0f }, kit::Align::left);

    g.setColour (colours::text);
    g.setFont (font (13.0f, true));
    g.drawText ("SOUNDS IN THIS VOICE", Box { cardX, 83.0f, 180.0f, 18.0f }, kit::Align::left, false);
    g.setColour (colours::dimText);
    g.setFont (font (12.0f));
    g.drawText ("click = hear", Box { cardX + 148.0f, 83.0f, 100.0f, 18.0f }, kit::Align::right, false);
    for (size_t i = 0; i < mine.size(); ++i)
    {
        const auto& s = list[(size_t) mine[i]];
        const auto b = cardArea ((int) i);
        const bool on = mine[i] == selected, small = b.h < 50.0f;
        g.setColour (on ? hue.withAlpha (0.32f) : colours::control);
        g.fillRoundedRect (b, 4.0f);
        g.setColour (on ? colours::accent : colours::panelEdge);
        g.drawRoundedRect (b.reduced (on ? 1.0f : 0.5f), 4.0f, on ? 2.0f : 1.0f);
        g.setColour (hue);
        g.fillRoundedRect (Box { b.x + 8.0f, b.y + 9.0f, 4.0f, b.h - 18.0f }, 2.0f);
        if (const float light = lights[(size_t) mine[i]]; light > 0.0f)
        {
            g.setColour (colours::white.withAlpha (light));
            g.fillRoundedRect (Box { b.x + 8.0f, b.y + 9.0f, 4.0f, b.h - 18.0f }, 2.0f);
        }
        g.setColour (colours::text);
        g.setFont (font (14.0f, true));
        g.drawFittedText (s.name, Box { b.x + 21.0f, b.y + 6.0f, 142.0f, 20.0f }, kit::Align::left, 0.75f);
        g.setColour (colours::dimText);
        g.setFont (font (12.0f));
        g.drawText (counts[i] == 0 ? std::string ("MISSING") : recordingsText (counts[i]), Box { b.getRight() - 90.0f, b.y + 6.0f, 80.0f, 20.0f }, kit::Align::right, false);
        if (small)
            continue;
        g.setColour (s.part >= 0 ? colours::text : colours::dimText);
        g.drawText (std::string ("Patterns:  ") + (s.part >= 0 ? partOf (s).text : "not used"), Box { b.x + 21.0f, b.y + 26.0f, 216.0f, 18.0f }, kit::Align::left);
        g.setColour (colours::dimText);
        const auto* kind = findSoundKind (s.kind);
        const std::string keys = kind != nullptr && kind->keys[0] != 0 ? kind->keys : "none";
        g.drawFittedText ("Keys:  " + keys, Box { b.x + 21.0f, b.y + 43.0f, 140.0f, 18.0f }, kit::Align::left, 0.8f);
        drawPan (g, b.x + 181.0f, b.y + 52.0f, s.settings.pan, hue);
    }

    // The chosen sound
    const auto m = main();
    g.setColour (colours::argb (0xff222628));
    g.fillRoundedRect (m, 5.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRect (m.reduced (0.5f), 5.0f, 1.0f);
    const auto now = current();
    g.setColour (hue);
    g.setFont (font (15.0f, true));
    g.drawText (text::upper (now.name), Box { 326.0f, 96.0f, 380.0f, 22.0f }, kit::Align::left);
    g.setColour (colours::dimText);
    g.setFont (font (12.5f));
    g.drawText (byStrength ? "Click a recording to hear it, double-click to trim it, right-click for more. Drop an audio file on a row to add it."
                           : "Click a part to hear it, double-click to trim it.",
                Box { 560.0f, 97.0f, 665.0f, 20.0f }, kit::Align::right);
    if (byStrength)
        for (int row = 0; row < recordings::numRows; ++row)
        {
            const float y = rowTop + (float) row * rowPitch;
            const bool any = takesIn (row) > 0;
            g.setColour (any ? colours::text : colours::dimText);
            g.setFont (font (14.0f, true));
            g.drawText (rowNames[row].name, Box { 326.0f, y + 15.0f, 88.0f, 20.0f }, kit::Align::left, false);
            g.setColour (colours::dimText);
            g.setFont (font (12.5f));
            g.drawText (rowNames[row].hits, Box { 326.0f, y + 32.0f, 88.0f, 18.0f }, kit::Align::left, false);
            const auto a = addArea (row);
            g.setColour (colours::panelEdge);
            g.drawRoundedRect (a.reduced (0.5f), 4.0f, 1.0f);
            g.setColour (colours::dimText);
            g.setFont (font (17.0f));
            g.drawText ("+", a, kit::Align::centred, false);
        }
    for (size_t i = 0; i < shown.size(); ++i)
    {
        const auto b = recordingArea ((int) i);
        const bool on = shown[i].zone == chosen;
        g.setColour (on ? hue.withAlpha (0.32f) : colours::control);
        g.fillRoundedRect (b, 4.0f);
        g.setColour (on ? colours::accent : colours::panelEdge);
        g.drawRoundedRect (b.reduced (on ? 1.0f : 0.5f), 4.0f, on ? 2.0f : 1.0f);
        g.setColour (on ? hue : colours::argb (0xffcbc0aa));
        kit::PathBuilder wave;
        const auto& shape = shapes[i];
        const float w = b.w - 14.0f, mid = b.y + b.h * 0.5f, tall = b.h * 0.5f - 5.0f;
        const int steps = std::max (8, (int) (w * 1.0f));
        for (int pass = 0; pass < 2; ++pass)
            for (int k = 0; k <= steps; ++k)
            {
                const int at = pass == 0 ? k : steps - k;
                const float v = std::max (0.5f, shape[std::min (shape.size() - 1, (size_t) at * shape.size() / (size_t) steps)] * tall);
                const kit::Point p { b.x + 7.0f + w * (float) at / (float) steps, mid + (pass == 0 ? -v : v) };
                if (pass == 0 && k == 0) wave.moveTo (p); else wave.lineTo (p);
            }
        wave.close();
        g.fillPath (wave);
        int take = 1;
        for (size_t j = 0; j < i; ++j)
            take += shown[j].row == shown[i].row ? 1 : 0;
        g.setColour (on ? colours::text : colours::dimText);
        g.setFont (font (11.5f, true));
        g.drawText (std::to_string (take), Box { b.getRight() - 28.0f, b.y + 3.0f, 21.0f, 14.0f }, kit::Align::right, false);
    }

    g.setColour (colours::panelEdge);
    g.fillRect (Box { 326.0f, 486.0f, 899.0f, 1.0f });
    g.setColour (colours::accent);
    g.setFont (font (14.0f, true));
    g.drawText ("THIS SOUND'S SETTINGS", Box { 326.0f, 494.0f, 200.0f, 20.0f }, kit::Align::left, false);
    g.setColour (colours::dimText);
    g.setFont (font (12.5f));
    g.drawText ("added to the voice's own", Box { 520.0f, 494.0f, 200.0f, 20.0f }, kit::Align::left, false);
    g.drawText ("PLAYED BY PATTERNS AS", Box { 326.0f, menuY, 208.0f, 15.0f }, kit::Align::left, false);
    g.drawText ("KEYS IN NOTES", Box { 552.0f, menuY, 240.0f, 15.0f }, kit::Align::left, false);
    g.drawText ("A NEW HIT OF THIS SOUND STOPS", Box { 790.0f, menuY, 220.0f, 15.0f }, kit::Align::left, false);
    g.drawText (byStrength ? "Hits pick the row by their strength; the recordings in a row take turns." : "The patterns choose the part.",
                Box { 326.0f, 662.0f, 600.0f, 20.0f }, kit::Align::left);
}

void SoundsPanel::resized()
{
    float x = 1243.0f;
    auto top = [&x] (kit::TextButton& b, float w, float space) { x -= w; b.setBounds (Box { x, 31.0f, w, 26.0f }); x -= space; };
    top (doneButton, 78.0f, 9.0f);
    top (saveButton, 82.0f, 8.0f);
    top (shareButton, 69.0f, 18.0f);
    top (revertButton, 68.0f, 8.0f);
    top (redoButton, 56.0f, 8.0f);
    top (undoButton, 56.0f, 0.0f);
    const auto last = cardArea ((int) own().size());
    addButton.setBounds (Box { cardX, last.y, cardW, 30.0f });
    for (int i = 0; i < numKnobs; ++i)
        knobs[(size_t) i]->setBounds (Box { 323.0f + (float) i * 74.0f, knobY, 62.0f, 78.0f });
    partBox.setBounds (Box { 326.0f, menuY + 16.0f, 208.0f, 26.0f });
    kindBox.setBounds (Box { 552.0f, menuY + 16.0f, 220.0f, 26.0f });
    stopsBox.setBounds (Box { 790.0f, menuY + 16.0f, 176.0f, 26.0f });
    moveButton.setBounds (Box { 984.0f, menuY + 16.0f, 112.0f, 26.0f });
    removeButton.setBounds (Box { 1102.0f, menuY + 16.0f, 123.0f, 26.0f });
}

//==============================================================================
// Mouse, keys, files

void SoundsPanel::mouseDown (const kit::Mouse& m)
{
    if (! card().contains (m.position))
    {
        close();
        return;
    }
    const auto mine = own();
    for (size_t i = 0; i < mine.size(); ++i)
        if (cardArea ((int) i).contains (m.position))
        {
            select (mine[i]);
            hear (mine[i], chosen);
            return;
        }
    for (size_t i = 0; i < shown.size(); ++i)
        if (recordingArea ((int) i).contains (m.position))
        {
            chosen = shown[i].zone;
            repaint();
            if (m.mods.isPopupMenu())
                showRecordingMenu ((int) i, m);
            else
                hear (selected, chosen);
            return;
        }
    if (byStrength)
        for (int row = 0; row < recordings::numRows; ++row)
            if (addArea (row).contains (m.position))
            {
                chooseRecording (row);
                return;
            }
}

void SoundsPanel::mouseDoubleClick (const kit::Mouse& m)
{
    for (size_t i = 0; i < shown.size(); ++i)
        if (recordingArea ((int) i).contains (m.position) && onEditSample)
        {
            onEditSample (JungEngine::slotOfSound (selected));
            return;
        }
}

void SoundsPanel::mouseMove (const kit::Mouse& m)
{
    bool hand = false;
    for (size_t i = 0; i < own().size(); ++i)
        hand = hand || cardArea ((int) i).contains (m.position);
    for (size_t i = 0; i < shown.size(); ++i)
        hand = hand || recordingArea ((int) i).contains (m.position);
    for (int row = 0; byStrength && row < recordings::numRows; ++row)
        hand = hand || addArea (row).contains (m.position);
    setMouseCursor (hand ? eacp::Graphics::MouseCursor::PointingHand : eacp::Graphics::MouseCursor::Default);
}

bool SoundsPanel::keyPressed (const kit::Key& k)
{
    if (k.key == kit::Key::escape || k.key == kit::Key::returnKey)
    {
        close();
        return true;
    }
    if (k.is ('z', true)) { undo(); return true; }
    if (k.is ('z', true, true)) { redo(); return true; }
    if (k.key == kit::Key::up || k.key == kit::Key::down)
    {
        const auto mine = own();
        const auto at = std::find (mine.begin(), mine.end(), selected) - mine.begin();
        const auto next = std::clamp<long> ((long) at + (k.key == kit::Key::down ? 1 : -1), 0, (long) mine.size() - 1);
        select (mine[(size_t) next]);
        hear (selected, chosen);
        return true;
    }
    return false;
}

bool SoundsPanel::isInterestedInFileDrop (const eacp::Vector<std::string>& files)
{
    return byStrength && files.size() >= 1 && audioFile (files[0]);
}

void SoundsPanel::filesDropped (const eacp::Vector<std::string>& files, eacp::UI::Point at)
{
    const float scale = kit::designScale();
    const int row = std::max (0, rowAt ({ at.x / scale, at.y / scale }));
    for (const auto& f : files)
    {
        std::string error;
        if (audioFile (f) && ! addRecording (platform::u8path (f), row, error) && context.dialogs != nullptr)
        {
            context.dialogs->message ("Jung", "Could not add the recording: " + error, true);
            return;
        }
    }
}

void SoundsPanel::chooseRecording (int row)
{
    eacp::Apps::FilePickerOptions options;
    options.title = std::string ("A recording for ") + rowNames[row].name;
    options.initialDirectory = platform::utf8 (platform::musicFolder());
    options.allowedExtensions = { "wav", "aif", "aiff", "flac" };
    eacp::Apps::chooseFileAsync (options, [this, row, alive = watch.handle()] (const std::optional<std::string>& picked)
    {
        if (auto token = alive.lock(); ! token || ! *token || ! picked)
            return;
        std::string error;
        if (! addRecording (platform::u8path (*picked), row, error) && context.dialogs != nullptr)
            context.dialogs->message ("Jung", "Could not add the recording: " + error, true);
    });
}

void SoundsPanel::showRecordingMenu (int index, const kit::Mouse& m)
{
    const int zone = shown[(size_t) index].zone, row = shown[(size_t) index].row;
    kit::PopupMenu menu;
    menu.addItem (1, "Trim / edit...");
    if (byStrength)
    {
        menu.addSeparator();
        for (int r = 0; r < recordings::numRows; ++r)
            menu.addItem (10 + r, std::string ("Plays as ") + rowNames[r].name, r != row, r == row);
    }
    menu.addSeparator();
    menu.addItem (2, "Remove this recording", shown.size() > 1);
    menu.showAtMouse (*this, m, [this, zone, alive = watch.handle()] (int result)
    {
        if (auto token = alive.lock(); ! token || ! *token || result == 0)
            return;
        if (result == 1 && onEditSample)
            onEditSample (JungEngine::slotOfSound (selected));
        else if (result == 2)
            removeRecording (zone);
        else if (result >= 10)
            setRecordingRow (zone, result - 10);
    });
}

void SoundsPanel::showAddMenu()
{
    auto& e = context.engine;
    kit::PopupMenu menu;
    menu.addItem (1, "Audio file...");
    kit::PopupMenu voices;
    for (int v = 0; v < numVoices; ++v)
    {
        const auto sampleId = e.getSamples().getSampleId (v);
        const bool sampled = context.real (voiceParamKey (v, id::mode)) > 0.5f;
        if (v != voice && (e.voiceHasSounds (v) || (sampled && ! sampleId.empty())))
            voices.addItem (10 + v, std::to_string (v + 1) + "  " + (e.voiceHasSounds (v) ? soundsNameOf (e.getSounds(), v) : soundNameOf (sampleId)));
    }
    if (! voices.isEmpty())
        menu.addSubMenu ("From another voice", std::move (voices));
    menu.addSeparator();
    const auto& lib = e.getLibrary().all();
    for (size_t i = 0; i < lib.size();)
    {
        const auto category = lib[i].category;
        const bool user = lib[i].id.rfind (SampleLibrary::userPrefix, 0) == 0;
        kit::PopupMenu sub;
        size_t j = i;
        for (; j < lib.size() && lib[j].category == category && (lib[j].id.rfind (SampleLibrary::userPrefix, 0) == 0) == user; ++j)
            sub.addItem (1000 + (int) j, lib[j].name);
        if (category != "Bass" && ! text::endsWith (category, "/Bass"))
            menu.addSubMenu (std::string (user ? "User - " : "") + (category.empty() ? "Other" : category), std::move (sub));
        i = j;
    }
    menu.showUnder (addButton, [this, alive = watch.handle()] (int result)
    {
        if (auto token = alive.lock(); ! token || ! *token || result == 0)
            return;
        if (result >= 1000)
        {
            const auto& all = context.engine.getLibrary().all();
            if (const size_t i = (size_t) result - 1000; i < all.size())
                addSound (std::string (all[i].id));
            hear (selected, chosen);
        }
        else if (result >= 10)
            takeFromVoice (result - 10);
        else
        {
            eacp::Apps::FilePickerOptions options;
            options.title = "A new sound for this voice";
            options.initialDirectory = platform::utf8 (platform::musicFolder());
            options.allowedExtensions = { "wav", "aif", "aiff", "flac" };
            eacp::Apps::chooseFileAsync (options, [this, alive] (const std::optional<std::string>& picked)
            {
                if (auto still = alive.lock(); ! still || ! *still || ! picked)
                    return;
                std::string newId, error;
                std::vector<std::string> report;
                if (importer::importFile (platform::u8path (*picked), false, context.engine.getLibrary().getUserRoot(), newId, report, error))
                {
                    context.engine.rescanUserSamples();
                    addSound (newId);
                }
                else if (context.dialogs != nullptr)
                    context.dialogs->message ("Jung", "Could not import: " + error, true);
            });
        }
    });
}

void SoundsPanel::showMoveMenu()
{
    auto& e = context.engine;
    kit::PopupMenu menu;
    for (int v = 0; v < numVoices; ++v)
    {
        const bool sampled = context.real (voiceParamKey (v, id::mode)) > 0.5f;
        const auto sampleId = e.getSamples().getSampleId (v);
        menu.addItem (v + 1, std::to_string (v + 1) + "  " + (e.voiceHasSounds (v) ? soundsNameOf (e.getSounds(), v) : ! sampled ? std::string ("a synth drum")
                                                              : sampleId.empty() ? std::string ("free") : soundNameOf (sampleId)),
                      v != voice && sampled, v == voice);
    }
    menu.showUnder (moveButton, [this, alive = watch.handle()] (int result)
    {
        if (auto token = alive.lock(); token && *token && result > 0)
            moveTo (result - 1);
    });
}
} // namespace jung::window
