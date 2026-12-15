#include "Toolbar.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>

namespace wuv
{
namespace
{
std::unique_ptr<ui::Component> pill (const std::string& text, const std::string& tip)
{
    auto b = std::make_unique<ui::TextButton> (text);
    b->setTooltip (tip);
    return b;
}
constexpr float fadeWidth = 48, cornerSize = 14;
}

// A fade button: draws its fade's curve; the tiny triangle in its bottom-right corner opens the curve menu
class Toolbar::FadeButton : public ui::Component
{
public:
    FadeButton (bool in, Toolbar& t) : fadeIn (in), owner (t)
    {
        setTooltip (std::string (in ? "Fade in" : "Fade out") + " the selection (" + (in ? "Opt-Cmd-I" : "Opt-Cmd-O")
                    + "); the corner: choose its curve");
    }
    bool fadeIn, inCorner = false, overCorner = false, over = false, down = false;
    Toolbar& owner;
    std::function<void()> onClick;
    ui::Box corner() const { auto b = getLocalBox(); return b.removeFromRight (cornerSize).removeFromBottom (cornerSize); }
    void mouseDown (const ui::Mouse& e) override { inCorner = corner().contains (e.position); down = true; repaint(); }
    void mouseUp (const ui::Mouse& e) override
    {
        down = false;
        repaint();
        if (getLocalBox().contains (e.position) && onClick) onClick();
    }
    void mouseMove (const ui::Mouse& e) override { const bool c = corner().contains (e.position); if (c != overCorner) { overCorner = c; repaint(); } }
    void mouseEnter (const ui::Mouse& e) override { over = true; overCorner = corner().contains (e.position); repaint(); }
    void mouseExit (const ui::Mouse&) override { over = false; overCorner = false; repaint(); }
    void paint (ui::Painter& g) override
    {
        auto r = getLocalBox().reduced (0.5f);
        g.setColour (down && ! inCorner ? colours::button.brighter (0.2f) : over && ! overCorner ? colours::button.brighter (0.1f) : colours::button);
        g.fillRoundedRect (r, 6.0f);
        g.setColour (ui::argb (0xff33373f));
        g.drawRoundedRect (r, 6.0f, 1.0f);
        const float alpha = isEnabled() ? 1.0f : 0.35f;
        // the curve, as gain over time (rising for a fade in, falling for a fade out)
        const auto curve = owner.curveOf ? owner.curveOf (fadeIn) : FadeCurve::sCurve;
        auto graph = r.reduced (8.0f, 7.0f).withTrimmedRight (6.0f);
        ui::PathBuilder line, fill;
        fill.moveTo ({ graph.getX(), graph.getBottom() });
        for (int i = 0; i <= 40; ++i)
        {
            const float x = (float) i / 40.0f;
            const float gain = fadeGain (curve, fadeIn ? x : 1.0f - x);
            const float px = graph.getX() + x * graph.getWidth(), py = graph.getBottom() - gain * graph.getHeight();
            if (i == 0) line.moveTo ({ px, py }); else line.lineTo ({ px, py });
            fill.lineTo ({ px, py });
        }
        fill.lineTo ({ graph.getRight(), graph.getBottom() });
        fill.close();
        g.setColour (colours::accent.withAlpha (0.28f * alpha));
        g.fillPath (fill);
        g.setColour (colours::accentLight.withAlpha (alpha));
        g.strokePath (line, 1.8f);
        // the corner: a tiny triangle (the curve menu)
        auto c = corner();
        if (overCorner && isEnabled())
        {
            g.setColour (colours::buttonOn);
            g.fillRoundedRect (c.reduced (1.0f), 3.0f);
        }
        ui::PathBuilder tri;
        tri.moveTo ({ c.getCentreX() - 3.5f, c.getCentreY() - 1.5f });
        tri.lineTo ({ c.getCentreX() + 3.5f, c.getCentreY() - 1.5f });
        tri.lineTo ({ c.getCentreX(), c.getCentreY() + 2.5f });
        tri.close();
        g.setColour ((overCorner ? colours::text : colours::muted).withAlpha (alpha));
        g.fillPath (tri);
    }
};

// The chain selector: refills itself (the user's saved chains may have changed) just before it opens
class Toolbar::ChainBox : public ui::ComboBox
{
public:
    std::function<void()> beforePopup;
    void mouseDown (const ui::Mouse&) override { if (beforePopup) beforePopup(); showPopup(); }
};

// The file and edit buttons in the top bar (1.0.21): laid out in a row, separators where a gap is wide
class Toolbar::FileGroup : public ui::Component
{
public:
    explicit FileGroup (Toolbar& t) : owner (t) {}
    Toolbar& owner;
    void resized() override;
    void paint (ui::Painter& g) override
    {
        g.setColour (ui::argb (0xff33373f));
        for (auto& it : owner.items)
            if (it.top && it.gapBefore >= 13 && it.button->getX() > 4)
                g.fillRect (it.button->getX() - 7, it.button->getBox().getCentreY() - 10, 1, 20);
    }
};

namespace
{
// the toolbar's three kinds of button: their click action and toggle state
std::function<void()>* clickOf (ui::Component& c)
{
    if (auto* b = dynamic_cast<IconButton*> (&c)) return &b->onClick;
    if (auto* b = dynamic_cast<ui::TextButton*> (&c)) return &b->onClick;
    if (auto* b = dynamic_cast<Toolbar::FadeButton*> (&c)) return &b->onClick;
    return nullptr;
}
void setToggle (ui::Component& c, bool on)
{
    if (auto* b = dynamic_cast<IconButton*> (&c)) b->setToggleState (on);
    else if (auto* t = dynamic_cast<ui::TextButton*> (&c)) t->setToggleState (on);
}
}

Toolbar::~Toolbar() = default;

Toolbar::Toolbar (ui::Commands& cm) : commands (cm)
{
    // tooltips: what the button does, then its shortcut as the commands give it ("Cut (Cmd-X)"; set again in refresh,
    // once the commands have their target; until then the usual keys)
    auto icon = [&] (Icon i, const char* tip, int id, const char* keys)
    {
        auto b = std::make_unique<IconButton> (i, std::string (tip) + " (" + keys + ")");
        tips.push_back ({ b.get(), id, tip, {}, keys });
        return b;
    };
    // the top bar's (1.0.21)
    add (icon (Icon::open, "Open", cmd::open, "Cmd-O"), cmd::open, 0, true);
    add (icon (Icon::save, "Save", cmd::save, "Cmd-S"), cmd::save, 0, true);
    add (icon (Icon::undo, "Undo", cmd::undo, "Cmd-Z"), cmd::undo, 13, true);
    add (icon (Icon::redo, "Redo", cmd::redo, "Shift-Cmd-Z"), cmd::redo, 0, true);
    add (icon (Icon::cut, "Cut", cmd::cut, "Cmd-X"), cmd::cut, 13, true);
    add (icon (Icon::copy, "Copy", cmd::copy, "Cmd-C"), cmd::copy, 0, true);
    add (icon (Icon::paste, "Paste", cmd::paste, "Cmd-V"), cmd::paste, 0, true);
    add (icon (Icon::del, "Delete", cmd::del, "Delete"), cmd::del, 0, true);
    add (icon (Icon::crop, "Crop to selection", cmd::crop, "Cmd-T"), cmd::crop, 0, true);
    // the toolbar's own
    add (icon (Icon::zoomIn, "Zoom in", cmd::zoomIn, "Cmd-="), cmd::zoomIn);
    add (icon (Icon::zoomOut, "Zoom out", cmd::zoomOut, "Cmd-minus"), cmd::zoomOut);
    add (icon (Icon::zoomSel, "Zoom to selection", cmd::zoomSel, "Cmd-E"), cmd::zoomSel);
    add (icon (Icon::zoomFit, "Show the whole file", cmd::zoomFit, "Cmd-0"), cmd::zoomFit);
    add (std::make_unique<IconButton> (Icon::marker, "Add a marker at the cursor (M); a region from the selection: R"), cmd::addMarker);
    add (std::make_unique<IconButton> (Icon::snapZero, "Snap to zero: selections snap to the nearest zero crossing (no clicks at the edges); on when lit"), cmd::snapToZero, 13);
    add (pill ("Normalize", "Normalize the selection (or the whole file)"), cmd::normalize, 6);
    // 0.19.0 (the owner): a labelled Silence (it was an icon after Crop); off without a selection
    add (pill ("Silence", "Silence the selection (Cmd-L); needs a selection"), cmd::silence, 6);
    tips.push_back ({ items.back().button.get(), cmd::silence, "Silence the selection", "; needs a selection", "Cmd-L" });
    add (std::make_unique<FadeButton> (true, *this), cmd::fadeIn, 6);
    add (std::make_unique<FadeButton> (false, *this), cmd::fadeOut, 6);
    auto effects = pill ("Effects", "Built-in effects with live preview");
    static_cast<ui::TextButton&> (*effects).setColours (colours::button);   // 1.1.0: a menu stays dark (the keys are cream)
    add (std::move (effects), cmd::effectsMenu, 6);
    fileGroup = std::make_unique<FileGroup> (*this);
    for (auto& it : items)
    {
        if (it.top) fileGroup->addAndMakeVisible (*it.button); else addAndMakeVisible (*it.button);
        const auto id = it.id;
        if (auto* click = clickOf (*it.button)) *click = [this, id] { commands.invoke (id); };
    }
    // the fade buttons: the corner opens their curve menu, the rest fades
    for (auto& it : items)
        if (auto* fb = dynamic_cast<FadeButton*> (it.button.get()))
            fb->onClick = [this, fb, id = it.id]
            {
                if (fb->inCorner) { if (showCurveMenu) showCurveMenu (fb->fadeIn, *fb); }
                else commands.invoke (id);
            };
    // the effect chain selector, Apply, and the chain editor
    chainBox = std::make_unique<ChainBox>();
    chainBox->setTooltip ("The effect chain Apply runs (it stays chosen: one press per recording)");
    chainBox->setTextWhenNothingSelected ("Choose a chain...");
    chainBox->beforePopup = [this] { fillChains(); };
    chainBox->onChange = [this]
    {
        const int i = chainBox->getSelectedId() - 1;
        if (! (i >= 0 && i < (int) chainNames.size())) return;
        chosenChain = chainNames[(size_t) i];
        if (onChainChosen) onChainChosen (chosenChain);
        updateBreathButton();
        refresh();
    };
    applyChain = std::make_unique<ui::TextButton> ("Apply");
    applyChain->setTooltip ("Run the chosen chain on the selection, or the whole file (Shift-Cmd-A)");
    tips.push_back ({ applyChain.get(), cmd::applyToolbarChain, "Run the chosen chain on the selection, or the whole file", {}, "Shift-Cmd-A" });
    applyChain->onClick = [this] { commands.invoke (cmd::applyToolbarChain); };
    editChain = std::make_unique<IconButton> (Icon::chainEdit, "Open the chain in the Effect Chain window: see or change its steps, presets, save your own");
    editChain->onClick = [this] { if (onEditChain) onEditChain (chosenChain); };
    editChain->setFramed (true);
    for (auto* c : std::initializer_list<ui::Component*> { chainBox.get(), applyChain.get(), editChain.get() }) addAndMakeVisible (*c);
    breathButton = std::make_unique<IconButton> (Icon::breath, "Breath Reduction: off");
    breathButton->setOnLooksPrimary (true);   // (1.0.14, the owner: on, it looks like Apply)
    breathButton->onClick = [this]
    {
        setBreathOn (! breathActive);
        if (onBreathToggled) onBreathToggled (breathActive);
    };
    addChildComponent (*breathButton);
}

void Toolbar::setBreathOn (bool on)
{
    breathActive = on;
    breathButton->setToggleState (on);
    breathButton->setTooltip (on ? "Breath Reduction: on (Apply turns breaths down; click to turn it off)"
                                 : "Breath Reduction: off (click to turn it on)");
}

void Toolbar::updateBreathButton()
{
    const bool show = chainHasBreath && ! chosenChain.empty() && chainHasBreath (chosenChain);
    if (show == breathShown) return;
    breathShown = show;
    breathButton->setVisible (show);
    resized();
    repaint();
}

void Toolbar::fillChains()
{
    if (! listChains) return;
    chainBox->clear();
    chainNames.clear();
    std::string group;
    for (const auto& c : listChains())
    {
        if (c.group != group) { group = c.group; chainBox->addSectionHeading (group); }
        chainNames.push_back (c.name);
        chainBox->addItem (c.name, (int) chainNames.size());
    }
    const auto found = std::find (chainNames.begin(), chainNames.end(), chosenChain);
    chainBox->setSelectedId (found != chainNames.end() ? (int) (found - chainNames.begin()) + 1 : 0);
}

void Toolbar::setChainSelection (const std::string& name)
{
    chosenChain = name;
    fillChains();
    updateBreathButton();
    refresh();
}

void Toolbar::add (std::unique_ptr<ui::Component> b, int id, int gap, bool top)
{
    items.push_back ({ std::move (b), id, gap, top });
}

void Toolbar::refresh()
{
    for (auto& it : items)
    {
        const auto info = commands.info (it.id);
        it.button->setEnabled (info.enabled);
        setToggle (*it.button, info.ticked);
        if (dynamic_cast<FadeButton*> (it.button.get()) != nullptr) it.button->repaint();   // its curve may have changed
    }
    if (applyChain != nullptr)
        applyChain->setEnabled (commands.info (cmd::applyToolbarChain).enabled);
    for (auto& t : tips)
    {
        const auto keys = commands.shortcutText (t.id);
        t.button->setTooltip (t.before + " (" + (keys.empty() ? t.keys : keys) + ")" + t.after);
    }
}

void Toolbar::paint (ui::Painter& g)
{
    g.fillAll (colours::window);
    g.setColour (colours::line);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, getWidth());
    // separators
    g.setColour (ui::argb (0xff33373f));
    if (chainBox != nullptr)
        g.fillRect (chainBox->getX() - 7, chainBox->getBox().getCentreY() - 10, 1, 20);
    for (auto& it : items)
        if (! it.top && it.gapBefore >= 13 && it.button->getX() > 20)
            g.fillRect (it.button->getX() - 7, it.button->getBox().getCentreY() - 10, 1, 20);
}

namespace
{
constexpr float applyW = 58, editW = 32, breathW = 32, minChainBox = 180, maxChainBox = 300, buttonH = 30;
float itemWidth (ui::Component& b)
{
    if (auto* tb = dynamic_cast<ui::TextButton*> (&b))
        return std::round (ui::textWidth (tb->getButtonText(), uiFont (13.0f, true))) + 22;
    return dynamic_cast<Toolbar::FadeButton*> (&b) != nullptr ? fadeWidth : 30;
}
}

ui::Component& Toolbar::fileButtons() { return *fileGroup; }

float Toolbar::fileButtonsWidth() const
{
    float x = 0;
    bool first = true;
    for (auto& it : items)
        if (it.top) { x += (first ? 0.0f : (float) it.gapBefore) + itemWidth (*it.button) + 2; first = false; }
    return x - 2;
}

void Toolbar::FileGroup::resized()
{
    float x = 0;
    bool first = true;
    const float y = std::round ((getHeight() - buttonH) / 2);
    for (auto& it : owner.items)
        if (it.top)
        {
            if (! first) x += (float) it.gapBefore;
            first = false;
            const float w = itemWidth (*it.button);
            it.button->setBounds (x, y, w, buttonH);
            x += w + 2;
        }
}

// the one row: the buttons from the left, then (the group on the right) Effects, the chain box at its narrowest,
// Breath (room kept even when hidden, so a chain with it never needs more), Apply and the editor
float Toolbar::minimumWidth() const
{
    float x = 10;
    bool first = true;
    for (auto& it : items)
        if (! it.top) { x += (first ? 0.0f : (float) it.gapBefore) + itemWidth (*it.button) + 2; first = false; }
    return std::ceil (x + 11 + minChainBox + 4 + breathW + 4 + applyW + 4 + editW + layout::rightMargin);
}

void Toolbar::resized()
{
    // 1.0.20 (the owner): Effects and what follows it (the chain selector, Breath, Apply, the editor) sit together at
    // the right end, the editor ending on layout::rightMargin; everything before Effects stays on the left
    const auto row = getLocalBox().removeFromTop (rowHeight).reduced (10, 6);
    const size_t effects = items.size() - 1;   // the last item: Effects
    float x = row.getX();
    bool first = true;
    for (size_t i = 0; i < effects; ++i)
    {
        auto& it = items[i];
        if (it.top) continue;
        if (! first) x += (float) it.gapBefore;
        first = false;
        const float w = itemWidth (*it.button);
        it.button->setBounds (x, row.getY(), w, row.getHeight());
        x += w + 2;
    }
    const float leftEnd = x + (float) items[effects].gapBefore;
    const float right = getWidth() - layout::rightMargin;
    const float effectsW = itemWidth (*items[effects].button);
    const float breath = breathShown ? breathW + 4 : 0.0f;
    const float fixed = effectsW + 11 + 4 + breath + applyW + 4 + editW;
    const float boxW = std::clamp (right - leftEnd - fixed, minChainBox, maxChainBox);
    x = right - fixed - boxW;
    items[effects].button->setBounds (x, row.getY(), effectsW, row.getHeight());
    x += effectsW + 11;
    chainBox->setBounds (x, row.getY(), boxW, row.getHeight());
    x += boxW + 4;
    if (breathShown) { breathButton->setBounds (x, row.getY(), breathW, row.getHeight()); x += breathW + 4; }
    applyChain->setBounds (x, row.getY(), applyW, row.getHeight());
    editChain->setBounds (x + applyW + 4, row.getY(), editW, row.getHeight());
}
} // namespace wuv
