#include "Controls.h"
#include "../Presets.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace jung::window
{
//==============================================================================
// Context

std::string Context::shownValue (int index, float real)
{
    const auto& p = info (index);
    if (p.text != params::TextStyle::number)
        return p.textFor (real);
    const float a = std::abs (real);
    const int decimals = a >= 100.0f ? 0 : a >= 10.0f ? 1 : 2;
    char buffer[48];
    std::snprintf (buffer, sizeof (buffer), "%.*f", decimals, (double) real);
    std::string s = buffer;
    if (! p.unit.empty())
        s += " " + p.unit;
    return s;
}

void Context::remove (Synced& s)
{
    synced.erase (std::remove (synced.begin(), synced.end(), &s), synced.end());
}

void Context::syncAll()
{
    for (auto* s : synced)
        s->sync();
}

//==============================================================================
// Knob

Knob::Knob (Context& c, std::string_view paramId, std::string text, bool isBipolar)
    : Synced (c), index (Context::indexOf (paramId)), caption (std::move (text)), bipolar (isBipolar)
{
    context.bindings.insert (std::string (paramId));
    if (index >= 0)
    {
        setTooltip (Context::info (index).name);
        position = context.normalised (index);
    }
}

void Knob::sync()
{
    if (index < 0)
        return;
    const float n = context.normalised (index);
    if (std::abs (n - position) > 1.0e-6f)
    {
        position = n;
        repaint();
    }
}

void Knob::paint (Painter& g)
{
    const bool bare = caption.empty();   // a knob without caption (the mod slots' AMOUNT): the dial fills it
    const Box dial { 0.0f, 0.0f, getWidth(), getHeight() - (bare ? 0.0f : 16.0f) };
    drawKnob (g, dialHeight > 0.0f ? Box { 0.0f, 0.0f, getWidth(), dialHeight } : dial, position, bipolar, isEnabled(), played);
    const Box captionArea { -6.0f, getHeight() - 16.0f, getWidth() + 12.0f, 16.0f };
    g.setFont (font (11.5f));
    if (bare)
        return;
    if (valueCaption && index >= 0)   // 1.2.1: the value is the caption; it only brightens while the knob moves
    {
        g.setColour (dragging ? colours::text : isEnabled() ? colours::dimText : colours::dimText.withAlpha (0.5f));
        g.drawText (captionText(), captionArea, kit::Align::centred, false);
    }
    else if (played >= 0.0f && index >= 0 && (dragging || captionText() != caption))
    {
        g.setColour (colours::text);
        g.setFont (font (12.5f, true));
        g.drawText (captionText(), captionArea, kit::Align::centred, false);
    }
    else if (dragging && index >= 0)
    {
        g.setColour (colours::text);
        const float v = context.real (index);
        g.drawText (textOf ? textOf (v) : Context::shownValue (index, v), captionArea, kit::Align::centred, false);
    }
    else
    {
        g.setColour (isEnabled() ? colours::dimText : colours::dimText.withAlpha (0.5f));
        g.drawText (caption, captionArea, kit::Align::centred, false);
    }
}

void Knob::setPlayed (float normalised, const std::string& restText)
{
    rest = restText;
    if (std::abs (normalised - played) > 1.0e-4f)
    {
        played = normalised;
        repaint();
    }
}

std::string Knob::captionText() const
{
    if (played >= 0.0f && index >= 0)
    {
        const auto text = Context::shownValue (index, Context::info (index).fromNormalised (played));
        return text == rest && ! dragging ? caption : text;
    }
    if (! valueCaption || index < 0)
        return caption;
    const float v = context.real (index);
    return textOf ? textOf (v) : Context::shownValue (index, v);
}

void Knob::mouseDown (const kit::Mouse&)
{
    if (index < 0)
        return;
    dragging = true;
    dragStart = context.normalised (index);
    context.beginEdit (index);
    repaint();
}

void Knob::mouseDrag (const kit::Mouse& m)
{
    if (! dragging)
        return;
    // Up or right raises; 250 points of travel cover the whole range (Shift: ten times finer).
    const float travel = m.distanceFromDragStartX() - m.distanceFromDragStartY();
    const float perPoint = (m.mods.shift ? 0.1f : 1.0f) / 250.0f;
    context.setNormalised (index, std::clamp (dragStart + travel * perPoint, 0.0f, 1.0f));
    sync();
    repaint();
    if (caption.empty())   // a knob without caption shows its value beside it
        if (auto* t = findTipHost())
        {
            const float v = context.real (index);
            t->showValue (*this, textOf ? textOf (v) : Context::shownValue (index, v));
        }
}

void Knob::mouseUp (const kit::Mouse&)
{
    if (! dragging)
        return;
    dragging = false;
    context.endEdit (index);
    if (caption.empty())
        if (auto* t = findTipHost())
            t->hideValue();
    repaint();
}

void Knob::mouseDoubleClick (const kit::Mouse&)
{
    if (index < 0)
        return;
    context.setNormalisedOnce (index, Context::info (index).defaultNormalised());
    sync();
}

void Knob::dragBy (float pixels)
{
    if (index < 0)
        return;
    context.beginEdit (index);
    context.setNormalised (index, std::clamp (context.normalised (index) + pixels / 250.0f, 0.0f, 1.0f));
    context.endEdit (index);
    sync();
}

//==============================================================================
// Slider

Slider::Slider (Context& c, std::string_view paramId, std::string text, float width)
    : Synced (c), index (Context::indexOf (paramId)), caption (std::move (text)), captionWidth (width)
{
    context.bindings.insert (std::string (paramId));
    if (index >= 0)
    {
        setTooltip (Context::info (index).name);
        position = context.normalised (index);
    }
}

void Slider::sync()
{
    if (index < 0)
        return;
    if (const float n = context.normalised (index); std::abs (n - position) > 1.0e-6f)
    {
        position = n;
        repaint();
    }
}

std::string Slider::captionText() const
{
    if (! dragging || index < 0)
        return caption;
    const float v = context.real (index);
    return textOf ? textOf (v) : Context::shownValue (index, v);
}

void Slider::paint (Painter& g)
{
    g.setFont (font (11.5f));
    g.setColour (dragging ? colours::text : colours::dimText);
    g.drawFittedText (captionText(), Box { 0.0f, 0.0f, captionWidth - 4.0f, getHeight() }, kit::Align::left, 0.8f);
    drawSlider (g, trackArea(), position);
}

void Slider::mouseDown (const kit::Mouse& m)
{
    if (index < 0)
        return;
    dragging = true;
    context.beginEdit (index);
    // On the track (not on the cap or the name): the cap goes there, and the drag goes on from there
    const auto t = trackArea();
    if (m.position.x >= t.x && std::abs (m.position.x - capCentre()) > capWidth * 0.5f)
        context.setNormalised (index, std::clamp ((m.position.x - t.x - capWidth * 0.5f) / (t.w - capWidth), 0.0f, 1.0f));
    dragStart = context.normalised (index);
    sync();
    repaint();
}

void Slider::mouseDrag (const kit::Mouse& m)
{
    if (! dragging)
        return;
    const float perPoint = (m.mods.shift ? 0.1f : 1.0f) / (trackArea().w - capWidth);   // the cap follows the hand (Shift: finer)
    context.setNormalised (index, std::clamp (dragStart + m.distanceFromDragStartX() * perPoint, 0.0f, 1.0f));
    sync();
    repaint();
}

void Slider::mouseUp (const kit::Mouse&)
{
    if (! dragging)
        return;
    dragging = false;
    context.endEdit (index);
    repaint();
}

void Slider::mouseDoubleClick (const kit::Mouse&)
{
    if (index < 0)
        return;
    context.setNormalisedOnce (index, Context::info (index).defaultNormalised());
    sync();
}

//==============================================================================
// Choice

Choice::Choice (Context& c, std::string_view paramId, std::string text)
    : Synced (c), index (Context::indexOf (paramId)), caption (std::move (text))
{
    context.bindings.insert (std::string (paramId));
    if (index >= 0)
    {
        const auto& p = Context::info (index);
        for (size_t i = 0; i < p.choices.size(); ++i)
            box.addItem (p.choices[i], (int) i + 1);
        box.setTooltip (p.name);
        box.setSelectedId ((int) std::lround (context.real (index)) + 1);
        box.onChange = [this]
        {
            if (box.getSelectedId() > 0)
                context.setRealOnce (index, (float) (box.getSelectedId() - 1));
        };
    }
    addAndMakeVisible (box);
}

void Choice::sync()
{
    if (index < 0)
        return;
    const int id = (int) std::lround (context.real (index)) + 1;
    if (id != box.getSelectedId())
        box.setSelectedId (id);
}

void Choice::resized()
{
    box.setBounds (caption.empty() ? getLocalBox() : Box { 0.0f, 15.0f, getWidth(), 26.0f });
}

void Choice::paint (Painter& g)
{
    if (caption.empty())
        return;
    g.setFont (font (11.5f));
    g.setColour (colours::dimText);
    g.drawText (caption, Box { captionInset, 0.0f, getWidth() - captionInset, 15.0f }, kit::Align::left, false);
}

//==============================================================================
// ChoiceButtons

ChoiceButtons::ChoiceButtons (Context& c, std::string_view paramId, std::vector<std::string> labels, bool isVertical)
    : Synced (c), index (Context::indexOf (paramId)), vertical (isVertical)
{
    context.bindings.insert (std::string (paramId));
    const int n = (int) labels.size();
    for (int i = 0; i < n; ++i)
    {
        auto b = std::make_unique<kit::TextButton> (labels[(size_t) i]);
        styleButton (*b);
        b->setColours (colours::control, colours::accent, colours::text, colours::black);
        if (index >= 0)
        {
            const auto& p = Context::info (index);
            b->setTooltip (p.name + ": " + (i < (int) p.choices.size() ? p.choices[(size_t) i] : labels[(size_t) i]));
        }
        int edges = 0;
        if (vertical)
            edges = (i > 0 ? kit::TextButton::top : 0) | (i + 1 < n ? kit::TextButton::bottom : 0);
        else
            edges = (i > 0 ? kit::TextButton::left : 0) | (i + 1 < n ? kit::TextButton::right : 0);
        b->setConnectedEdges (edges);
        b->onClick = [this, i] { if (index >= 0) { context.setRealOnce (index, (float) i); sync(); } };
        addAndMakeVisible (*b);
        buttons.push_back (std::move (b));
    }
    sync();
}

void ChoiceButtons::sync()
{
    if (index < 0)
        return;
    const int c = std::clamp ((int) std::lround (context.real (index)), 0, (int) buttons.size() - 1);
    if (c == chosen)
        return;
    chosen = c;
    for (int i = 0; i < (int) buttons.size(); ++i)
        buttons[(size_t) i]->setToggleState (i == chosen);
}

void ChoiceButtons::resized()
{
    const int n = (int) buttons.size();
    auto r = getLocalBox();
    for (int i = 0; i < n; ++i)
    {
        if (vertical)
            buttons[(size_t) i]->setBounds (r.removeFromTop (i + 1 < n ? std::floor (getHeight() / (float) n) : r.h));
        else
            buttons[(size_t) i]->setBounds (r.removeFromLeft (i + 1 < n ? std::floor (getWidth() / (float) n) : r.w));
    }
}

//==============================================================================
// Stepper

Stepper::Stepper (Context& c, std::string_view paramId) : Synced (c), index (Context::indexOf (paramId))
{
    context.bindings.insert (std::string (paramId));
    for (auto* b : { &down, &up })
    {
        styleButton (*b);
        addAndMakeVisible (*b);
    }
    down.onClick = [this] { step (-1); };
    up.onClick = [this] { step (1); };
    if (index >= 0)
        setTooltip (Context::info (index).name);
    sync();
}

void Stepper::step (int by)
{
    if (index < 0)
        return;
    const auto& p = Context::info (index);
    context.setRealOnce (index, std::clamp (context.real (index) + (float) by, p.range.start, p.range.end));
    sync();
}

void Stepper::sync()
{
    if (index >= 0 && context.real (index) != shown)
    {
        shown = context.real (index);
        repaint();
    }
}

void Stepper::resized()
{
    down.setBounds (Box { boxW + gap, 0.0f, buttonW, getHeight() });
    up.setBounds (Box { boxW + 2.0f * gap + buttonW, 0.0f, buttonW, getHeight() });
}

void Stepper::paint (Painter& g)
{
    const Box r { 0.0f, 0.0f, boxW, getHeight() };
    g.setColour (colours::control);
    g.fillRoundedRect (r.reduced (0.5f), 5.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRect (r.reduced (0.5f), 5.0f, 1.0f);
    if (index >= 0)
    {
        g.setColour (colours::text);
        g.setFont (font (12.0f));
        g.drawText (Context::info (index).textFor (context.real (index)), r, kit::Align::centred, false);
    }
}

//==============================================================================
// ToggleButton

ToggleButton::ToggleButton (Context& c, std::string_view paramId, std::string text)
    : Synced (c), button (std::move (text)), index (Context::indexOf (paramId))
{
    context.bindings.insert (std::string (paramId));
    styleButton (button);
    if (index >= 0)
        button.setTooltip (Context::info (index).name);
    button.onClick = [this]
    {
        if (index >= 0)
        {
            context.setRealOnce (index, context.real (index) > 0.5f ? 0.0f : 1.0f);
            sync();
        }
    };
    addAndMakeVisible (button);
    sync();
}

void ToggleButton::sync()
{
    if (index >= 0)
        button.setToggleState (context.real (index) > 0.5f);
}

//==============================================================================
// LongPressButton

void LongPressButton::mouseDown (const kit::Mouse& m)
{
    downMs = kit::milliseconds();
    kit::TextButton::mouseDown (m);
}

void LongPressButton::mouseUp (const kit::Mouse& m)
{
    const bool isLong = kit::milliseconds() - downMs >= longMs;
    const bool inside = getLocalBox().contains (m.position);
    auto saved = std::move (onClick);   // the owner sets the state; no click of its own
    kit::TextButton::mouseUp (m);
    onClick = std::move (saved);
    if (inside)
    {
        if (isLong && onLongPress) onLongPress();
        else if (! isLong && onShortPress) onShortPress();
    }
}

//==============================================================================

void Caption::paint (Painter& g)
{
    g.setFont (font (size, bold));
    g.setColour (colour);
    g.drawText (text, getLocalBox(), align, false);
}

void styleButton (kit::TextButton& b)
{
    b.setColours (colours::control, colours::accent, colours::text, colours::black);
    b.setFont (font (12.5f));
}

int presetGroupOf (int preset)
{
    const auto& groups = presetGroups();
    for (size_t g = 0; g < groups.size(); ++g)
        for (const char* name : groups[g].presets)
            if (presetIndex (name) == preset)
                return (int) g;
    return -1;
}

void fillSampleMenu (kit::ComboBox& box, const std::vector<SampleInfo>& library, int noneItem, bool drum)
{
    box.clear();
    box.addItem ("Import audio file...", importMenuItem);   // 0.78.0
    if (drum)
        box.addItem ("Several sounds in this voice...", severalMenuItem);
    box.addSeparator();
    box.addItem ("(none)", noneItem);
    std::string heading = "-";
    for (size_t i = 0; i < library.size(); ++i)
    {
        const bool user = library[i].id.rfind (SampleLibrary::userPrefix, 0) == 0;
        const auto h = std::string (user ? "User - " : "") + (library[i].category.empty() ? std::string ("Other") : library[i].category);
        if (h != heading)
        {
            heading = h;
            box.addSectionHeading (h);
        }
        box.addItem (library[i].name, (int) i + 2);
    }
}

void fillPresetMenu (kit::ComboBox& box, int idOffset, int current, bool withNone)
{
    box.clear();
    if (withNone)
        box.addItem ("(none)", 1);
    const int highlight = presetGroupOf (current);
    const auto& groups = presetGroups();
    for (size_t g = 0; g < groups.size(); ++g)
    {
        std::vector<std::pair<std::string, int>> sub;
        for (const char* name : groups[g].presets)
            if (const int i = presetIndex (name); i >= 0)
                sub.push_back ({ name, i + idOffset });
        box.addSubMenu (groups[g].name, std::move (sub), (int) g == highlight);
    }
    if (current >= 0)
        box.setSelectedId (current + idOffset);
    else if (withNone)
        box.setSelectedId (1);
}
} // namespace jung::window
