#include "Widgets.h"
#include <eacp/Core/App/Alert.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace sc::gui
{
namespace
{
    namespace UI = eacp::UI;

    void paintButtonShape (Canvas& g, Box r, Rgb fill, bool outline, bool active, bool joinLeft, bool joinRight)
    {
        r = r.inset (0.5f);
        Shape p;
        p.roundedBox (r, 6.0f, ! joinLeft, ! joinRight, ! joinLeft, ! joinRight);
        g.colour (fill);
        g.fill (p);
        if (outline)
        {
            g.colour (active ? look::controlLine : look::panelLine);
            g.stroke (p, 1.0f);
        }
    }

    Rgb stateFill (Rgb base, bool active, bool down, bool over)
    {
        if (! active)
            return base.greyer (0.5f).darker (0.3f);
        if (down)
            return base.lighter (0.12f);
        if (over)
            return base.lighter (0.06f);
        return base;
    }
} // namespace

// --- Widget ---
Widget::Widget() {}
Widget::~Widget() { shapes.clear(); }   // (before the component they belong to)

void Widget::paint (UI::Graphics& g)
{
    nextShape = 0;
    const auto known = shapes.size();
    Canvas c (g, *this, fade);
    draw (c);
    // shapes made during this paint are drawn from the next one (eacp rasterizes the shapes it knew as the paint
    // began): ask for it at once
    if (shapes.size() > known)
        onPage ([weak = UI::SafePointer<Widget> (this)] { if (auto* w = weak.get()) w->repaint(); });
}

Box Widget::area() const { return { 0, 0, getWidth(), getHeight() }; }
void Widget::place (Box b)
{
    const auto r = b.rounded();
    setBounds ({ r.x, r.y, r.w, r.h });
}
Box Widget::placed() const { const auto& b = getBounds(); return { b.x, b.y, b.w, b.h }; }

void Widget::setActive (bool a)
{
    if (a != activeFlag)
    {
        activeFlag = a;
        repaint();
    }
}

// --- popUp: eacp's menu in Chop's colours ---
namespace
{
    UI::PopupMenu build (const std::vector<MenuItem>& items)
    {
        UI::PopupMenu m;
        for (const auto& it : items)
        {
            if (! it.sub.empty())
                m.addSubMenu (it.text, build (it.sub), it.enabled);
            else if (it.id == 0 && it.text.empty())
                m.addSeparator();
            else
                m.addItem (it.id, it.text, it.enabled && it.id != 0, it.ticked);
        }
        return m;
    }

    UI::Color colourOf (Rgb c) { return { c.r, c.g, c.b, c.a }; }

    UI::PopupMenu::Options menuOptions (float minWidth)
    {
        UI::PopupMenu::Options o;
        o.minimumWidth = minWidth;
        auto& st = o.style;
        st.background = colourOf (look::panel);
        st.outline = colourOf (look::controlLine);
        st.text = colourOf (look::text);
        st.disabledText = colourOf (look::dimText.fade (0.7f));
        st.highlight = colourOf (look::accent);
        st.highlightedText = colourOf (look::onAccent);
        st.separator = colourOf (look::panelLine);
        st.tick = colourOf (look::accent);
        st.headerText = colourOf (look::dimText);
        st.arrow = colourOf (look::dimText);
        st.font = Canvas::fontOf (Type::plain (14.0f));
        st.itemHeight = 24.0f;
        st.cornerRadius = 7.0f;
        return o;
    }

    std::unique_ptr<UI::PopupMenu>& openMenu()   // the one menu open (a new one closes it)
    {
        static std::unique_ptr<UI::PopupMenu> m;
        return m;
    }
} // namespace

void popUp (Widget& from, Box box, const std::vector<MenuItem>& items, float minWidth, std::function<void (int)> done)
{
    auto* host = from.getHost();
    auto* root = host != nullptr ? host->getRootComponent() : nullptr;
    if (root == nullptr || items.empty())
    {
        if (done)
            onPage ([done] { done (0); });
        return;
    }
    const auto at = from.localPointToRoot ({ box.x, box.y });
    auto menu = std::make_unique<UI::PopupMenu> (build (items));
    menu->onResult = [done] (int id)
    {
        onPage ([done, id] { if (done) done (id); });   // (after the menu has gone)
    };
    if (openMenu() != nullptr)
        openMenu()->dismiss();
    openMenu() = std::move (menu);
    openMenu()->showAt (*root, { at.x, at.y, box.w, box.h }, menuOptions (std::max (box.w, minWidth)));
}

// --- Button ---
Button::Button (std::string text) : label (std::move (text))
{
    setHandlesMouseEvents (true);
}

void Button::draw (Canvas& g)
{
    const auto r = area();
    const Rgb base = on ? fillOn : fillOff;
    paintButtonShape (g, r, stateFill (base, activeFlag, pressed, isHovering()), outlined && ! on, activeFlag, false, false);
    const float size = textSize > 0 ? textSize : std::min (13.0f, r.h * 0.48f);
    const Rgb c = on ? textOn : textOff;
    g.colour (activeFlag ? c : c.fade (0.4f));
    g.text (label, r.inset (6, 2), Type::strong (size), Align::centre, 0.8f);
    if (decorate)
        decorate (g, r);
}

void Button::mouseDown (const MouseEvent&)
{
    if (! activeFlag)
        return;
    pressed = true;
    repaint();
}

void Button::mouseUp (const MouseEvent& e)
{
    if (! pressed)
        return;
    pressed = false;
    repaint();
    if (activeFlag && area().contains (e.position.x, e.position.y) && onClick)
        onClick();
}

// --- Segmented ---
Segmented::Segmented (std::vector<std::string> n) : names (std::move (n)), enabled (names.size(), true)
{
    setHandlesMouseEvents (true);
}

int Segmented::segmentAt (float x) const
{
    auto r = area();
    const int n = (int) names.size();
    for (int i = 0; i < n; ++i)
    {
        const auto s = r.cutLeft (std::floor (r.w / (float) (n - i)));
        if (x < s.right())
            return i;
    }
    return n - 1;
}

void Segmented::draw (Canvas& g)
{
    auto r = area();
    const int n = (int) names.size();
    const int over = isHovering() && mouseX >= 0 ? segmentAt (mouseX) : -1;
    for (int i = 0; i < n; ++i)
    {
        const auto s = r.cutLeft (std::floor (r.w / (float) (n - i)));
        const bool on = i == selected, usable = activeFlag && enabled[(size_t) i];
        const Rgb base = on ? (amber ? look::accent : look::controlOn) : look::control;
        paintButtonShape (g, s, stateFill (base, usable, false, i == over && usable), ! on, usable, i > 0, i < n - 1);
        const Rgb t = on && amber ? look::onAccent : look::text;
        g.colour (usable ? t : t.fade (0.4f));
        const float size = textSize > 0 ? textSize : std::min (13.0f, s.h * 0.48f);
        g.text (names[(size_t) i], s.inset (6, 2), Type::strong (size), Align::centre, 0.75f);
    }
}

void Segmented::mouseDown (const MouseEvent& e)
{
    if (! activeFlag)
        return;
    const int i = segmentAt (e.position.x);
    if (i < 0 || ! enabled[(size_t) i])
        return;
    if (selected != i)
    {
        selected = i;
        repaint();
    }
    if (onPick)
        onPick (i);
}

// --- TickBox ---
TickBox::TickBox (std::string text) : label (std::move (text))
{
    setHandlesMouseEvents (true);
}

void TickBox::draw (Canvas& g)
{
    const auto r = area();
    const Box box = Box { 0, (r.h - 16.0f) * 0.5f, 16.0f, 16.0f }.centred (14.0f, 14.0f);
    g.colour (on ? look::accent : look::field);
    g.fillRound (box, 3.5f);
    if (! on)
    {
        g.colour (look::controlLine);
        g.outlineRound (box.inset (0.5f), 3.5f, 1.0f);
    }
    else
    {
        Shape tick;
        tick.moveTo (box.x + 3.5f, box.cy()).lineTo (box.x + 6.0f, box.bottom() - 4.0f).lineTo (box.right() - 3.0f, box.y + 3.5f);
        g.colour (look::onAccent);
        g.stroke (tick, 1.8f);
    }
    if (! activeFlag)
    {
        g.colour (look::field.withAlpha (0.5f));
        g.fillRound (box, 3.5f);
    }
    g.colour (activeFlag ? textColour : textColour.fade (0.45f));
    g.text (label, r.fromLeft (24.0f), Type::plain (textSize));
}

void TickBox::mouseDown (const MouseEvent&)
{
    if (! activeFlag)
        return;
    on = ! on;
    repaint();
    if (onToggle)
        onToggle (on);
}

// --- ChoiceBox ---
namespace
{
    const MenuItem* findItem (const std::vector<MenuItem>& items, int id)
    {
        for (const auto& it : items)
        {
            if (! it.sub.empty())
            {
                if (const auto* f = findItem (it.sub, id))
                    return f;
            }
            else if (it.id == id && id != 0)
                return &it;
        }
        return nullptr;
    }
}

bool ChoiceBox::has (int id) const { return findItem (items, id) != nullptr; }
std::string ChoiceBox::textOf (int id) const { const auto* f = findItem (items, id); return f != nullptr ? f->text : std::string(); }

void ChoiceBox::draw (Canvas& g)
{
    const auto r = area().inset (0.5f);
    g.colour (background);
    g.fillRound (r, 6.0f);
    g.colour (edge);
    g.outlineRound (r, 6.0f, 1.0f);
    Shape chevron;
    const float cx = area().w - 14.0f, cy = area().h * 0.5f;
    chevron.moveTo (cx - 4.0f, cy - 2.0f).lineTo (cx, cy + 2.0f).lineTo (cx + 4.0f, cy - 2.0f);
    g.colour (activeFlag ? look::dimText : look::dimText.fade (0.4f));
    g.stroke (chevron, 1.5f);
    const auto shown = textOf (selectedId);
    const float size = textSize > 0 ? textSize : std::min (13.0f, area().h * 0.48f);
    const Rgb c = shown.empty() ? look::dimText : textColour;
    g.colour (activeFlag ? c : c.fade (0.45f));
    g.text (shown.empty() ? placeholder : shown, Box { 9.0f, 0, area().w - 9.0f - 26.0f, area().h }, Type { size, bold, nullptr },
            Align::left, 0.85f);
}

void ChoiceBox::openMenu()
{
    if (! activeFlag || opened)
        return;
    int marked = selectedId;
    const auto menu = menuToShow ? menuToShow (marked) : items;
    if (menu.empty())
        return;
    // ticked: the choice (unless the caller marked the menu itself)
    std::vector<MenuItem> shownMenu = menu;
    if (! menuToShow)
        for (auto& it : shownMenu)
            it.ticked = it.sub.empty() && it.id != 0 && it.id == selectedId;
    opened = true;
    repaint();
    popUp (*this, area(), shownMenu, area().w, [weak = UI::SafePointer<ChoiceBox> (this)] (int chosen)
    {
        if (auto* self = weak.get())
        {
            self->opened = false;
            self->repaint();
            if (chosen != 0 && self->onPick)
                self->onPick (chosen);
        }
    });
}

void ChoiceBox::mouseDown (const MouseEvent&) { openMenu(); }

// --- VSlider ---
float VSlider::trackBottom() const { return area().h - 8.0f; }

void VSlider::draw (Canvas& g)
{
    const auto r = area();
    const float cx = r.w * 0.5f, w = 6.0f;
    const float pos = trackBottom() - std::clamp (value, 0.0f, 1.0f) * (trackBottom() - trackTop());
    const Box track { cx - w * 0.5f, 0, w, r.h };
    g.colour (backColour);
    g.fillRound (track, 3.0f);
    g.colour (trackColour.fade (activeFlag ? 0.9f : 0.35f));
    g.fillRound (track.fromTop (pos), 3.0f);
    g.colour (capColour.fade (activeFlag ? 1.0f : 0.5f));
    g.fillRound (Box { cx - 8.0f, pos - 4.0f, 16.0f, 8.0f }, 3.0f);
}

void VSlider::setFromY (float y)
{
    const float v = std::clamp ((trackBottom() - y) / std::max (1.0f, trackBottom() - trackTop()), 0.0f, 1.0f);
    if (v != value)
    {
        value = v;
        repaint();
        if (onChange)
            onChange (v);
    }
}

void VSlider::mouseDown (const MouseEvent& e)
{
    if (! activeFlag)
        return;
    if (e.clickCount == 2 && onReset)
    {
        onReset();
        return;
    }
    dragging = true;
    if (onDragStart)
        onDragStart();
    setFromY (e.position.y);
}

void VSlider::mouseDrag (const MouseEvent& e)
{
    if (dragging)
        setFromY (e.position.y);
}

void VSlider::mouseUp (const MouseEvent&)
{
    if (dragging)
    {
        dragging = false;
        if (onDragEnd)
            onDragEnd();
    }
}

// --- Knob ---
void Knob::draw (Canvas& g)
{
    const float pi = 3.14159265f, startA = -0.75f * pi, endA = 0.75f * pi;
    const auto bounds = area().inset (2.0f);
    const float radius = std::min (bounds.w, bounds.h) * 0.5f, stroke = 4.0f;
    const float cx = bounds.cx(), cy = bounds.cy();
    const float arcR = radius - stroke * 0.5f, angle = startA + value * (endA - startA);
    const float alpha = activeFlag ? 1.0f : 0.4f;
    {
        Shape track;
        track.arc (cx, cy, arcR, startA, endA);
        g.colour (look::field.fade (alpha));
        g.stroke (track, stroke, true);
    }
    const float from = bipolar ? 0.0f : startA;
    if (bipolar ? std::abs (value - 0.5f) > 0.005f : value > 0.0f)
    {
        Shape v;
        v.arc (cx, cy, arcR, std::min (from, angle), std::max (from, angle));
        g.colour (look::accent.fade (alpha));
        g.stroke (v, stroke, true);
    }
    const float capR = arcR - stroke - 2.0f;
    const Box cap { cx - capR, cy - capR, capR * 2.0f, capR * 2.0f };
    g.colour (look::control.fade (alpha));
    g.fillEllipse (cap);
    g.colour (look::controlLine.fade (alpha));
    g.outlineEllipse (cap, 1.0f);
    const float tipX = cx + std::sin (angle) * (capR - 3.0f), tipY = cy - std::cos (angle) * (capR - 3.0f);
    const float inX = cx + std::sin (angle) * capR * 0.35f, inY = cy - std::cos (angle) * capR * 0.35f;
    g.colour (look::accent.fade (alpha));
    g.line (inX, inY, tipX, tipY, 2.0f, true);
}

void Knob::mouseDown (const MouseEvent& e)
{
    if (! activeFlag)
        return;
    if (e.clickCount == 2 && onReset)
    {
        onReset();
        return;
    }
    dragging = true;
    startValue = value;
    if (onDragStart)
        onDragStart();
}

void Knob::mouseDrag (const MouseEvent& e)
{
    if (! dragging)
        return;
    // up or right turns it up: 250 points for the whole way
    const float moved = (e.position.x - e.downPosition.x) - (e.position.y - e.downPosition.y);
    const float v = std::clamp (startValue + moved / 250.0f, 0.0f, 1.0f);
    if (v != value)
    {
        value = v;
        repaint();
        if (onChange)
            onChange (v);
    }
}

void Knob::mouseUp (const MouseEvent&)
{
    if (dragging)
    {
        dragging = false;
        if (onDragEnd)
            onDragEnd();
    }
}

// --- TextField ---
TextField::TextField()
{
    editor.setDrawsFrame (false);
    editor.setFont (Canvas::fontOf (Type::plain (13.0f)));
    editor.setColour (colourOf (look::text));
    editor.setAccentColour (colourOf (look::accent));
    editor.onTextChange = [this] (const std::string& t) { if (onChange) onChange (t); };
    editor.onReturnKey = [this] (const std::string& t) { if (onSubmit) onSubmit (t); };
    editor.onEscapeKey = [this] { if (onEscape) onEscape(); };
    editor.onFocusChange = [this] (bool) { repaint(); };
    add (editor);
}

void TextField::resized() { editor.setBounds ({ 2.5f, 1.0f, std::max (0.0f, getWidth() - 5.0f), std::max (0.0f, getHeight() - 2.0f) }); }

void TextField::draw (Canvas& g)
{
    const auto r = area().inset (0.5f);
    g.colour (look::field);
    g.fillRound (r, 6.0f);
    g.colour (editor.hasKeyboardFocus() ? look::accent : look::panelLine);
    g.outlineRound (r, 6.0f, 1.0f);
}

// --- questions and Finder ---
void ask (const std::string& title, const std::string& message, const std::vector<std::string>& buttons,
          std::function<void (int)> done, bool warning)
{
    eacp::Apps::AlertOptions o;
    o.title = title;
    o.message = message;
    o.icon = warning ? eacp::Apps::AlertIcon::warning : eacp::Apps::AlertIcon::info;
    for (const auto& b : buttons)
        o.buttons.add (b);
    o.defaultButton = 0;
    eacp::Apps::showAlert (o, [done] (int pressed) { if (done) done (pressed); });
}

void showInFinder (const std::string& path)
{
    if (platform().reveal)
        platform().reveal (path);
    else
        eacp::Files::revealInFileManager (eacp::FilePath (path));
}
void openInFinder (const std::string& folder)
{
    if (platform().reveal)
        platform().reveal (folder);
    else
        eacp::Files::openWithSystem (eacp::FilePath (folder));
}

Platform& platform()
{
    static Platform p = []
    {
        Platform made;
        made.openWebPage = [] (const std::string& url) { eacp::Apps::openExternalURL (url); };
        return made;
    }();
    return p;
}

void onPage (std::function<void()> f)
{
    if (platform().toPage)
        platform().toPage (std::move (f));
    else
        eacp::Threads::callAsync (std::move (f));
}
} // namespace sc::gui
