#include "Widgets.h"
#include <cmath>
#include <sstream>

namespace jung::kit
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
    auto c = toggled ? bgOn.value_or (wc.buttonOn) : bg.value_or (wc.button);
    if (! isEnabled()) c = withMultipliedAlpha (c, 0.5f);
    else if (down) c = c.brighter (0.2f);
    else if (over) c = c.brighter (0.1f);
    // Rounded corners, square where it joins another button (1.1.2: eacp's per-corner radii; the outline follows them,
    // where it used to be a plain rectangle on a joined button)
    const float radius = 5.f;
    eacp::UI::CornerRadii corners;
    corners.topLeft = (connected & (left | top)) ? 0.f : radius;
    corners.topRight = (connected & (right | top)) ? 0.f : radius;
    corners.bottomRight = (connected & (right | bottom)) ? 0.f : radius;
    corners.bottomLeft = (connected & (left | bottom)) ? 0.f : radius;
    g.setColour (c);
    if (connected == 0) g.fillRoundedRect (r, radius); else g.fillRoundedRect (r, corners);
    g.setColour (wc.border);
    if (connected == 0) g.drawRoundedRect (r, radius, 1.f); else g.drawRoundedRect (r, corners, 1.f);
    g.setFont (font.value_or (uiFont (12.5f)));
    g.setColour (dimmed (toggled ? fgOn.value_or (wc.accentLight) : fg.value_or (wc.textSoft), isEnabled()));
    g.drawFittedText (text, getLocalBox().reduced (2.f, 0.f), Align::centred);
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

// ------------------------------------------------------------------------------------------ PopupMenu
namespace
{
eacp::UI::PopupMenuStyle menuStyle()
{
    const auto& wc = widgetColours();
    eacp::UI::PopupMenuStyle s;
    s.background = wc.menu;
    s.outline = wc.border;
    s.text = wc.text;
    s.disabledText = withMultipliedAlpha (wc.muted, 0.6f);
    s.highlight = withMultipliedAlpha (wc.accent, 0.25f);
    s.highlightedText = wc.menuHighlightText;
    s.separator = wc.border;
    s.tick = wc.accent;
    s.headerText = wc.accent;
    s.arrow = wc.muted;
    s.font = uiFont (14.f / 1.19f * designScale());
    s.itemHeight = 24.f * designScale();
    return s;
}

struct OpenMenu   // kept alive while shown
{
    std::shared_ptr<eacp::UI::PopupMenu> menu;
    const eacp::UI::Component* shown = nullptr;   // the component eacp shows it with (only compared)
};
std::vector<OpenMenu>& openMenus()
{
    static std::vector<OpenMenu> m;
    return m;
}
} // namespace

bool isOpenMenu (const eacp::UI::Component* c)
{
    const auto& m = openMenus();
    return c != nullptr && std::any_of (m.begin(), m.end(), [c] (const OpenMenu& o) { return o.shown == c; });
}

PopupMenu::PopupMenu() : menu (std::make_shared<eacp::UI::PopupMenu>()) {}

void PopupMenu::addItem (int id, std::string text, bool enabled, bool ticked) { menu->addItem (id, std::move (text), enabled, ticked); }
void PopupMenu::addItem (std::string text, std::function<void()> action, bool enabled, bool ticked)
{
    menu->addItem (std::move (text), std::move (action), enabled, ticked);
}
void PopupMenu::addSeparator() { menu->addSeparator(); }
void PopupMenu::addSectionHeader (std::string text) { menu->addSectionHeader (std::move (text)); }
void PopupMenu::addSubMenu (std::string text, PopupMenu sub, bool enabled, bool ticked) { menu->addSubMenu (std::move (text), *sub.menu, enabled).ticked = ticked; }
bool PopupMenu::isEmpty() const { return menu->isEmpty(); }

void PopupMenu::show (Component& target, Box anchor, std::function<void (int)> onResult)
{
    auto keep = menu;
    openMenus().push_back ({ keep });
    menu->onResult = [keep, onResult] (int id)
    {
        for (auto& m : openMenus())
            if (m.menu == keep)
                m.shown = nullptr;
        if (onResult) onResult (id);
        callAsync ([keep] { auto& m = openMenus(); m.erase (std::remove_if (m.begin(), m.end(), [&keep] (const OpenMenu& o) { return o.menu == keep; }), m.end()); });
    };
    eacp::UI::PopupMenuOptions o;
    o.style = menuStyle();
    const float k = designScale();
    o.minimumWidth = anchor.w * k;
    const bool isShown = menu->showAt (target, { anchor.x * k, anchor.y * k, anchor.w * k, anchor.h * k }, o);
    if (auto* host = target.getHost(); host != nullptr && isShown)
        for (auto& m : openMenus())
            if (m.menu == keep)
                m.shown = host->getFocusedComponent();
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
void ComboBox::addSubMenu (std::string text, std::vector<std::pair<std::string, int>> list, bool ticked)
{
    Item i;
    i.text = std::move (text);
    i.sub = std::move (list);
    i.ticked = ticked;
    items.push_back (std::move (i));
}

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
    if (selected != 0)
        for (const auto& i : items)
        {
            if (i.id == selected) return i.text;
            for (const auto& [t, id] : i.sub) if (id == selected) return t;
        }
    return custom;
}

void ComboBox::showPopup()
{
    if (onBeforePopup) onBeforePopup();
    if (customPopup) { customPopup(); return; }
    PopupMenu m;
    for (const auto& i : items)
    {
        if (i.separator) m.addSeparator();
        else if (i.heading) m.addSectionHeader (i.text);
        else if (! i.sub.empty())
        {
            PopupMenu sub;
            for (const auto& [t, id] : i.sub) sub.addItem (id, t, true, id == selected);
            m.addSubMenu (i.text, std::move (sub), true, i.ticked);
        }
        else m.addItem (i.id, i.text, i.enabled, i.id == selected);
    }
    popupOpen = true;
    m.showUnder (*this, [this] (int id)
    {
        popupOpen = false;
        if (id != 0) setSelectedId (id, true);
    });
}

void ComboBox::paint (Painter& g)
{
    const auto& wc = widgetColours();
    const auto r = getLocalBox().reduced (0.5f);
    g.setColour (dimmed (wc.field, isEnabled()));
    g.fillRoundedRect (r, 5.f);
    g.setColour (wc.border);
    g.drawRoundedRect (r, 5.f, 1.f);
    const float ax = getWidth() - 14.f, ay = getHeight() * 0.5f;
    g.setColour (wc.muted);
    g.drawPolyline ({ { ax - 4, ay - 2 }, { ax, ay + 2 }, { ax + 4, ay - 2 } }, 1.5f);
    const auto t = getText();
    g.setFont (font.value_or (uiFont (13.f / 1.19f)));   // (Jung's sizes are line heights)
    g.setColour (dimmed (t.empty() ? wc.faint : (textColour ? *textColour : wc.text), isEnabled()));
    g.drawText (t.empty() ? empty : t, Box { 6.f, 1.f, getWidth() - 26.f, getHeight() - 2.f }, Align::left);
}

// ------------------------------------------------------------------------------------------ TextField
TextField::TextField (std::string text) : editor (std::move (text))
{
    setInterceptsMouseClicks (false);
    const auto& wc = widgetColours();
    editor.setColour (wc.text);
    editor.setAccentColour (wc.accent);
    setFont (uiFont (13.5f));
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
void TextField::setReadOnly (bool r) { readOnly = r; editor.setReadOnly (r || ! isEnabled()); }
void TextField::setEnabled (bool e)
{
    Component::setEnabled (e);
    editor.setReadOnly (readOnly || ! e);
}
void TextField::setFont (const Font& f) { Font s = f; s.pointSize *= designScale(); editor.setFont (s); }
void TextField::selectAll() { editor.selectAll(); }
void TextField::focus() { editor.grabKeyboardFocus(); }
bool TextField::hasFocus() const { return editor.hasKeyboardFocus(); }
void TextField::resized()
{
    const auto r = getLocalBox().reduced (6.f, 1.f);
    const float k = designScale();
    editor.setBounds ({ r.x * k, r.y * k, r.w * k, r.h * k });
}

void TextField::paint (Painter& g)
{
    const auto& wc = widgetColours();
    g.setColour (wc.field);
    g.fillRoundedRect (getLocalBox(), 5.f);
    g.setColour (editor.hasKeyboardFocus() ? wc.accent : wc.border);
    g.drawRoundedRect (getLocalBox().reduced (0.5f), 5.f, 1.f);
}

} // namespace jung::kit
