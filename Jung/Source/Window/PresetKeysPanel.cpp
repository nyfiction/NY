#include "PresetKeysPanel.h"
#include "../Text.h"

#include <algorithm>
#include <cmath>

namespace jung::window
{
namespace
{
    constexpr int boxW = 400, rowH = 30, headH = 74, footH = 52;

    bool isBlackKey (int note)
    {
        const int pc = ((note % 12) + 12) % 12;
        return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    }
}

PresetKeysPanel::PresetKeysPanel (Context& c) : context (c)
{
    setWantsKeyboardFocus (true);
    for (int k = 0; k < JungEngine::maxPresetKeyboardKeys; ++k)
    {
        auto& b = boxes[(size_t) k];
        b = std::make_unique<kit::ComboBox>();
        fillPresetMenu (*b, 2, -1, true);   // 0.57.0: by genre
        b->onChange = [this, k]
        {
            if (second)
                context.engine.setPresetForKey2 (k, boxes[(size_t) k]->getSelectedId() - 2);
            else
                context.engine.setPresetForKey (k, boxes[(size_t) k]->getSelectedId() - 2);
            refresh();
        };
        addHidden (*b);
    }
    defaultButton.onClick = [this]
    {
        if (second)
            context.engine.resetPresetKeys2();
        else
            context.engine.resetPresetKeys();
        refresh();
    };
    doneButton.onClick = [this] { close(); };
    styleButton (defaultButton);
    styleButton (doneButton);
    addAndMakeVisible (defaultButton);
    addAndMakeVisible (doneButton);
}

std::string PresetKeysPanel::keyName (int key)
{
    return text::noteName (JungEngine::presetKeyLow + key, 3);
}

int PresetKeysPanel::rows() const
{
    return second ? context.engine.numPresetKeyboardKeys() : JungEngine::numPresetKeys;
}

int PresetKeysPanel::rowHeight() const
{
    const int room = (int) getHeight() - 32 - headH - footH;   // 19 presets fit at 30 (the window is 728 high)
    return std::clamp (room / std::max (1, rows()), 20, rowH);
}

std::string PresetKeysPanel::rowKeyName (int k) const
{
    return second ? text::noteName (JungEngine::presetKeyboardLow + k, 3) : keyName (k);
}

Box PresetKeysPanel::box() const
{
    const float h = (float) (headH + rows() * rowHeight() + footH);
    return { std::floor ((getWidth() - (float) boxW) / 2.0f), std::floor ((getHeight() - h) / 2.0f), (float) boxW, h };
}

void PresetKeysPanel::open()
{
    second = context.engine.isSecondKeyboardOn();
    for (int k = 0; k < JungEngine::maxPresetKeyboardKeys; ++k)
    {
        boxes[(size_t) k]->setVisible (k < rows());
        boxes[(size_t) k]->setTooltip ("The preset that key " + rowKeyName (k) + (second ? " on the preset keyboard" : "")
                                       + " loads. A preset another key has moves here, and that key gets this key's old preset.");
    }
    defaultButton.setTooltip (second ? "From C2 up, every preset in the preset menu's order, category by category"
                                     : "C3 = the first preset, C#3 = the second, ... (the preset menu's order)");
    resized();
    refresh();
    setVisible (true);
    toFront();
    grabKeyboardFocus();
}

void PresetKeysPanel::close()
{
    setVisible (false);
}

void PresetKeysPanel::refresh()
{
    for (int k = 0; k < rows(); ++k)   // 0.58.0: its genre highlighted
        fillPresetMenu (*boxes[(size_t) k], 2, second ? context.engine.getPresetForKey2 (k) : context.engine.getPresetForKey (k), true);
}

void PresetKeysPanel::paint (Painter& g)
{
    g.fillAll (colours::black.withAlpha (0.55f));
    const auto r = box();
    g.setColour (colours::panel);
    g.fillRoundedRect (r, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRect (r.reduced (0.5f), 8.0f, 1.0f);

    g.setColour (colours::accent);
    g.setFont (font (16.0f, true));
    g.drawText (second ? "PRESET KEYBOARD" : "PRESET KEYS", Box { r.x + 20.0f, r.y + 14.0f, r.w - 40.0f, 22.0f }, kit::Align::left);
    g.setColour (colours::dimText);
    g.setFont (font (12.0f));
    {
        const Box about { r.x + 20.0f, r.y + 38.0f, r.w - 40.0f, 30.0f };   // at most two lines
        g.save();
        g.clipTo (about);
        g.drawWrapped (second ? "KBD 2 is on: these keys on the preset keyboard load a preset (keys below C2 do nothing). Each preset can be on one key only."
                              : "With SWITCHING on, these keys load a preset. Each preset can be on one key only.",
                       about);
        g.restore();
    }

    g.setFont (font (13.5f, true));
    const int rh = rowHeight();
    for (int k = 0; k < rows(); ++k)
    {
        const bool black = isBlackKey ((second ? JungEngine::presetKeyboardLow : JungEngine::presetKeyLow) + k);
        g.setColour (black ? colours::dimText : colours::text);
        g.drawText (rowKeyName (k), Box { r.x + 20.0f, r.y + (float) (headH + k * rh), 50.0f, (float) (rh - 4) }, kit::Align::left);
    }
}

void PresetKeysPanel::resized()
{
    const auto r = box();
    const int rh = rowHeight();
    for (int k = 0; k < rows(); ++k)
        boxes[(size_t) k]->setBounds (Box { r.x + 76.0f, r.y + (float) (headH + k * rh), r.w - 96.0f, (float) (rh - 4) });
    const float y = r.getBottom() - (float) footH + 12.0f;
    doneButton.setBounds (Box { r.getRight() - 20.0f - 90.0f, y, 90.0f, 28.0f });
    defaultButton.setBounds (Box { r.x + 20.0f, y, 130.0f, 28.0f });
}

void PresetKeysPanel::mouseDown (const kit::Mouse& m)
{
    if (! box().contains (m.position))
        close();   // a click on the backdrop
}

bool PresetKeysPanel::keyPressed (const kit::Key& k)
{
    if (k.key == kit::Key::escape || k.key == kit::Key::returnKey)
    {
        close();
        return true;
    }
    return false;
}
} // namespace jung::window
