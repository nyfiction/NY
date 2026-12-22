#include "Sequencer.h"
#include "../Engine/ParamIds.h"
#include "../Seq/GrooveModel.h"
#include "../Seq/GrooveParser.h"
#include <cmath>

namespace jung::window
{
namespace
{
    constexpr float patternsW = 400, variationW = 380, gap = 8, pad = 10, titleH = 24, sectionH = 98;
    std::string percent (float v) { return std::to_string ((int) std::lround (v * 100.0f)) + " %"; }
}

SequencerPanel::SequencerPanel (Context& c)
    : context (c),
      keyLow (c, id::patternKeyLow),
      swing (c, id::swing, "SWING"),
      amount (c, id::varAmount, "AMOUNT"),
      varMode (c, id::varMode, "KEYED BY"),
      varCycle (c, id::varCycle, "CYCLE"),
      pressureSource (c, id::patPressure, "SOURCE"),
      threshold (c, id::patThreshold, "LEVEL 1"),
      polyThreshold (c, id::patPolyThreshold, "LEVEL 2")
{
    for (auto* k : std::initializer_list<kit::Component*> { &grooveCaption, &keyLowCaption, &grooveBox, &keyLow, &swing, &amount,
                                                           &varMode, &varCycle, &clearAll, &pressureSource, &threshold, &polyThreshold })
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
    return { x, 0, getWidth() - x, sectionH };
}
Box SequencerPanel::meterBounds (int row) const
{
    const auto a = pressureArea();
    const float x = a.x + pad + 150 + 2 * Knob::width + 16;
    return { x, titleH + 18 + (float) row * 34, a.getRight() - x - pad, 12 };
}

Box SequencerPanel::padBounds (int pattern) const
{
    const float groupGap = 20, padGap = 6;
    const float padW = std::floor ((getWidth() - 2 * groupGap - 11 * padGap) / (float) numPatterns);
    const int group = pattern < 4 ? 0 : pattern < 8 ? 1 : 2;   // 4 verses, 4 choruses, 4 breaks
    return { (float) pattern * (padW + padGap) + (float) group * groupGap, sectionH + 24, padW, 58 };
}

void SequencerPanel::paint (Painter& g)
{
    drawSectionTitle (g, patternsArea(), "PATTERNS");
    drawSectionTitle (g, variationArea(), "VARIATION");
    drawSectionTitle (g, pressureArea(), "PRESSURE  -  aftertouch");

    const bool fives = context.live.polyKind == 1;
    auto meter = [&] (int row, const std::string& caption, float value, int lvl, const std::string& text, Color on)
    {
        const auto m = meterBounds (row);
        const Box label { m.x, m.y - 16.0f, m.w, 15.0f };
        g.setColour (colours::dimText);
        g.setFont (font (12.0f));
        g.drawText (caption, label, kit::Align::left, false);
        g.setColour (lvl == 0 ? colours::dimText : colours::text);
        g.drawText (text, label, kit::Align::right, false);
        g.setColour (colours::control);
        g.fillRoundedRect (m, 3.0f);
        // level 1: the colour toned down; level 2: full
        const Color lit = lvl == 1 ? Color { on.r * 0.8f + 0.12f, on.g * 0.8f + 0.12f, on.b * 0.8f + 0.12f, 1.0f } : on;
        g.setColour (lvl == 0 ? colours::dimText : lit);
        g.fillRoundedRect (Box { m.x, m.y, m.w * std::clamp (value, 0.0f, 1.0f), m.h }, 3.0f);
        g.setColour (colours::text.withAlpha (0.7f));
        g.fillRect (Box { m.x + m.w * shownLevel1 - 1.0f, m.y, 2.0f, m.h });
        g.setColour (colours::accent);
        g.fillRect (Box { m.x + m.w * shownLevel2 - 1.0f, m.y - 2.0f, 2.0f, m.h + 4.0f });
    };
    meter (0, "DRUMS", pressure, level,
           level == 0 ? "straight" : level == 1 ? (fives ? "polyrhythm 5s" : "polyrhythm 3s") : (fives ? "big 5s" : "big triplets"),
           colours::accent);
    meter (1, "BASS", bassPressure, bassLevel, bassLevel == 0 ? "as written" : bassLevel == 1 ? "human" : "rolling", colours::bass);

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
        const auto inner = r.reduced (8.0f, 5.0f);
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
        if (kit::textWidth (name, font (12.0f)) <= inner.w / 0.8f)
            g.drawFittedText (name, inner, kit::Align::bottomLeft, 0.8f);
        else
            g.drawWrapped (name, Box { inner.x, inner.getBottom() - 30.0f, inner.w, 30.0f }, kit::Align::topLeft);
    }
}

void SequencerPanel::resized()
{
    {
        const float x = patternsArea().x + pad;
        grooveCaption.setBounds (Box { x, titleH, 200, 15 });
        const float menuW = patternsW - 2 * pad - Knob::width - 12;
        grooveBox.setBounds (Box { x, titleH + 15, menuW, 26 });
        keyLowCaption.setBounds (Box { x, titleH + 44, 70, 26 });
        keyLow.setBounds (Box { x + 72, titleH + 44, 190, 26 });
        swing.setBounds (Box { x + menuW + 12, titleH, Knob::width, Knob::height });
    }
    {
        const float x = variationArea().x + pad;
        amount.setBounds (Box { x, titleH, Knob::width, Knob::height });
        varMode.setBounds (Box { x + Knob::width + 10, titleH + 2, 150, 41 });
        varCycle.setBounds (Box { x + Knob::width + 170, titleH + 2, 120, 41 });
        clearAll.setBounds (Box { x + Knob::width + 10, titleH + 46, 280, 26 });
    }
    {
        const float x = pressureArea().x + pad;
        pressureSource.setBounds (Box { x, titleH + 2, 150, 41 });
        threshold.setBounds (Box { x + 154, titleH, Knob::width, Knob::height });
        polyThreshold.setBounds (Box { x + 154 + Knob::width + 2, titleH, Knob::width, Knob::height });
    }
    for (int i = 0; i < numPatterns; ++i)
    {
        const auto b = padBounds (i);
        clearButtons[(size_t) i].setBounds (Box { b.x, b.getBottom() + 3, b.w, 20 });
    }
}
} // namespace jung::window
