#include "Sequencer.h"
#include "../Engine/ParamIds.h"
#include "../Engine/Velocity.h"
#include "../Seq/GrooveModel.h"
#include "../Seq/GrooveParser.h"
#include <cmath>

namespace jung::window
{
namespace
{
    constexpr float patternsW = 308, variationW = 216, pressureW = 372, gap = 8, pad = 10;   // (the wheels take the rest: 312)
    constexpr float row1 = 43, row2 = 82, controlH = 26, sectionH = 121, meterH = 12;
    std::string percent (float v) { return std::to_string ((int) std::lround (v * 100.0f)) + " %"; }
}

SequencerPanel::SequencerPanel (Context& c)
    : context (c),
      keyLow (c, id::patternKeyLow),
      swing (c, id::swing, "SWING", 42),
      amount (c, id::varAmount, "AMOUNT", 50),
      varMode (c, id::varMode, "KEYED BY"),
      varCycle (c, id::varCycle, "CYCLE"),
      pressureSource (c, id::patPressure, "SOURCE"),
      threshold (c, id::patThreshold, "LEVEL 1", 50),
      polyThreshold (c, id::patPolyThreshold, "LEVEL 2", 50),
      masterVelocity (c, id::masterPush, "VELOCITY", true),
      movedBy (c, id::masterPushBy, { "None", "Mod", "Pitch" }, false),
      pitchWheelBox (c, id::pitchBendRange, "PITCH WHEEL")
{
    for (auto* k : std::initializer_list<kit::Component*> { &grooveCaption, &keyLowCaption, &grooveBox, &keyLow, &swing, &amount,
                                                           &varMode, &varCycle, &clearAll, &pressureSource, &threshold, &polyThreshold,
                                                           &masterVelocity, &movedByCaption, &movedBy, &pitchWheelBox, &modWheelButton })
        addAndMakeVisible (*k);

    rebuildGrooveMenu();
    grooveBox.setTooltip ("The Groove this instance plays (12 patterns). Changing it clears the stored variations.");
    grooveBox.onChange = [this]
    {
        const int item = grooveBox.getSelectedId();
        const auto& list = factoryGrooves();
        bool changed = false;
        if (item - 1 >= 0 && item - 1 < (int) list.size())
            changed = context.engine.selectFactoryGroove (list[(size_t) item - 1].id);
        else if (item - userItemBase >= 0 && item - userItemBase < (int) userGrooveIds.size())
            changed = context.engine.selectUserGroove (userGrooveIds[(size_t) (item - userItemBase)]);
        if (changed)
            context.engine.clearAllVariations();   // they belong to the old Groove's patterns
    };
    keyLow.setTooltip ("Every note from this one up launches a pattern by pitch class (C = 1 ... B = 12)");
    context.bindings.insert (id::keyMode);   // no control: ignored since 0.13.1

    swing.textOf = [] (float v) { return v < 0.5005f ? std::string ("straight") : percent (v); };
    swing.setTooltip ("Swing for the whole Groove: 50 % = straight; higher moves every off-beat 16th later "
                      "(58 % light shuffle, 66 % triplet feel). Saved with the song and set by the presets.");
    amount.textOf = [] (float v) { return percent (v); };
    threshold.textOf = [] (float v) { return "at " + percent (v); };
    polyThreshold.textOf = [] (float v) { return "at " + percent (v); };
    threshold.setTooltip ("Pressure for level 1, for both meters. Drums (pattern keys): polyrhythm, hats and ride in "
                          "triplets or quintuplets. Bass (bass keys): human, approach and ghost notes");
    polyThreshold.setTooltip ("Pressure for level 2, for both meters. Drums: extra polyrhythm, kicks, snares and break chops "
                              "on big triplets. Bass: rolling, walking lines, grace notes and runs");

    masterVelocity.setDialHeight (48.0f);
    masterVelocity.setTooltip ("Master velocity: every drum and the bass played softer or harder at once, added to each voice's own "
                               "VELOCITY. 0 = as the pattern is written");
    movedBy.getButton (0).setTooltip ("MASTER VELOCITY: the knob alone");
    movedBy.getButton (1).setTooltip ("The mod wheel adds to MASTER VELOCITY, up to +100 (the knob stays). It still makes the pattern "
                                      "busier unless Mod wheel is off");
    movedBy.getButton (2).setTooltip ("The pitch wheel moves MASTER VELOCITY up and down by up to 100 (the knob stays). It still bends "
                                      "the pitch unless PITCH WHEEL is off");
    pitchWheelBox.box.setTooltip ("Pitch wheel: bends every drum live, up and down by this range");
    styleButton (modWheelButton);
    modWheelButton.setTooltip ("Mod wheel on/off: at the bottom the pattern plays as written, pushing up (from 1 %) adds the "
                               "busier layers, above 20 % every chorus cycle starts with a ride accent, and near the top the "
                               "pattern's rolls or double-time (on the next beat)");
    modWheelButton.onClick = [this]
    {
        context.setRealOnce (id::modWheelMode, context.real (id::modWheelMode) > 0.5f ? 0.0f : 1.0f);
        refresh (false);
    };
    context.bindings.insert (id::modWheelMode);

    styleButton (clearAll);
    clearAll.setTooltip ("Forget every stored variation; new ones are generated as the patterns play");
    clearAll.onClick = [this] { context.engine.clearAllVariations(); };
    for (int i = 0; i < numPatterns; ++i)
    {
        auto& button = clearButtons[(size_t) i];
        button.setButtonText ("clear");
        styleButton (button);
        button.setTooltip ("Clear the stored variations of pattern " + std::to_string (i + 1));
        button.onClick = [this, i] { context.engine.clearVariations (i); };
        addAndMakeVisible (button);
    }
    for (auto* c : { &varMode, &varCycle, &pressureSource, &pitchWheelBox })
        c->captionInset = 1.0f;
    refresh (true);
}

void SequencerPanel::refresh (bool slow)
{
    auto& e = context.engine;
    bool dirty = false;
    if (e.userGrooveRevision.load() != shownUserRevision)
        rebuildGrooveMenu();

    const auto grooveId = e.getGrooves().getId();
    int item = 0;
    const auto& factory = factoryGrooves();
    for (size_t i = 0; i < factory.size(); ++i)
        if (factory[i].id == grooveId)
            item = (int) i + 1;
    for (size_t i = 0; i < userGrooveIds.size(); ++i)
        if (userGrooveIds[i] == grooveId)
            item = userItemBase + (int) i;
    if (item != 0 && ! e.grooveEdited.load())
    {
        if (grooveBox.getSelectedId() != item)
            grooveBox.setSelectedId (item);
    }
    else
    {
        const auto text = e.getGrooves().getName() + (e.grooveEdited.load() ? "  (edited)" : "");
        if (grooveBox.getText() != text)
            grooveBox.setText (text);
    }

    varCycle.setEnabled ((int) std::lround (context.real (id::varMode)) == 1);   // only for Pattern Only

    const Live& live = context.live;
    const int newPlaying = live.playingPattern, newPending = live.pendingPattern, newLevel = live.densityLevel;
    const bool newStopping = live.stopPending, newDrums = live.drumsPlaying;
    if (newPlaying != playing || newPending != pending || newStopping != stopping || newDrums != drums)
    {
        drums = newDrums; playing = newPlaying; pending = newPending; stopping = newStopping;
        dirty = true;
    }
    const float newPressure = live.patternPressure, newBassPressure = live.bassPressure;
    const int newBassLevel = live.bassPressureLevel;
    const float l1 = context.real (id::patThreshold), l2 = context.real (id::patPolyThreshold);
    if (std::abs (newPressure - pressure) > 0.005f || newLevel != level || std::abs (newBassPressure - bassPressure) > 0.005f
        || newBassLevel != bassLevel || l1 != shownLevel1 || l2 != shownLevel2)
    {
        pressure = newPressure; level = newLevel; bassPressure = newBassPressure; bassLevel = newBassLevel;
        shownLevel1 = l1; shownLevel2 = l2;
        dirty = true;
    }
    {   // The wheels, and what they make of MASTER VELOCITY
        const float knob = context.real (id::masterPush);
        const float played = velocity::master (knob, (int) std::lround (context.real (id::masterPushBy)), live.modWheel, live.pitchWheel);
        masterVelocity.setPlayed ((played + 100.0f) / 200.0f, "0");
        const int on = context.real (id::modWheelMode) > 0.5f ? 1 : 0;
        if (on != shownWheelOn)
        {
            shownWheelOn = on;
            modWheelButton.setToggleState (on == 1);
            modWheelButton.setButtonText (on == 1 ? "Mod wheel: On" : "Mod wheel: Off");
            dirty = true;
        }
        if (std::abs (live.modWheel - shownWheel) > 0.004f || live.styleLevel != shownStyle)
        {
            shownWheel = live.modWheel;
            shownStyle = live.styleLevel;
            dirty = true;
        }
    }
    if (slow)
    {
        auto names = e.getGrooves().getPatternNames();
        const auto newCounts = e.variationCounts();
        if (names != patternNames || newCounts != counts)
        {
            patternNames = std::move (names);
            counts = newCounts;
            dirty = true;
        }
    }
    if (dirty)
        repaint();
}

void SequencerPanel::rebuildGrooveMenu()
{
    shownUserRevision = context.engine.userGrooveRevision.load();
    grooveBox.clear();
    grooveBox.addSectionHeading ("Factory");
    const auto& factory = factoryGrooves();
    for (size_t i = 0; i < factory.size(); ++i)
        grooveBox.addItem (factory[i].name, (int) i + 1);
    userGrooveIds.clear();
    const auto user = listUserGrooves();
    if (! user.empty())
        grooveBox.addSectionHeading ("User");
    for (const auto& u : user)
    {
        grooveBox.addItem (u.name, userItemBase + (int) userGrooveIds.size());
        userGrooveIds.push_back (u.id);
    }
}

Box SequencerPanel::patternsArea() const  { return { 0, 0, patternsW, sectionH }; }
Box SequencerPanel::variationArea() const { return { patternsW + gap, 0, variationW, sectionH }; }
Box SequencerPanel::pressureArea() const
{
    const float x = patternsW + variationW + 2 * gap;
    return { x, 0, pressureW, sectionH };
}
Box SequencerPanel::wheelsArea() const
{
    const float x = patternsW + variationW + pressureW + 3 * gap;
    return { x, 0, getWidth() - x, sectionH };
}
Box SequencerPanel::meterBounds (int row) const
{
    const auto a = pressureArea();
    return { a.x + 127 + (float) row * 122, row1 + (controlH - meterH) * 0.5f, 114, meterH };
}
Box SequencerPanel::wheelMeter() const
{
    const auto a = wheelsArea();
    return { a.x + 200, row2 + (controlH - meterH) * 0.5f, a.w - 200 - pad + 1, meterH };
}

Box SequencerPanel::padBounds (int pattern) const
{
    const float groupGap = 20, padGap = 6;
    const float padW = std::floor ((getWidth() - 2 * groupGap - 11 * padGap) / (float) numPatterns);
    const int group = pattern < 4 ? 0 : pattern < 8 ? 1 : 2;   // 4 verses, 4 choruses, 4 breaks
    return { (float) pattern * (padW + padGap) + (float) group * groupGap, sectionH + 24, padW, 35 };
}

std::string SequencerPanel::padName (const std::string& name, float width)
{
    if (kit::textWidth (name, font (12.0f)) * 0.8f <= width)
        return name;
    const auto dash = name.find (" - ");
    return dash == std::string::npos ? name : name.substr (dash + 3);
}

void SequencerPanel::paint (Painter& g)
{
    drawSectionTitle (g, patternsArea(), "PATTERNS");
    drawSectionTitle (g, variationArea(), "VARIATION");
    drawSectionTitle (g, pressureArea(), "PRESSURE  -  aftertouch");
    drawSectionTitle (g, wheelsArea(), "MASTER VELOCITY  +  WHEELS");

    const bool fives = context.live.polyKind == 1;
    auto meter = [&] (int row, const std::string& caption, float value, int lvl, const std::string& text, Color on)
    {
        const auto m = meterBounds (row);
        const Box label { m.x + 1.0f, row1 - 15.0f, m.w - 2.0f, 15.0f };
        g.setColour (colours::dimText);
        g.setFont (font (11.5f));
        g.drawText (caption, label, kit::Align::left, false);
        g.setColour (lvl == 0 ? colours::dimText : colours::text);
        g.drawText (text, label, kit::Align::right, false);
        drawMeterBed (g, m);
        // level 1: the colour toned down; level 2: full
        const Color lit = lvl == 1 ? Color { on.r * 0.8f + 0.12f, on.g * 0.8f + 0.12f, on.b * 0.8f + 0.12f, 1.0f } : on;
        g.setColour (lvl == 0 ? colours::dimText : lit);
        g.fillRoundedRect (Box { m.x + 1.0f, m.y + 1.0f, (m.w - 2.0f) * std::clamp (value, 0.0f, 1.0f), m.h - 2.0f }, 2.0f);
        g.setColour (colours::text.withAlpha (0.7f));
        g.fillRect (Box { m.x + m.w * shownLevel1 - 1.0f, m.y + 1.0f, 2.0f, m.h - 2.0f });
        g.setColour (colours::accent);
        g.fillRect (Box { m.x + m.w * shownLevel2 - 1.0f, m.y + 1.0f, 2.0f, m.h - 2.0f });
    };
    meter (0, "DRUMS", pressure, level,
           level == 0 ? "straight" : level == 1 ? (fives ? "polyrhythm 5s" : "polyrhythm 3s") : (fives ? "big 5s" : "big triplets"),
           colours::accent);
    meter (1, "BASS", bassPressure, bassLevel, bassLevel == 0 ? "as written" : bassLevel == 1 ? "human" : "rolling", colours::bass);

    {   // The mod wheel, 0..100 %
        const auto m = wheelMeter();
        drawMeterBed (g, m);
        g.setColour (shownWheelOn != 1 ? colours::dimText : shownStyle > 0 ? colours::orange : colours::accent);
        g.fillRoundedRect (Box { m.x + 1.0f, m.y + 1.0f, (m.w - 2.0f) * std::clamp (shownWheel, 0.0f, 1.0f), m.h - 2.0f }, 2.0f);
        g.setColour (colours::text.withAlpha (0.7f));   // above 20 % every chorus cycle starts with a ride accent
        g.fillRect (Box { m.x + m.w * 0.2f - 0.75f, m.y + 1.0f, 1.5f, m.h - 2.0f });
        g.setColour (shownStyle > 0 && shownWheel > 0.8f ? colours::text : colours::accent);   // where rolls / double-time start (x2, then x4)
        for (float t : { 0.8f, 0.95f })
            g.fillRect (Box { m.x + m.w * t - 0.75f, m.y + 1.0f, 1.5f, m.h - 2.0f });
    }

    g.setFont (font (12.0f, true));
    g.setColour (colours::dimText);
    for (auto [first, title] : { std::pair { 0, "VERSE" }, std::pair { 4, "CHORUS" }, std::pair { 8, "BREAK" } })
    {
        const auto b = padBounds (first);
        g.drawText (title, Box { b.x, sectionH + 6, b.w * 2, 16 }, kit::Align::left, false);
    }

    static const char* keys[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < numPatterns; ++i)
    {
        const auto r = padBounds (i);
        const bool isPlaying = i == playing, isPending = i == pending;
        g.setColour (isPlaying ? (drums ? colours::playing : colours::bass) : colours::panel);
        g.fillRoundedRect (r, 6.0f);
        const bool outlined = (isPlaying && stopping) || (! isPlaying && isPending);
        g.setColour (outlined ? colours::pending : colours::panelEdge);
        g.drawRoundedRect (r.reduced (outlined ? 1.5f : 0.5f), 6.0f, outlined ? 3.0f : 1.0f);
        const auto ink = isPlaying ? colours::black : colours::text;
        const auto inner = r.reduced (padInset, 2.5f);
        g.setColour (ink);
        g.setFont (font (13.0f, true));
        g.drawText (std::to_string (i + 1) + "  " + keys[i], inner, kit::Align::topLeft, false);
        if (counts[(size_t) i] > 0)
        {
            g.setFont (font (11.0f));
            g.setColour (isPlaying ? colours::black : colours::dimText);
            g.drawText (std::to_string (counts[(size_t) i]) + " var", inner, kit::Align::topRight, false);
        }
        g.setColour (ink);
        g.setFont (font (12.0f));
        const auto name = i < (int) patternNames.size() ? patternNames[(size_t) i] : std::string();
        g.drawFittedText (padName (name, inner.w), inner, kit::Align::bottomLeft, smallestName);
    }
}

void SequencerPanel::resized()
{
    // A control draws its outline inside its bounds: one unit wider on each side, its black starts where its label does.
    auto place = [] (kit::Component& c, Box box) { box.x -= 1.0f; box.w += 2.0f; c.setBounds (box); };
    {
        const float x = patternsArea().x + pad, right = patternsArea().getRight() - pad;
        grooveCaption.setBounds (Box { x, row1 - 15.0f, 200, 15 });
        place (grooveBox, Box { x, row1, right - x, controlH });
        keyLowCaption.setBounds (Box { x, row2, 56, controlH });
        keyLow.setBounds (Box { x + 58, row2, 112, controlH });
        swing.setBounds (Box { x + 184, row2, right - x - 183, controlH });
    }
    const float choiceY = row1 - 15.0f, choiceH = 15.0f + controlH;   // a Choice: its caption, then its box in row 1
    {
        const float x = variationArea().x + pad, x2 = variationArea().x + 131, right = variationArea().getRight() - pad;
        place (varMode, Box { x, choiceY, 113, choiceH });
        place (varCycle, Box { x2, choiceY, right - x2, choiceH });
        amount.setBounds (Box { x, row2, 114, controlH });
        place (clearAll, Box { x2, row2, right - x2, controlH });
    }
    {
        const auto a = pressureArea();
        place (pressureSource, Box { a.x + pad, choiceY, 108, choiceH });
        const float half = (a.w - 2 * pad - 14) * 0.5f;
        threshold.setBounds (Box { a.x + pad, row2, half + 1, controlH });
        polyThreshold.setBounds (Box { a.getRight() - pad - half, row2, half + 1, controlH });
    }
    {   // a knob, then two columns that both rows share
        const auto a = wheelsArea();
        const float x1 = a.x + 72, w1 = 120, x2 = wheelMeter().x + 1, w2 = wheelMeter().w - 2;
        masterVelocity.setBounds (Box { a.x + 5, 32, Knob::width, row2 + controlH * 0.5f + 8 - 32 });   // its caption centred on row 2
        movedByCaption.setBounds (Box { x1, choiceY, w1, 15 });
        place (movedBy, Box { x1, row1, w1, controlH });
        place (modWheelButton, Box { x1, row2, w1, controlH });
        place (pitchWheelBox, Box { x2, choiceY, w2, choiceH });
    }
    for (int i = 0; i < numPatterns; ++i)
    {
        const auto b = padBounds (i);
        clearButtons[(size_t) i].setBounds (Box { b.x, b.getBottom() + 3, b.w, 20 });
    }
}
} // namespace jung::window
