#include "Widgets.h"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace wuv::ui
{
WidgetColours& widgetColours()
{
    static WidgetColours c;
    return c;
}

namespace
{
Color dimmed (Color c, bool enabled) { return enabled ? c : withMultipliedAlpha (c, 0.45f); }
} // namespace

void paintRaised (Painter& g, Box r, Color face, float radius, bool over, bool down, bool enabled)
{
    auto c = face;
    if (! enabled) c = widgetColours().keyOff;   // unavailable: a dark grey key, whatever its colour (its text light grey)
    else if (down) c = c.darker (0.1f);
    else if (over) c = c.brighter (0.06f);
    // (the owner: halfway between that and flat) a 1 pt lip, a gentle top light, a faint top edge
    g.setColour (Color::black().withAlpha (enabled ? 0.45f : 0.25f));   // the lip (and the frame)
    g.fillRoundedRect (r, radius);
    auto faceBox = r.reduced (0.5f);
    if (! down) faceBox = faceBox.withHeight (faceBox.getHeight() - 1.0f);   // pressed: the face sinks onto the lip
    g.setGradient ({ 0.0f, faceBox.getY() }, c.brighter (0.03f), { 0.0f, faceBox.getBottom() }, c.darker (0.06f));
    g.fillRoundedRect (faceBox, radius - 0.5f);
    g.setColour (Color::white().withAlpha (enabled ? 0.3f : 0.12f));   // light catching the top edge
    g.fillRect (faceBox.getX() + radius, faceBox.getY() + 0.5f, faceBox.getWidth() - 2 * radius, 1.0f);
}

Box paintChassis (Painter& g, Box r, float footerHeight)
{
    g.setGradient ({ 0.0f, r.getY() }, argb (0xff3a3c41), { 0.0f, r.getBottom() }, argb (0xff2a2c30));
    g.fillRect (r);
    const auto inner = Box (r.getX() + 8.0f, r.getY() + 6.0f, r.getWidth() - 16.0f, r.getHeight() - 6.0f - (footerHeight > 0.0f ? footerHeight : 6.0f));
    g.setColour (argb (0xff1c1f24));   // (ends the gradient)
    g.fillRoundedRect (inner, 12.0f);
    g.setColour (Color::black().withAlpha (0.5f));
    g.raw().drawShadow (eacp::UI::ShadowShape (inner, 12.0f, { 0.0f, 1.0f }, 6.0f, 0.0f, true));
    g.setColour (Color::white().withAlpha (0.07f));   // light on the chassis' rim around it
    g.drawRoundedRect (inner.expanded (0.5f), 12.5f, 1.0f);
    return inner;
}

void paintScreen (Painter& g, Box r, Color middle, Color edge, float radius)
{
    // an old picture tube: a dark frame, the glass inset in it with big rounded corners, fading into the frame at its
    // edge, brighter towards the middle
    g.setColour (edge.darker (0.25f));   // the frame (a very dark brown)
    g.fillRoundedRect (r, radius);
    const float inset = std::round (std::clamp (std::min (r.getWidth(), r.getHeight()) * 0.03f, 6.0f, 20.0f));
    const auto glass = r.reduced (inset);
    const float corner = std::clamp (std::min (glass.getWidth(), glass.getHeight()) * 0.07f, 10.0f, 40.0f);
    // (the owner) each side a gentle arc, as an old picture tube: the corners sit on a box inside the glass, and each
    // side bulges out until its middle is 1 pt from the frame's outer edge (a quadratic curve peaks halfway to its
    // control point, so the control point lies twice as far out)
    const float bow = std::min (inset * 0.6f, 12.0f);
    const auto in = glass.reduced (bow);
    const auto peak = r.reduced (1.0f);
    const float cx = glass.getCentreX(), cy = glass.getCentreY(), c = std::min (corner, std::min (in.getWidth(), in.getHeight()) * 0.5f);
    auto beyond = [] (float peakAt, float from) { return 2.0f * peakAt - from; };
    PathBuilder tube;
    tube.moveTo ({ in.getX() + c, in.getY() });
    tube.quadTo (cx, beyond (peak.getY(), in.getY()), in.getRight() - c, in.getY());
    tube.quadTo (in.getRight(), in.getY(), in.getRight(), in.getY() + c);
    tube.quadTo (beyond (peak.getRight(), in.getRight()), cy, in.getRight(), in.getBottom() - c);
    tube.quadTo (in.getRight(), in.getBottom(), in.getRight() - c, in.getBottom());
    tube.quadTo (cx, beyond (peak.getBottom(), in.getBottom()), in.getX() + c, in.getBottom());
    tube.quadTo (in.getX(), in.getBottom(), in.getX(), in.getBottom() - c);
    tube.quadTo (beyond (peak.getX(), in.getX()), cy, in.getX(), in.getY() + c);
    tube.quadTo (in.getX(), in.getY(), in.getX() + c, in.getY());
    tube.close();
    const auto centre = glass.getCentre();
    g.raw().setGradient (eacp::UI::Gradient::radial (centre, middle, { centre.x + glass.getWidth() * 0.62f, centre.y }, edge));
    g.fillPath (tube);
    // (the owner: no outline) the glass fades into the frame over a few points: the outline stroked in the frame's own
    // colour, faint and wide to strong and narrow (outside the line it lands on the frame, where it can't be seen)
    const auto frame = edge.darker (0.25f);
    const float fade = std::min (4.0f, inset);
    g.save();
    g.clipTo (r);   // (near the arcs' middles the outer half of the strokes would reach past the frame)
    for (const auto& [width, alpha] : { std::pair { 2.0f, 0.3f }, std::pair { 1.3f, 0.35f }, std::pair { 0.6f, 0.5f } })
    {
        g.setColour (frame.withAlpha (alpha));   // (ends the gradient)
        g.strokePath (tube, fade * width);
    }
    g.restore();
}

// ------------------------------------------------------------------------------------------ Label
Label::Label (std::string t) : text (std::move (t)), font (uiFont (13.f)) { setInterceptsMouseClicks (false); }

void Label::paint (Painter& g)
{
    g.setFont (font);
    g.setColour (dimmed (colour, isEnabled()));
    if (wraps) g.drawWrapped (text, getLocalBox(), align);
    else g.drawText (text, getLocalBox(), align);
}

// ------------------------------------------------------------------------------------------ TextButton
TextButton::TextButton (std::string t) : text (std::move (t)) {}

void TextButton::setColours (std::optional<Color> background, std::optional<Color> backgroundOn, std::optional<Color> textColour,
                             std::optional<Color> textOn)
{
    bg = background; bgOn = backgroundOn; fg = textColour; fgOn = textOn;
    repaint();
}

void TextButton::paint (Painter& g)
{
    const auto& wc = widgetColours();
    const auto r = getLocalBox().reduced (0.5f);
    if (! toggled && (! bg || raised) && connected == 0)   // 1.1.0: a plain labelled button is a raised cream key
    {
        paintRaised (g, getLocalBox(), raised ? *bg : wc.cream, 6.0f, over, down, isEnabled());
        g.setFont (font.value_or (uiFont (std::min (13.f, getHeight() * 0.45f), true)));
        g.setColour (isEnabled() ? fg.value_or (wc.creamText) : wc.keyOffText);
        g.drawText (text, getLocalBox().reduced (4.f, 0.f).withHeight (getHeight() - (down ? 0.0f : 1.5f)), Align::centred);
        return;
    }
    auto c = toggled ? bgOn.value_or (wc.buttonOn) : bg.value_or (wc.button);
    if (! isEnabled()) c = toggled && bgOn ? wc.keyOff : withMultipliedAlpha (c, 0.5f);   // (a chosen cream key: dark grey)
    else if (down) c = c.brighter (0.2f);
    else if (over) c = c.brighter (0.1f);
    const float radius = 6.f;
    g.setColour (c);
    g.fillRoundedRect (r, radius);
    if (connected & left) g.fillRect (r.withWidth (radius));           // squared where it joins another button
    if (connected & right) g.fillRect (r.withLeft (r.getRight() - radius));
    g.setColour (toggled ? (bgOn ? bgOn->darker (0.35f) : withMultipliedAlpha (wc.accent, 0.6f)) : wc.border);
    g.drawRoundedRect (r, radius, 1.f);
    g.setFont (font.value_or (uiFont (std::min (13.f, getHeight() * 0.45f), true)));
    g.setColour (! isEnabled() && toggled && bgOn ? wc.keyOffText : dimmed (toggled ? fgOn.value_or (wc.accentLight) : fg.value_or (wc.textSoft), isEnabled()));
    g.drawText (text, getLocalBox().reduced (4.f, 0.f), Align::centred);
}

void TextButton::mouseUp (const Mouse& m)
{
    const bool inside = getLocalBox().contains (m.position);
    down = false;
    repaint();
    if (inside) click();
}

void TextButton::click()
{
    if (clickToggles) setToggleState (! toggled);
    if (onClick) onClick();
}

bool TextButton::keyPressed (const Key& k)
{
    if (k.key == ' ' || k.key == Key::returnKey) { click(); return true; }
    return false;
}

// ------------------------------------------------------------------------------------------ ToggleButton
ToggleButton::ToggleButton (std::string t) : text (std::move (t)) {}

void ToggleButton::paint (Painter& g)
{
    const auto& wc = widgetColours();
    const float s = std::min (16.f, getHeight() - 4.f);
    const Box tick { 2.f, (getHeight() - s) * 0.5f, s, s };
    g.setColour (wc.field);
    g.fillRoundedRect (tick, 4.f);
    g.setColour (state ? wc.accent : wc.border);
    g.drawRoundedRect (tick.reduced (0.5f), 4.f, 1.f);
    if (state)
    {
        g.setColour (dimmed (wc.accent, isEnabled()));
        g.drawPolyline ({ { tick.x + s * 0.25f, tick.y + s * 0.52f }, { tick.x + s * 0.43f, tick.y + s * 0.70f }, { tick.x + s * 0.76f, tick.y + s * 0.30f } }, 2.f);
    }
    g.setFont (uiFont (13.5f));
    g.setColour (dimmed (wc.textSoft, isEnabled()));
    g.drawText (text, getLocalBox().withTrimmedLeft (s + 9.f), Align::left);
}

void ToggleButton::mouseUp (const Mouse& m)
{
    if (! getLocalBox().contains (m.position)) return;
    setToggleState (! state);
    if (onClick) onClick();
}

// ------------------------------------------------------------------------------------------ PopupMenu
namespace
{
eacp::UI::PopupMenuStyle wuvMenuStyle()
{
    const auto& wc = widgetColours();
    eacp::UI::PopupMenuStyle s;
    s.background = wc.menu;
    s.outline = wc.border;
    s.text = wc.text;
    s.disabledText = withMultipliedAlpha (wc.muted, 0.6f);
    s.highlight = wc.accent;
    s.highlightedText = wc.menuHighlightText;
    s.separator = wc.border;
    s.tick = wc.accentLight;
    s.headerText = wc.muted;
    s.arrow = wc.muted;
    s.font = uiFont (13.5f);
    s.itemHeight = 24.f;
    return s;
}

std::vector<std::shared_ptr<eacp::UI::PopupMenu>>& openMenus()   // kept alive while shown
{
    static std::vector<std::shared_ptr<eacp::UI::PopupMenu>> m;
    return m;
}
} // namespace

PopupMenu::PopupMenu() : menu (std::make_shared<eacp::UI::PopupMenu>()) {}

void PopupMenu::addItem (int id, std::string text, bool enabled, bool ticked) { menu->addItem (id, std::move (text), enabled, ticked); }
void PopupMenu::addItem (std::string text, std::function<void()> action, bool enabled, bool ticked)
{
    menu->addItem (std::move (text), std::move (action), enabled, ticked);
}
void PopupMenu::addSeparator() { menu->addSeparator(); }
void PopupMenu::addSectionHeader (std::string text) { menu->addSectionHeader (std::move (text)); }
void PopupMenu::addSubMenu (std::string text, PopupMenu sub, bool enabled) { menu->addSubMenu (std::move (text), *sub.menu, enabled); }
bool PopupMenu::isEmpty() const { return menu->isEmpty(); }

void PopupMenu::show (Component& target, Box anchor, std::function<void (int)> onResult)
{
    auto keep = menu;
    openMenus().push_back (keep);
    menu->onResult = [keep, onResult] (int id)
    {
        if (onResult) onResult (id);
        callAsync ([keep] { auto& m = openMenus(); m.erase (std::remove (m.begin(), m.end(), keep), m.end()); });
    };
    eacp::UI::PopupMenuOptions o;
    o.style = wuvMenuStyle();
    o.minimumWidth = anchor.w;
    menu->showAt (target, anchor, o);
}

void PopupMenu::showUnder (Component& target, std::function<void (int)> onResult)
{
    show (target, target.getLocalBox(), std::move (onResult));
}

void PopupMenu::showAtMouse (Component& target, const Mouse& m, std::function<void (int)> onResult)
{
    show (target, { m.position.x, m.position.y, 1.f, 1.f }, std::move (onResult));
}

// ------------------------------------------------------------------------------------------ ComboBox
ComboBox::ComboBox() = default;

void ComboBox::addItem (std::string text, int id, bool enabled) { items.push_back ({ std::move (text), id, enabled }); }
void ComboBox::addSectionHeading (std::string text) { items.push_back ({ std::move (text), 0, false, true }); }
void ComboBox::addSeparator() { items.push_back ({ {}, 0, false, false, true }); }
void ComboBox::clear() { items.clear(); selected = 0; repaint(); }

int ComboBox::getNumItems() const
{
    int n = 0;
    for (const auto& i : items) if (i.id != 0) ++n;
    return n;
}

std::string ComboBox::getItemText (int index) const
{
    for (const auto& i : items) if (i.id != 0 && index-- == 0) return i.text;
    return {};
}

int ComboBox::getItemId (int index) const
{
    for (const auto& i : items) if (i.id != 0 && index-- == 0) return i.id;
    return 0;
}

void ComboBox::setSelectedId (int id, bool notify)
{
    const bool changed = id != selected;
    selected = id;
    if (id != 0) custom.clear();
    repaint();
    if (changed && notify && onChange) onChange();
}

std::string ComboBox::getText() const
{
    for (const auto& i : items) if (i.id == selected && selected != 0) return i.text;
    return custom;
}

void ComboBox::showPopup()
{
    PopupMenu m;
    for (const auto& i : items)
    {
        if (i.separator) m.addSeparator();
        else if (i.heading) m.addSectionHeader (i.text);
        else m.addItem (i.id, i.text, i.enabled, i.id == selected);
    }
    m.showUnder (*this, [this, alive = std::weak_ptr<int> (std::shared_ptr<int>())] (int id)
    {
        if (id != 0) setSelectedId (id, true);
    });
}

void ComboBox::paint (Painter& g)
{
    const auto& wc = widgetColours();
    const auto r = getLocalBox().reduced (0.5f);
    g.setColour (wc.field);
    g.fillRoundedRect (r, 5.f);
    g.setColour (wc.border);
    g.drawRoundedRect (r, 5.f, 1.f);
    const float cx = getWidth() - 12.f, cy = getHeight() * 0.5f;
    PathBuilder arrow;
    arrow.moveTo ({ cx - 4, cy - 2 }); arrow.lineTo ({ cx + 4, cy - 2 }); arrow.lineTo ({ cx, cy + 3 }); arrow.close();
    g.setColour (wc.muted);
    g.fillPath (arrow);
    const auto t = getText();
    g.setFont (font.value_or (uiFont (13.f)));
    g.setColour (dimmed (t.empty() ? wc.faint : wc.text, isEnabled()));
    g.drawText (t.empty() ? empty : t, getLocalBox().reduced (8.f, 0.f).withTrimmedRight (16.f), Align::left);
}

// ------------------------------------------------------------------------------------------ TextField
TextField::TextField (std::string text) : editor (std::move (text))
{
    setInterceptsMouseClicks (false);
    const auto& wc = widgetColours();
    editor.setColour (wc.text);
    editor.setAccentColour (wc.accent);
    editor.setFont (uiFont (13.5f));
    editor.onTextChange = [this] (const std::string&) { if (onTextChange) onTextChange(); };
    editor.onReturnKey = [this] (const std::string&) { if (onReturnKey) onReturnKey(); };
    editor.onEscapeKey = [this] { if (onEscapeKey) onEscapeKey(); };
    editor.onFocusChange = [this] (bool focused) { if (! focused && onFocusLost) onFocusLost(); repaint(); };
    editor.setDrawsFrame (false);
    addAndMakeVisible (editor);
}

void TextField::setText (std::string t, bool notify) { editor.setText (std::move (t), notify); }
std::string TextField::getText() const { return editor.getText(); }
void TextField::setPlaceholder (std::string p) { editor.setPlaceholder (std::move (p)); }
void TextField::setReadOnly (bool r) { editor.setReadOnly (r); }
void TextField::setFont (const Font& f) { editor.setFont (f); }
void TextField::setTextColour (Color c) { editor.setColour (c); }
void TextField::selectAll() { editor.selectAll(); }
void TextField::focus() { editor.grabKeyboardFocus(); }
bool TextField::hasFocus() const { return editor.hasKeyboardFocus(); }
void TextField::resized() { editor.setBounds (getLocalBox().reduced (6.f, 1.f)); }

void TextField::paint (Painter& g)
{
    const auto& wc = widgetColours();
    g.setColour (wc.field);
    g.fillRoundedRect (getLocalBox(), 5.f);
    g.setColour (editor.hasKeyboardFocus() ? wc.accent : wc.border);
    g.drawRoundedRect (getLocalBox().reduced (0.5f), 5.f, 1.f);
}

// ------------------------------------------------------------------------------------------ Slider
struct Slider::Typing
{
    TextField field;
};

Slider::Slider() = default;
Slider::~Slider() = default;

void Slider::setRange (double lo, double hi, double step)
{
    min = lo; max = hi; interval = step;
    setValue (value);
}

void Slider::setSkewFromMidPoint (double mid)
{
    if (mid > min && mid < max) skew = std::log (0.5) / std::log ((mid - min) / (max - min));
}

double Slider::proportionOf (double v) const
{
    const double p = max > min ? std::clamp ((v - min) / (max - min), 0.0, 1.0) : 0.0;
    return skew == 1.0 ? p : std::pow (p, skew);
}

double Slider::valueOf (double p) const
{
    p = std::clamp (p, 0.0, 1.0);
    if (skew != 1.0 && p > 0) p = std::exp (std::log (p) / skew);
    double v = min + (max - min) * p;
    if (interval > 0) v = min + interval * std::round ((v - min) / interval);
    return std::clamp (v, min, max);
}

void Slider::setValue (double v, bool notify)
{
    v = std::clamp (v, min, max);
    if (interval > 0) v = min + interval * std::round ((v - min) / interval);
    if (v == value) return;
    value = v;
    repaint();
    if (notify && onValueChange) onValueChange();
}

Box Slider::track() const { return getLocalBox().withTrimmedRight (textW + 8.f).reduced (6.f, 0.f); }
Box Slider::textArea() const
{
    if (knob) return getLocalBox().removeFromBottom (22.f).withSizeKeepingCentre (std::min (getWidth(), 84.f), 22.f);
    return getLocalBox().removeFromRight (textW);
}
Box Slider::knobArea() const
{
    const auto r = getLocalBox().withTrimmedBottom (26.f);
    const float s = std::min (r.w, r.h);
    return r.withSizeKeepingCentre (s, s);
}

void Slider::paintKnob (Painter& g)
{
    // a 1970s knob: a ring of ticks (lit up to the value), a dark ribbed skirt, a cap, a cream line for the pointer.
    // Its travel is 270 degrees, from 7:30 to 4:30 as on a clock.
    const auto& wc = widgetColours();
    const bool on = isEnabled();
    const auto k = knobArea();
    const float R = k.w * 0.5f, cx = k.getCentreX(), cy = k.getCentreY();
    const float p = (float) proportionOf (value);
    auto at = [&] (float frac, float radius) {
        const float th = (-135.f + 270.f * frac) * 3.14159265f / 180.f;
        return Point { cx + radius * std::sin (th), cy - radius * std::cos (th) };
    };
    for (int i = 0; i <= 10; ++i)
    {
        const float f = (float) i / 10.f;
        const bool major = i == 0 || i == 5 || i == 10;
        g.setColour (wc.cream.withAlpha (! on ? 0.2f : f <= p + 0.001f ? 0.9f : 0.28f));
        const auto a = at (f, R * (major ? 0.80f : 0.84f)), b = at (f, R * 0.97f);
        g.drawLine (a.x, a.y, b.x, b.y, major ? 2.f : 1.5f);
    }
    const auto skirt = k.withSizeKeepingCentre (R * 1.44f, R * 1.44f);
    g.setColour (Color::black().withAlpha (0.6f));
    g.raw().drawShadow (eacp::UI::ShadowShape (skirt, skirt.w * 0.5f, { 0.f, 2.f }, 5.f));
    g.setGradient ({ 0.f, skirt.y }, argb (0xff3a3b3f), { 0.f, skirt.getBottom() }, argb (0xff111214));
    g.fillEllipse (skirt);
    const auto cap = k.withSizeKeepingCentre (R * 1.08f, R * 1.08f);
    g.setGradient ({ 0.f, cap.y }, argb (0xff2e2f33), { 0.f, cap.getBottom() }, argb (0xff1a1b1e));
    g.fillEllipse (cap);
    g.setColour (Color::white().withAlpha (0.08f));   // (ends the gradient) the cap's rim catching the light
    g.drawEllipse (cap.reduced (0.5f), 1.f);
    const auto a = at (p, R * 0.18f), b = at (p, R * 0.70f);
    g.setColour (on ? wc.cream : wc.cream.withAlpha (0.35f));
    g.drawLine (a.x, a.y, b.x, b.y, 2.5f);
}

std::string Slider::shownText() const
{
    if (textFromValue) return textFromValue (value);
    std::ostringstream s;
    s << value;
    return s.str();
}

void Slider::paint (Painter& g)
{
    const auto& wc = widgetColours();
    if (knob)
    {
        paintKnob (g);
        if (typing == nullptr)
        {
            const auto box = textArea().reduced (0.f, 1.f);
            g.setColour (wc.field);
            g.fillRoundedRect (box, 4.f);
            g.setColour (wc.border);
            g.drawRoundedRect (box.reduced (0.5f), 4.f, 1.f);
            g.setFont (uiFont (12.f));
            g.setColour (dimmed (wc.text, isEnabled()));
            g.drawText (shownText(), box.reduced (3.f, 0.f), Align::centred);
        }
        return;
    }
    const auto t = track();
    const float cy = t.getCentreY();
    const float px = t.x + (float) proportionOf (value) * t.w;
    g.setColour (wc.border);
    g.fillRoundedRect ({ t.x, cy - 2.f, t.w, 4.f }, 2.f);
    g.setColour (dimmed (wc.accent, isEnabled()));
    g.fillRoundedRect ({ t.x, cy - 2.f, px - t.x, 4.f }, 2.f);
    g.setColour (dimmed (wc.accentLight, isEnabled()));
    g.fillEllipse ({ px - 7.f, cy - 7.f, 14.f, 14.f });
    if (typing == nullptr)
    {
        const auto box = textArea().reduced (0.f, 3.f);
        g.setColour (wc.field);
        g.fillRoundedRect (box, 4.f);
        g.setColour (wc.border);
        g.drawRoundedRect (box.reduced (0.5f), 4.f, 1.f);
        g.setFont (uiFont (12.5f));
        g.setColour (dimmed (wc.text, isEnabled()));
        g.drawText (shownText(), box.reduced (4.f, 0.f), Align::centred);
    }
}

void Slider::resized()
{
    if (typing != nullptr) typing->field.setBounds (textArea().reduced (0.f, knob ? 1.f : 3.f));
}

void Slider::mouseDown (const Mouse& m)
{
    if (textArea().contains (m.position)) { startTyping(); return; }
    dragging = true;
    if (onDragStart) onDragStart();
    if (knob) { dragFrom = proportionOf (value); dragY = m.position.y; return; }   // (a knob never jumps to the click)
    mouseDrag (m);
}

void Slider::mouseDrag (const Mouse& m)
{
    if (! dragging) return;
    if (knob) { setValue (valueOf (dragFrom + (dragY - m.position.y) / 200.0), true); return; }   // 200 pt = the whole way
    const auto t = track();
    setValue (valueOf ((m.position.x - t.x) / std::max (1.f, t.w)), true);
}

void Slider::mouseUp (const Mouse&)
{
    if (dragging && onDragEnd) onDragEnd();
    dragging = false;
}

void Slider::mouseDoubleClick (const Mouse& m)
{
    if (def && ! textArea().contains (m.position)) setValue (*def, true);
}

void Slider::startTyping()
{
    typing = std::make_unique<Typing>();
    typing->field.setText (shownText());
    auto finish = [this] (bool keep)
    {
        if (typing == nullptr) return;
        if (keep)
        {
            const auto t = typing->field.getText();
            double v = value;
            if (valueFromText) v = valueFromText (t);
            else { std::istringstream in (t); in.imbue (std::locale::classic()); in >> v; }
            setValue (v, true);
        }
        callAsync ([this] { typing.reset(); repaint(); });   // (not from inside the field's own callback)
    };
    typing->field.onReturnKey = [finish] { finish (true); };
    typing->field.onEscapeKey = [finish] { finish (false); };
    typing->field.onFocusLost = [finish] { finish (true); };
    addAndMakeVisible (typing->field);
    resized();
    typing->field.focus();
    typing->field.selectAll();
    repaint();
}
} // namespace wuv::ui
