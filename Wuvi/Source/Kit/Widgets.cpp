#include "Widgets.h"
#include <cmath>
#include <cstdio>
#include <sstream>

namespace wuvi::ui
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

// ------------------------------------------------------------------------------------------ Label
Label::Label (std::string t) : text (std::move (t)), font (uiFont (13.f)) { setInterceptsMouseClicks (false); }

void drawRaised (Painter& g, Box r, float radius, Color base, Color border, bool hover, bool down)
{
    // as Wuv 1.1.0's keys (the owner: halfway between raised and flat): a 1 pt lip, a gentle top light, a faint top edge
    auto c = base;
    if (down) c = shade (c, 0.88f);
    else if (hover) c = shade (c, 1.12f);
    g.setColour (Color::black().withAlpha (0.45f));   // the lip (and the frame)
    g.fillRoundedRect (r, radius);
    auto face = r.reduced (0.5f);
    if (! down) face = face.withHeight (face.getHeight() - 1.0f);   // pressed: the face sinks onto the lip
    g.setGradient ({ 0.0f, face.getY() }, shade (c, 1.06f), { 0.0f, face.getBottom() }, shade (c, 0.88f));
    g.fillRoundedRect (face, radius - 0.5f);
    g.setColour (Color::white().withAlpha (0.16f));   // light catching the top edge
    g.fillRect (face.getX() + radius, face.getY() + 0.5f, std::max (0.f, face.getWidth() - 2 * radius), 1.0f);
    const auto plain = argb (0xff4a4f55);   // (the kit's border colour: no outline then)
    if (border.a > 0 && (border.r != plain.r || border.g != plain.g || border.b != plain.b || border.a != plain.a))   // a state's outline
    {
        g.setColour (border);
        g.drawRoundedRect (face.reduced (0.5f), radius - 0.5f, 1.f);
    }
}

void drawCard (Painter& g, Box r, float radius, Color top, Color bottom, Color border)
{
    g.setColour (Color::black().withAlpha (0.30f));
    g.fillRoundedRect (r.translated (0, 2).reduced (1, 0), radius);
    g.setGradient ({ r.x, r.y }, top, { r.x, r.getBottom() }, bottom);
    g.fillRoundedRect (r, radius);
    g.setColour (border);
    g.drawRoundedRect (r.reduced (0.5f), radius, 1.f);
    g.setColour (Color::white().withAlpha (0.05f));
    g.fillRect (r.x + radius, r.y + 1, std::max (0.f, r.w - 2 * radius), 1);
}

void drawWell (Painter& g, Box r, float radius, Color fill, Color border)
{
    g.setColour (fill);
    g.fillRoundedRect (r, radius);
    g.setColour (Color::black().withAlpha (0.35f));
    g.fillRect (r.x + radius * 0.6f, r.y + 1, std::max (0.f, r.w - radius * 1.2f), 1);
    g.setColour (Color::black().withAlpha (0.15f));
    g.fillRect (r.x + radius * 0.6f, r.y + 2, std::max (0.f, r.w - radius * 1.2f), 1);
    g.setColour (border);
    g.drawRoundedRect (r.reduced (0.5f), radius, 1.f);
}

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
    const auto r = getLocalBox().reduced (0.5f, 0.5f).withTrimmedBottom (1.f);
    auto c = toggled ? bgOn.value_or (wc.buttonOn) : bg.value_or (wc.button);
    // (its own colour when on: an edge of that colour, lighter; else the accent's)
    const auto edgeOn = bgOn ? shade (*bgOn, 1.3f) : withMultipliedAlpha (wc.accent, 0.55f);
    if (! isEnabled()) c = withMultipliedAlpha (c, 0.5f);
    const float radius = 6.f;
    g.save();
    if (connected != 0)
    {
        // two buttons touching (a segmented control): each is drawn wider and cut at the join
        Box wide = r;
        if (connected & left) wide = wide.withLeft (wide.x - radius);
        if (connected & right) wide = wide.withRight (wide.getRight() + radius);
        g.clipTo (r.expanded (0.5f, 2.f));
        drawRaised (g, wide, radius, c, toggled ? edgeOn : wc.border, over && isEnabled(), down || toggled);
    }
    else drawRaised (g, r, radius, c, toggled ? edgeOn : wc.border, over && isEnabled(), down);
    g.restore();
    if (connected & right)
    {
        g.setColour (Color::black().withAlpha (0.35f));
        g.fillRect (r.getRight() - 0.5f, r.y + 1, 1, r.h - 2);
    }
    g.setFont (font.value_or (uiFont (std::min (13.f, getHeight() * 0.45f), true)));
    g.setColour (dimmed (toggled ? fgOn.value_or (wc.accentLight) : fg.value_or (wc.textSoft), isEnabled()));
    g.drawText (text, getLocalBox().reduced (4.f, 0.f).withTrimmedBottom (1.f), Align::centred);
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

void SwitchButton::paint (Painter& g)
{
    const auto& wc = widgetColours();
    const bool on = toggled;
    const auto r = getLocalBox().reduced (0.5f);
    const float radius = r.h / 2;
    drawWell (g, r, radius, on ? shade (wc.accent, 0.38f) : wc.field, on ? withMultipliedAlpha (wc.accent, 0.7f) : wc.border);
    // the knob: a light raised dot at the switched-to end
    const float k = r.h - 6;
    const Box knob { on ? r.getRight() - 3 - k : r.x + 3, r.y + 3, k, k };
    g.setGradient ({ 0, knob.y }, argb (0xffe9ebee), { 0, knob.getBottom() }, argb (0xffaeb2b8));
    g.fillEllipse (knob);
    g.setColour (Color::black().withAlpha (0.4f));
    g.drawEllipse (knob.reduced (0.5f), 1.f);
    g.setFont (font.value_or (uiFont (11.5f, true)));
    g.setColour (dimmed (on ? wc.accentLight : wc.muted, isEnabled()));
    const Box label = on ? r.withRight (knob.x).withTrimmedLeft (4) : r.withLeft (knob.getRight()).withTrimmedRight (4);
    g.drawText (text, label, Align::centred);
}

void Knob::setValue (double v, bool notify)
{
    v = std::clamp (v, -1.0, 1.0);
    if (std::abs (v) < 0.02) v = 0;   // (near the middle: exactly none)
    if (v == value) return;
    value = v;
    repaint();
    if (notify && onValueChange) onValueChange();
}

void Knob::mouseDown (const Mouse&)
{
    if (! isEnabled()) return;
    dragging = true;
    dragFrom = value;
    repaint();
}

void Knob::mouseDrag (const Mouse& m)
{
    if (! dragging) return;
    setValue (dragFrom - m.distanceFromDragStartY() / 75.0, true);   // (150 pt: -1 .. 1)
}

Box Knob::knobBox() const
{
    const float labelH = 12;
    const float d = std::min ({ getWidth(), getHeight() - labelH - 2, maxDiameter });
    const float top = std::max (0.f, (getHeight() - d - labelH - 1) / 2);   // (the knob and its label together, centred)
    return { (getWidth() - d) / 2, top, d, d };
}

Box Knob::labelBox() const { return { 0, knobBox().getBottom() - 5, getWidth(), 12 }; }   // (up into the ring's open bottom)

void Knob::paint (Painter& g)
{
    const auto& wc = widgetColours();
    const bool on = isEnabled();
    const auto k = knobBox();
    const float d = k.w;
    const float R = d * 0.5f, cx = k.getCentreX(), cy = k.getCentreY();
    // 270 degrees of travel (7:30 to 4:30 on a clock), 0 at the top
    auto at = [&] (double v, float radius) {
        const float th = (float) (v * 135.0) * 3.14159265f / 180.f;
        return Point { cx + radius * std::sin (th), cy - radius * std::cos (th) };
    };
    for (int i = -6; i <= 6; ++i)
    {
        const double v = i / 6.0;
        const bool lit = on && value != 0 && ((value > 0 && v > 0 && v <= value + 1e-6) || (value < 0 && v < 0 && v >= value - 1e-6));
        g.setColour (lit ? wc.accentLight : (i == 0 ? withMultipliedAlpha (wc.textSoft, on ? 0.7f : 0.3f) : withMultipliedAlpha (wc.muted, on ? 0.35f : 0.15f)));
        const auto a = at (v, R * (i == 0 ? 0.78f : 0.83f)), b = at (v, R * 0.98f);
        g.drawLine (a.x, a.y, b.x, b.y, i == 0 ? 1.6f : 1.3f);
    }
    const auto cap = k.withSizeKeepingCentre (R * 1.3f, R * 1.3f);
    g.setColour (Color::black().withAlpha (0.45f));
    g.fillEllipse (cap.translated (0, 1.5f));
    g.setGradient ({ 0.f, cap.y }, argb (0xff4a4d53), { 0.f, cap.getBottom() }, argb (0xff1e2023));
    g.fillEllipse (cap);
    g.setColour (Color::white().withAlpha (dragging ? 0.25f : 0.1f));
    g.drawEllipse (cap.reduced (0.5f), 1.f);
    const auto a = at (value, R * 0.12f), b = at (value, R * 0.6f);
    g.setColour (on ? (dragging ? wc.accentLight : argb (0xffe9ebee)) : withMultipliedAlpha (wc.textSoft, 0.35f));
    g.drawLine (a.x, a.y, b.x, b.y, 2.f);
    // the label; turning it: the value
    g.setFont (uiFont (9.f, dragging));
    g.setColour (dimmed (dragging ? wc.accentLight : wc.textSoft, on));   // (the same at 0: grey would look switched off, the owner 2026-12-20)
    char buf[16];
    std::snprintf (buf, sizeof buf, "%+d", (int) std::lround (value * 100));
    g.drawText (dragging ? std::string (buf) : label, labelBox(), Align::centred);
}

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
eacp::UI::PopupMenuStyle wuviMenuStyle()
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

bool anyMenuOpen()
{
    for (const auto& m : openMenus()) if (m->isShowing()) return true;
    return false;
}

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
    o.style = wuviMenuStyle();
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
    drawWell (g, getLocalBox(), 6.f, wc.field, wc.border);
    // up and down chevrons (a menu that opens around its choice)
    const float cx = getWidth() - 12.f, cy = getHeight() * 0.5f;
    g.setColour (wc.muted);
    g.drawPolyline ({ { cx - 3.5f, cy - 2.f }, { cx, cy - 5.5f }, { cx + 3.5f, cy - 2.f } }, 1.5f);
    g.drawPolyline ({ { cx - 3.5f, cy + 2.f }, { cx, cy + 5.5f }, { cx + 3.5f, cy + 2.f } }, 1.5f);
    const auto t = getText();
    g.setFont (font.value_or (uiFont (13.f)));
    g.setColour (dimmed (t.empty() ? wc.faint : wc.text, isEnabled()));
    g.drawText (t.empty() ? empty : t, getLocalBox().reduced (9.f, 0.f).withTrimmedRight (16.f), Align::left);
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
    drawWell (g, getLocalBox(), 5.f, wc.field, editor.hasKeyboardFocus() ? wc.accent : wc.border);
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
Box Slider::textArea() const { return getLocalBox().removeFromRight (textW); }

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
    if (typing != nullptr) typing->field.setBounds (textArea().reduced (0.f, 3.f));
}

void Slider::mouseDown (const Mouse& m)
{
    if (textArea().contains (m.position)) { startTyping(); return; }
    dragging = true;
    if (onDragStart) onDragStart();
    mouseDrag (m);
}

void Slider::mouseDrag (const Mouse& m)
{
    if (! dragging) return;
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
} // namespace wuvi::ui
