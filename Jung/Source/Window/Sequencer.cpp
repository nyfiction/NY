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
      fills (c, id::varFills, "FILLS", 34),
      pressureSource (c, id::patPressure, "SOURCE"),
      addTriplets (c, id::pressTriplets, "Triplets"),
      addVelocity (c, id::pressVelocity, "Velocity"),
      addIntensity (c, id::pressIntensity, "Intensity"),
      threshold (c, id::patThreshold, "LEVEL 1", 50),
      polyThreshold (c, id::patPolyThreshold, "LEVEL 2", 50),
      masterVelocity (c, id::masterPush, "VELOCITY", true),
      movedBy (c, id::masterPushBy, { "None", "Mod", "Pitch" }, false),
      pitchWheelBox (c, id::pitchBendRange, "PITCH WHEEL")
{
    for (auto* k : std::initializer_list<kit::Component*> { &grooveCaption, &keyLowCaption, &grooveBox, &keyLow, &swing, &amount,
                                                           &fills, &keyedByCaption, &keyedBy, &clearAll, &pressureSource, &addsCaption, &addTriplets, &addVelocity, &addIntensity, &threshold, &polyThreshold,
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
    amount.setTooltip ("How much each bar changes as it plays: dynamics, ghost notes, a dropped hat, a kick push. 0 = as written");
    fills.textOf = [] (float v) { return percent (v); };
    fills.setTooltip ("Fills in every 4th bar counted from your key, longer in every 8th: 0 = none, 100 % = always. A pattern that ends "
                      "its 4 bars with its own keeps that one");
    for (const auto& [text, item] : { std::pair { "Pattern + Bar", 1 }, { "Pattern, 4 bars", 2 }, { "Pattern, 8 bars", 3 }, { "Pattern, 16 bars", 4 } })
        keyedBy.addItem (text, item);
    keyedBy.setTooltip ("Pattern + Bar: every bar of the song has its own variation. Pattern, 4 / 8 / 16 bars: the pattern repeats a cycle "
                        "of that many");
    keyedBy.onChange = [this]
    {
        const int item = keyedBy.getSelectedId();
        if (item > 1)
            context.setRealOnce (id::varCycle, (float) (item - 2));
        if (item > 0)
            context.setRealOnce (id::varMode, item > 1 ? 1.0f : 0.0f);
    };
    context.bindings.insert (id::varMode);
    context.bindings.insert (id::varCycle);
    threshold.textOf = [] (float v) { return "at " + percent (v); };
    polyThreshold.textOf = [] (float v) { return "at " + percent (v); };
    addTriplets.button.setTooltip ("Pressing harder brings in triplets (or quintuplets) from LEVEL 1, big ones from LEVEL 2; on a bass key, "
                                   "a livelier bass line. With Velocity or Intensity on too, only from LEVEL 2");
    addVelocity.button.setTooltip ("Pressing harder adds to MASTER VELOCITY, up to +100: every drum and the bass. With Triplets on too, all of it by LEVEL 2");
    addIntensity.button.setTooltip ("Pressing harder makes the pattern busier, as the mod wheel does (the higher of the two counts): a pattern "
                                    "key the drums, a bass key the bass line. With Triplets on too, all of it by LEVEL 2");
    threshold.setTooltip ("Pressure where the triplets begin while Triplets is on alone, for both meters. Drums (pattern keys): hats and "
                          "ride in triplets or quintuplets. Bass (bass keys): human, approach and ghost notes");
    polyThreshold.setTooltip ("Pressure for Triplets' second level, for both meters; with Triplets on, Velocity and Intensity are complete here. Drums: extra polyrhythm, kicks, snares and break chops "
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
    for (auto* c : { &pressureSource, &pitchWheelBox })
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

    const int keyed = context.real (id::varMode) > 0.5f ? 2 + (int) std::lround (context.real (id::varCycle)) : 1;
    if (keyedBy.getSelectedId() != keyed && ! keyedBy.isPopupOpen())
        keyedBy.setSelectedId (keyed);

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
    int adds = 0, bit = 1;
    for (const char* pid : { id::pressTriplets, id::pressVelocity, id::pressIntensity })
    {
        adds += context.real (pid) > 0.5f ? bit : 0;
        bit *= 2;
    }
    if (std::abs (newPressure - pressure) > 0.005f || newLevel != level || std::abs (newBassPressure - bassPressure) > 0.005f
        || newBassLevel != bassLevel || adds != shownAdds || l1 != shownLevel1 || l2 != shownLevel2)
    {
        pressure = newPressure; level = newLevel; bassPressure = newBassPressure; bassLevel = newBassLevel;
        shownLevel1 = l1; shownLevel2 = l2; shownAdds = adds;
        dirty = true;
    }
    {   // The wheels, and what they make of MASTER VELOCITY
        const float knob = context.real (id::masterPush);
        const float played = velocity::master (knob, (int) std::lround (context.real (id::masterPushBy)), live.modWheel, live.pitchWheel,
                                               (adds & 2) == 0 ? 0.0f : velocity::pressureAmount (std::max (live.patternPressure, live.bassPressure), (adds & 1) != 0, l2));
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
    return { a.x + 288, row2 + 1 + (float) row * 13, a.w - 288 - pad + 1, 11 };   // under Intensity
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

std::string SequencerPanel::pressureText (int row) const
{
    if ((shownAdds & 1) == 0)
        return {};
    if (row == 1)
        return bassLevel == 0 ? "as written" : bassLevel == 1 ? "human" : "rolling";
    const bool fives = context.live.polyKind == 1;
    return level == 0 ? "straight" : level == 1 ? (fives ? "polyrhythm 5s" : "polyrhythm 3s") : (fives ? "big 5s" : "big triplets");
}

void SequencerPanel::paint (Painter& g)
{
    drawSectionTitle (g, patternsArea(), "PATTERNS");
    drawSectionTitle (g, variationArea(), "VARIATION");
    drawSectionTitle (g, pressureArea(), "PRESSURE  -  aftertouch");
    drawSectionTitle (g, wheelsArea(), "MASTER VELOCITY  +  WHEELS");

    auto meter = [&] (int row, const std::string& caption, float value, int lvl, Color on)
    {
        const auto m = meterBounds (row);
        g.setColour (colours::dimText);
        g.setFont (font (11.5f));
        g.drawText (caption, Box { m.x - 40.0f, m.y, 39.0f, m.h }, kit::Align::left, false);
        drawMeterBed (g, m);
        // level 1: the colour toned down; level 2: full
        const Color lit = lvl == 1 ? Color { on.r * 0.8f + 0.12f, on.g * 0.8f + 0.12f, on.b * 0.8f + 0.12f, 1.0f } : on;
        g.setColour (shownAdds > 1 ? on : lvl == 0 ? colours::dimText : lit);   // Velocity and Intensity work from the first touch
        g.fillRoundedRect (Box { m.x + 1.0f, m.y + 1.0f, (m.w - 2.0f) * std::clamp (value, 0.0f, 1.0f), m.h - 2.0f }, 2.0f);
        if (zoneMarks() == 2)
        {
            g.setColour (colours::text.withAlpha (0.7f));
            g.fillRect (Box { m.x + m.w * shownLevel1 - 1.0f, m.y + 1.0f, 2.0f, m.h - 2.0f });
        }
        if (zoneMarks() > 0)
        {
            g.setColour (value > shownLevel2 ? colours::black : colours::accent);
            g.fillRect (Box { m.x + m.w * shownLevel2 - 1.0f, m.y + 1.0f, 2.0f, m.h - 2.0f });
        }
    };
    meter (0, "DRUMS", pressure, level, colours::accent);
    meter (1, "BASS", bassPressure, bassLevel, colours::bass);
    if (! pressureText (0).empty())
    {   // What the triplets play now, at the right of the title's line: "DRUMS big triplets   BASS rolling"
        const auto a = pressureArea();
        float right = a.getRight() - pad;
        g.setFont (font (11.5f));
        auto word = [&] (const std::string& t, Color c, float before)
        {
            const float w = kit::textWidth (t, font (11.5f)) + 1.0f;
            g.setColour (c);
            g.drawText (t, Box { right - w, 4.0f, w, 16.0f }, kit::Align::right, false);
            right -= w + before;
        };
        word (pressureText (1), bassLevel == 0 ? colours::dimText : colours::text, 4.0f);
        word ("BASS", colours::dimText, 11.0f);
        word (pressureText (0), level == 0 ? colours::dimText : colours::text, 4.0f);
        word ("DRUMS", colours::dimText, 0.0f);
    }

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
        const float x = variationArea().x + pad, x2 = variationArea().x + 122, right = variationArea().getRight() - pad;
        keyedByCaption.setBounds (Box { x, choiceY, 102, 15 });
        place (keyedBy, Box { x, row1, 102, controlH });
        place (clearAll, Box { x2, row1, right - x2, controlH });
        amount.setBounds (Box { x, row2, 103, controlH });
        fills.setBounds (Box { x2, row2, right - x2 + 1, controlH });
    }
    {
        const auto a = pressureArea();
        place (pressureSource, Box { a.x + pad, choiceY, 108, choiceH });
        addsCaption.setBounds (Box { a.x + 128, choiceY, 150, 15 });
        for (int i = 0; i < 3; ++i)
            place (getAdds (i), Box { a.x + 128 + (float) i * 80.5f, row1, 73, controlH });
        threshold.setBounds (Box { a.x + pad, row2, 109, controlH });          // ends under SOURCE
        polyThreshold.setBounds (Box { a.x + 128, row2, 109, controlH });      // begins under the buttons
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
