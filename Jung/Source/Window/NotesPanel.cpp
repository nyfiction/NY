#include "NotesPanel.h"
#include "../Engine/ParamIds.h"
#include "../Engine/Velocity.h"
#include <cmath>

namespace jung::window
{
namespace
{
    // The sequencer's grid (Sequencer.cpp)
    constexpr float widths[] { 308, 216, 372, 312 }, gap = 8, pad = 10;
    constexpr float row1 = 43, row2 = 82, controlH = 26, sectionH = 121, meterH = 12;
}

bool PianoKeys::isBlack (int note)
{
    constexpr bool black[] { false, true, false, true, false, false, true, false, true, false, true, false };
    return black[note % 12];
}

Box PianoKeys::bounds (int note) const
{
    int before = 0;   // the white keys to its left
    for (int i = first; i < note; ++i)
        before += isBlack (i) ? 0 : 1;
    const float w = width / 28.0f, x = (float) before * w;
    if (isBlack (note))
        return { x - blackW * 0.5f, top, blackW, blackH };
    return { x + 1.0f, top, w - 2.0f, bottom - top };
}

int PianoKeys::at (kit::Point p) const
{
    for (const bool black : { true, false })
        for (int n = first; n <= last; ++n)
            if (isBlack (n) == black && bounds (n).contains (p))
                return n;
    return -1;
}

Box PianoKeys::paint (Painter& g, int n, bool lit, bool selected, Color litColour, std::string line1, std::string line2) const
{
    const bool black = isBlack (n);
    const auto r = bounds (n);
    g.setColour (lit ? litColour : black ? colours::control : Color::fromARGB (0xff2d3134));
    g.fillRoundedRect (r, 3.0f);
    g.setColour (selected ? colours::text : colours::panelEdge);
    g.drawRoundedRect (r.reduced (selected ? 1.0f : 0.5f), 3.0f, selected ? 2.0f : 1.0f);
    const float y = black ? r.y + 2.0f : r.y + blackH + 1.0f;
    g.setColour (lit ? colours::black : colours::text);
    g.setFont (font (10.5f));
    if (! line1.empty())
        g.drawFittedText (line1, Box { r.x + 1.0f, y, r.w - 2.0f, 12.0f }, kit::Align::centred, 0.8f);
    if (! line2.empty())
        g.drawFittedText (line2, Box { r.x + 1.0f, y + 11.0f, r.w - 2.0f, 12.0f }, kit::Align::centred, 0.8f);
    g.setColour (lit ? colours::black : colours::dimText);
    g.setFont (font (10.0f, true));
    g.drawText (NotesPanel::keyName (n), black ? Box { r.x, r.y + 25.0f, r.w, 11.0f } : Box { r.x + 4.0f, r.getBottom() - 14.0f, 22.0f, 12.0f },
                black ? kit::Align::centred : kit::Align::left, false);
    return black ? Box { r.x + 6.0f, r.getBottom() - 9.0f, r.w - 12.0f, 4.0f } : Box { r.x + 22.0f, r.getBottom() - 10.0f, r.w - 27.0f, 4.0f };
}

std::string voiceSoundName (const Context& context, int voice)
{
    if (isSoundPlayer (voice))   // 1.12.0
    {
        const auto list = context.engine.getSounds();
        return (size_t) (voice - firstSound) < list.size() ? list[(size_t) (voice - firstSound)].name : std::string();
    }
    if (context.real (voiceParamKey (voice, id::mode)) > 0.5f)
    {
        auto name = text::afterLast (context.engine.getSamples().getSampleId (voice), '/');
        return name.empty() ? "no sample" : text::startsWith (name, "Drum ") ? name.substr (5) : name;
    }
    const int m = Context::indexOf (voiceParamKey (voice, id::model));
    return Context::info (m).textFor (context.real (m));
}

std::string NotesPanel::keyName (int note)
{
    static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[note % 12] + std::to_string (note / 12 - 2);
}

std::string NotesPanel::keysOfVoice (const JungEngine& e, int voice)
{
    std::string out;
    int n = 0;
    for (int note = notekeys::lowestLogicKey; note <= lastKey; ++note)
        if (const auto k = e.noteKey (note); e.homeOf (k.voice) == voice && ! k.has (notekeys::Key::stopsVoice))
        {
            if (++n > 8)
                return out + "...";
            out += (out.empty() ? "" : ", ") + keyName (note);
        }
    return out;
}

NotesPanel::NotesPanel (Context& c)
    : context (c),
      hat (c, id::noteHat, "OPENED BY"),
      shank (c, id::noteShank, { "Pedal", "Shank" }, false),
      masterVelocity (c, id::masterPush, "VELOCITY", true),
      movedBy (c, id::masterPushBy, { "None", "Mod", "Pitch" }, false),
      pitchWheelBox (c, id::pitchBendRange, "PITCH WHEEL")
{
    for (auto* k : std::initializer_list<kit::Component*> { &keyCaption, &playsCaption, &plays, &tuneCaption, &tuneDown, &tuneUp, &hear, &hat, &shankCaption,
                                                           &shank, &masterVelocity, &movedByCaption, &movedBy, &pitchWheelBox })
        addAndMakeVisible (*k);
    for (auto* b : { &tuneDown, &tuneUp, &hear })
        styleButton (*b);
    plays.setTooltip ("The sound the selected key plays: its standard drum, any other of the kit's sounds, or nothing. Saved with the song");
    plays.onChange = [this]
    {
        const int item = plays.getSelectedId();
        auto o = context.engine.getNoteOverride (selectedKey);
        o.voice = item == 1 ? notekeys::standardVoice : item == 2 ? notekeys::silent : (item - 10) / 100;
        o.slice = item >= 10 ? (item - 10) % 100 - 1 : -1;
        context.engine.setNoteOverride (selectedKey, o);
        context.engine.playNoteKey (selectedKey);
        refresh();
    };
    tuneDown.setTooltip ("The selected key a half step lower");
    tuneUp.setTooltip ("The selected key a half step higher");
    tuneDown.onClick = [this] { step (-1); };
    tuneUp.onClick = [this] { step (1); };
    hear.setTooltip ("Plays the selected key");
    hear.onClick = [this] { context.engine.playNoteKey (selectedKey); };
    hat.box.setTooltip ("What opens the closed hi-hat's keys, from closed to fully open: the mod wheel, or a hi-hat pedal (controller 4; "
                        "pressed down = closed). A#1 is always open");
    hat.captionInset = pitchWheelBox.captionInset = 1.0f;
    shank.getButton (0).setTooltip ("G#1 is the hi-hat closed with the foot, as in General MIDI");
    shank.getButton (1).setTooltip ("G#1 is the closed hi-hat hit with the side of the stick, as in Logic's own drum kits (played by the closed hi-hat)");
    masterVelocity.setDialHeight (48.0f);
    masterVelocity.setTooltip ("Master velocity: every drum and the bass played softer or harder at once, added to each voice's own "
                               "VELOCITY. 0 = as you play");
    movedBy.getButton (0).setTooltip ("MASTER VELOCITY: the knob alone");
    movedBy.getButton (1).setTooltip ("The mod wheel adds to MASTER VELOCITY, up to +100 (the knob stays)");
    movedBy.getButton (2).setTooltip ("The pitch wheel moves MASTER VELOCITY up and down by up to 100 (the knob stays)");
    pitchWheelBox.box.setTooltip ("Pitch wheel: bends every drum live, up and down by this range");
    refresh();
}

void NotesPanel::step (int by)
{
    auto o = context.engine.getNoteOverride (selectedKey);
    o.tune = std::clamp (o.tune + by, -24, 24);
    context.engine.setNoteOverride (selectedKey, o);
    context.engine.playNoteKey (selectedKey);
    refresh();
}

void NotesPanel::selectKey (int note)
{
    selectedKey = std::clamp (note, firstKey, lastKey);
    shownFor = -1;
    refresh();
    repaint();
}

bool NotesPanel::isLit (int note) const
{
    return (shownHeld[(size_t) (note >> 6)] >> (note & 63) & 1) != 0 || (note == flashKey && flashTicks > 0);
}

void NotesPanel::fillPlays()
{
    const auto& e = context.engine;
    const auto o = e.getNoteOverride (selectedKey);
    plays.clear();
    const auto sources = e.noteSources();
    const auto standard = e.standardNoteKey (selectedKey);
    auto soundName = [&] (int voice, int slice)
    {
        auto name = shownNames[(size_t) voice];
        if (name.find ("Open Pedal") != std::string::npos)
            name = text::replaced (name, "Open Pedal", slice == 1 ? "Pedal" : "Open");
        return name;
    };
    plays.addItem (standard.has (notekeys::Key::stopsVoice) && standard.voice >= 0 ? "Stops " + soundName (standard.voice, 0)
                   : standard.voice < 0 ? std::string ("Nothing (standard)")
                   : soundName (standard.voice, standard.slice) + (standard.has (notekeys::Key::standIn) ? "  (stand-in)" : "  (standard)"), 1);
    plays.addItem ("Nothing", 2);
    plays.addSeparator();
    const auto sounds = e.getSounds();
    for (int v = 0; v < numVoices; ++v)
    {
        const auto n = std::to_string (v + 1) + "  ";
        bool has = false;   // 1.12.0: a voice's sounds, one by one
        for (size_t k = 0; k < sounds.size(); ++k)
            if (sounds[k].voice == v)
            {
                plays.addItem (n + sounds[k].name, itemFor (firstSound + (int) k, -1));
                has = true;
            }
        if (has || sources[(size_t) v].none)
            continue;
        if (sources[(size_t) v].sample.find ("Open Pedal") != std::string::npos)
        {
            plays.addItem (n + soundName (v, 0), itemFor (v, 0));
            plays.addItem (n + soundName (v, 1), itemFor (v, 1));
            continue;
        }
        const auto info = e.getLibrary().find (sources[(size_t) v].sample);
        const int slices = info && info->strengths.empty() && context.real (voiceParamKey (v, id::slices)) > 0.5f ? std::min (32, (int) info->markers.size()) : 0;
        if (slices < 2)
        {
            plays.addItem (n + soundName (v, -1), itemFor (v, -1));
            continue;
        }
        std::vector<std::pair<std::string, int>> parts { { "as its SLICE knob", itemFor (v, -1) } };   // a break: any of its hits
        for (int i = 0; i < slices; ++i)
            parts.push_back ({ "slice " + std::to_string (i + 1), itemFor (v, i) });
        plays.addSubMenu (n + soundName (v, -1), std::move (parts), o.voice == v);
    }
    plays.setSelectedId (o.voice == notekeys::standardVoice ? 1 : o.voice == notekeys::silent ? 2 : itemFor (o.voice, o.slice));
}

void NotesPanel::refresh()
{
    const auto& e = context.engine;
    bool dirty = false, keysChanged = false;
    for (int n = 0; n < 128; ++n)
        if (const auto k = e.noteKey (n); ! (k == shownKeys[(size_t) n]))
        {
            shownKeys[(size_t) n] = k;
            keysChanged = true;
        }
    for (int v = 0; v < firstSound + maxSounds; ++v)
        if (auto name = isPlayer (v) ? voiceSoundName (context, v) : std::string(); name != shownNames[(size_t) v])
        {
            shownNames[(size_t) v] = std::move (name);
            keysChanged = true;
        }
    if ((keysChanged || shownFor != selectedKey) && ! plays.isPopupOpen())
    {
        shownFor = selectedKey;
        fillPlays();
        dirty = true;
    }
    if (const int tune = e.getNoteOverride (selectedKey).tune; tune != shownTune)
    {
        shownTune = tune;
        dirty = true;
    }

    const Live& live = context.live;
    if (live.noteKeysHeld != shownHeld)
    {
        shownHeld = live.noteKeysHeld;
        dirty = true;
    }
    if (live.noteKeyCount != shownCount)   // a short tap is seen too
    {
        shownCount = live.noteKeyCount;
        flashKey = live.lastNoteKey;
        flashTicks = 4;
        dirty = true;
    }
    else if (flashTicks > 0 && --flashTicks == 0)
        dirty = true;

    const float played = velocity::master (context.real (id::masterPush), (int) std::lround (context.real (id::masterPushBy)), live.modWheel, live.pitchWheel, 0.0f);
    masterVelocity.setPlayed ((played + 100.0f) / 200.0f, "0");
    const int by = (int) std::lround (context.real (id::noteHat));
    if (std::abs (live.modWheel - shownWheel) > 0.004f || by != shownHatBy)
    {
        shownWheel = live.modWheel;
        shownHatBy = by;
        dirty = true;
    }
    if (dirty)
        repaint();
}

Box NotesPanel::section (int i) const
{
    float x = 0;
    for (int k = 0; k < i; ++k)
        x += widths[k] + gap;
    return { x, 0, i == 3 ? getWidth() - x : widths[i], sectionH };
}

Box NotesPanel::wheelMeter() const
{
    const auto a = section (3);
    return { a.x + 200, row2 + (controlH - meterH) * 0.5f, a.w - 200 - pad + 1, meterH };
}

void NotesPanel::mouseDown (const kit::Mouse& m)
{
    if (const int note = keyAt (m.position); note >= 0)
    {
        selectKey (note);
        context.engine.playNoteKey (note);
    }
}

void NotesPanel::mouseMove (const kit::Mouse& m)
{
    setMouseCursor (keyAt (m.position) >= 0 ? eacp::Graphics::MouseCursor::PointingHand : eacp::Graphics::MouseCursor::Default);
}

void NotesPanel::mouseExit (const kit::Mouse&) { setMouseCursor (eacp::Graphics::MouseCursor::Default); }

void NotesPanel::paint (Painter& g)
{
    drawSectionTitle (g, section (0), "SELECTED KEY");
    drawSectionTitle (g, section (1), "HI-HAT");
    drawSectionTitle (g, section (2), "BASS", colours::dimText);
    drawSectionTitle (g, section (3), "MASTER VELOCITY  +  WHEELS");

    auto valueBox = [&] (const Box& b, const std::string& t)
    {
        drawMeterBed (g, b);
        g.setColour (colours::text);
        g.setFont (font (12.5f));
        g.drawText (t, b, kit::Align::centred, false);
    };
    valueBox ({ pad, row1, 62, controlH }, keyName (selectedKey) + " (" + std::to_string (selectedKey) + ")");
    valueBox ({ pad + 70, row2, 60, controlH }, (shownTune > 0 ? "+" : "") + std::to_string (shownTune) + " st");
    g.setColour (colours::dimText);
    g.setFont (font (12.0f));
    const auto bassSection = section (2), wheels = section (3);
    g.drawText ("The bass rests in NOTES. To play it by hand, add JungBass", Box { bassSection.x + pad, row1 - 4, bassSection.w - 2 * pad, 16 }, kit::Align::left, false);
    g.drawText ("on a track of its own.", Box { bassSection.x + pad, row1 + 12, bassSection.w - 2 * pad, 16 }, kit::Align::left, false);
    g.drawFittedText (shownHatBy == 1 ? "MOD WHEEL: hi-hat" : "MOD WHEEL", Box { wheels.x + 72, row2, 122, controlH }, kit::Align::left);
    {
        const auto m = wheelMeter();
        drawMeterBed (g, m);
        g.setColour (colours::accent);
        g.fillRoundedRect (Box { m.x + 1.0f, m.y + 1.0f, (m.w - 2.0f) * std::clamp (shownWheel, 0.0f, 1.0f), m.h - 2.0f }, 2.0f);
    }

    // The keys: the white ones first, the black over them
    for (const bool black : { false, true })
        for (int n = firstKey; n <= lastKey; ++n)
        {
            if (PianoKeys::isBlack (n) != black)
                continue;
            const auto& k = shownKeys[(size_t) n];
            const auto name = notekeys::nameOf (n);
            const bool shankKey = n == 44 && context.real (id::noteShank) > 0.5f, lit = isLit (n);   // G#1 may be Logic's shank
            const auto mark = keys().paint (g, n, lit, n == selectedKey, colours::accent, name.line1, shankKey ? "shank" : name.line2);
            if (k.voice < 0 || k.has (notekeys::Key::stopsVoice))
                continue;
            g.setColour (lit ? colours::black : colours::voice (context.engine.homeOf (k.voice)));
            if (k.has (notekeys::Key::standIn))
                g.drawRoundedRect (mark.reduced (0.5f), 1.5f, 1.0f);
            else
                g.fillRoundedRect (mark, 1.5f);
        }
}

void NotesPanel::resized()
{
    auto place = [] (kit::Component& c, Box box) { box.x -= 1.0f; box.w += 2.0f; c.setBounds (box); };   // (as in Sequencer.cpp)
    const float choiceY = row1 - 15.0f, choiceH = 15.0f + controlH;
    {
        const float right = section (0).getRight() - pad, x2 = pad + 70;
        keyCaption.setBounds (Box { pad, choiceY, 60, 15 });
        playsCaption.setBounds (Box { x2, choiceY, 100, 15 });
        place (plays, Box { x2, row1, right - x2, controlH });
        tuneCaption.setBounds (Box { pad, row2, 60, controlH });
        place (tuneDown, Box { x2 + 66, row2, 24, controlH });
        place (tuneUp, Box { x2 + 96, row2, 24, controlH });
        place (hear, Box { x2 + 128, row2, right - x2 - 128, controlH });
    }
    {
        const auto a = section (1);
        place (hat, Box { a.x + pad, choiceY, a.w - 2 * pad, choiceH });
        shankCaption.setBounds (Box { a.x + pad, row2, 60, controlH });
        place (shank, Box { a.x + pad + 62, row2, a.w - 2 * pad - 62, controlH });
    }
    {
        const auto a = section (3);
        const float x1 = a.x + 72, w1 = 120, x2 = wheelMeter().x + 1, w2 = wheelMeter().w - 2;
        masterVelocity.setBounds (Box { a.x + 5, 32, Knob::width, row2 + controlH * 0.5f + 8 - 32 });
        movedByCaption.setBounds (Box { x1, choiceY, w1, 15 });
        place (movedBy, Box { x1, row1, w1, controlH });
        place (pitchWheelBox, Box { x2, choiceY, w2, choiceH });
    }
}
} // namespace jung::window
