// PresetViews: see PresetViews.h. Drawn as Ox 0.6.0's preset bar and browser were (the owner approved that look), with
// groupings (axes) and their toggle added for Mug Synth 1.4.14.
#include "PresetViews/PresetViews.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace presetviews
{
namespace ui = eacp::UI;
using ui::Rect;

namespace
{
Rect centredBox (ui::Point c, float w, float h) { return { c.x - w * 0.5f, c.y - h * 0.5f, w, h }; }

// a rounded pill with a centred word: lit = filled with the accent, the word in black
void pill (ui::Graphics& g, const Theme& th, Rect r, const std::string& text, bool lit, float alpha = 1.0f, float size = 9.5f)
{
    g.setColour (lit ? th.accent : th.ink);
    g.fillRoundedRect (r, 4);
    g.setColour (th.accent.withAlpha (0.7f * alpha + (lit ? 0.3f : 0.0f)));
    g.drawRoundedRect (r, 4, 1);
    g.setColour (lit ? Colour::black() : th.accent.withAlpha (alpha));
    g.setFont (th.font (size, true));
    g.drawText (text, r, ui::Justification::Centred);
}

void promptFrame (ui::Graphics& g, const Theme& th, const Rect& all, const Rect& box, const char* heading)
{
    g.setColour (th.shade);
    g.fillRect (all);
    g.setColour (th.panel);
    g.fillRoundedRect (box, 8);
    g.setColour (th.accent);
    g.drawRoundedRect (box, 8, 1);
    g.setFont (th.font (10.5f, true));
    g.setLetterSpacing (1.5f);
    g.drawText (heading, { box.x + 20, box.y + 14, box.w - 40, 16 }, ui::Justification::Left);
    g.setLetterSpacing (0.0f);
}
} // namespace

std::vector<int> Library::listOrder() const
{
    if (! order.empty()) return order;
    std::vector<int> all ((size_t) count());
    for (int i = 0; i < count(); ++i) all[(size_t) i] = i;
    return all;
}

// ------------------------------------------------------------------------------------------------ the bar
PresetBar::PresetBar (Theme t) : theme (std::move (t)) { setInterceptsMouseClicks (true); }

void PresetBar::setPreset (const std::string& c, const std::string& t, bool e, bool o)
{
    if (c == category && t == title && e == edited && o == open) return;
    category = c; title = t; edited = e; open = o;
    repaint();
}

void PresetBar::resized()
{
    const auto b = getLocalBounds();
    const float h = b.h, saveW = showSave ? 46.0f : 0.0f;
    prev = { 0, 0, 24, h };
    next = { 28, 0, 24, h };
    name = { 58, 0, b.w - 58 - (showSave ? saveW + 6 : 0.0f), h };
    save = { b.w - saveW, 0, saveW, h };
}

void PresetBar::paint (ui::Graphics& g)
{
    pill (g, theme, prev, "<", false, 1.0f, 10.0f);
    pill (g, theme, next, ">", false, 1.0f, 10.0f);
    if (showSave) pill (g, theme, save, "SAVE", false, 1.0f, 10.0f);
    g.setColour (theme.ink);
    g.fillRoundedRect (name, 4);
    g.setColour (theme.accent.withAlpha (open ? 1.0f : 0.8f));
    g.drawRoundedRect (name, 4, 1);
    float x = name.x + 8;
    if (! category.empty())
    {
        g.setColour (theme.dimText);
        g.setFont (theme.font (8.5f, true));
        const float w = g.measureText (category);
        g.drawText (category, { x, name.y, w + 2, name.h }, ui::Justification::Left);
        x += std::max (40.0f, w + 10);
    }
    g.setColour (theme.text);
    g.setFont (theme.font (11.0f, true));
    std::string text = title + (edited ? " *" : "");
    while (text.size() > 4 && g.measureText (text) > name.right() - 22 - x) text = text.substr (0, text.size() - 5) + "...";
    g.drawText (text, { x, name.y, name.right() - 22 - x, name.h }, ui::Justification::Left);
    g.setColour (theme.accent);
    g.setFont (theme.font (9.0f, true));
    g.drawText (open ? "^" : "v", { name.right() - 20, name.y, 16, name.h }, ui::Justification::Centred);
}

void PresetBar::mouseUp (const ui::MouseEvent& e)
{
    if (prev.contains (e.position)) { if (onStep) onStep (-1); }
    else if (next.contains (e.position)) { if (onStep) onStep (1); }
    else if (name.contains (e.position)) { if (onName) onName(); }
    else if (showSave && save.contains (e.position)) { if (onSave) onSave(); }
}

// ------------------------------------------------------------------------------------------------ the browser
Browser::Browser (const Library& library, Actions a, Theme t) : lib (library), actions (std::move (a)), theme (std::move (t))
{
    setInterceptsMouseClicks (true);
}

Rect Browser::face() const { const auto b = getLocalBounds(); return { 0, 0, b.w - 4, b.h - 4 }; }

bool Browser::shows (const Tab& t, int factory) const
{
    switch (t.kind)
    {
        case Tab::Kind::all:      return true;
        case Tab::Kind::filter:   return t.filter && t.filter (factory);
        case Tab::Kind::category: return t.category >= 0 && lib.categoryOf (factory, axis) == t.category;
    }
    return false;
}

int Browser::markedTab (int a) const
{
    if (a < 0 || a >= (int) lib.axes.size() || lib.currentFactory < 0) return -1;
    const int c = lib.categoryOf (lib.currentFactory, a);
    const auto& tabs = lib.axes[(size_t) a].tabs;
    for (int i = 0; i < (int) tabs.size(); ++i)
        if (tabs[(size_t) i].kind == Tab::Kind::category && tabs[(size_t) i].category == c && c >= 0) return i;
    return -1;
}

void Browser::openOnCurrent()
{
    axis = std::clamp (axis, 0, std::max (0, (int) lib.axes.size() - 1));
    const int m = markedTab (axis);
    if (m >= 0) tab = m;
    else if (lib.currentUser >= 0 || tab >= (int) (lib.axes.empty() ? 0 : lib.axes[(size_t) axis].tabs.size())) tab = 0;
    scroll = 0;
    rebuild();
    // the current preset in view
    for (int i = 0; i < (int) rows.size(); ++i)
        if (rows[(size_t) i].factory >= 0 && rows[(size_t) i].factory == lib.currentFactory)
        {
            scroll = std::clamp (i - visibleRows() / 2, 0, std::max (0, (int) rows.size() - visibleRows()));
            break;
        }
    repaint();
}

void Browser::setAxis (int a)
{
    if (a < 0 || a >= (int) lib.axes.size()) return;
    axis = a;
    tab = 0;
    if (actions.axisChanged) actions.axisChanged (a);
    openOnCurrent();
}

float Browser::layoutTabs (float width) const
{
    float y = 10;
    if (lib.axes.size() > 1) y += 26;                  // the toggle's row
    if (lib.axes.empty()) return y + 30;
    float x = 10;
    int lines = 1;
    for (const auto& t : lib.axes[(size_t) axis].tabs)
    {
        const float w = (float) t.label.size() * 6.2f + 14;   // close to the bold 8.5 pt width; paint measures exactly
        if (x + w > width - 14 && x > 10) { x = 10; ++lines; }
        x += w + 5;
    }
    return y + (float) lines * 25 + 5;
}

int Browser::visibleRows() const
{
    return std::max (1, (int) ((getLocalBounds().h - tabsBottom - footH - 6) / rowH));
}

void Browser::rebuild()
{
    rows.clear();
    if (! lib.axes.empty())
    {
        const auto& tabs = lib.axes[(size_t) axis].tabs;
        tab = std::clamp (tab, 0, std::max (0, (int) tabs.size() - 1));
        if (! tabs.empty())
        {
            const auto& t = tabs[(size_t) tab];
            for (int i : lib.listOrder())
            {
                if (i < 0 || i >= lib.count() || ! shows (t, i)) continue;
                const auto& e = lib.factory[(size_t) i];
                const bool shortHere = t.kind == Tab::Kind::category && ! e.shortTitle.empty();
                rows.push_back ({ i, -1, shortHere ? e.shortTitle : e.title, e.lineFor (axis) });
            }
            if (t.kind == Tab::Kind::all)
                for (int u = 0; u < (int) lib.user.size(); ++u)
                    rows.push_back ({ -1, u, lib.user[(size_t) u], lib.userLine });
        }
    }
    const auto b = getBounds();
    tabsBottom = layoutTabs (b.w - 4);
    // as tall as its list (at most maxHeight: then it scrolls)
    const float wanted = tabsBottom + 6 + (float) std::max<size_t> (rows.size(), 4) * rowH + footH;
    const float h = std::min (wanted, maxHeight);
    setBounds ({ alignRight >= 0 ? alignRight - b.w : b.x, b.y, b.w, h });
    scroll = std::clamp (scroll, 0, std::max (0, (int) rows.size() - visibleRows()));
    repaint();
}

void Browser::clickRow (int i)
{
    if (i < 0 || i >= (int) rows.size()) return;
    const auto& row = rows[(size_t) i];
    if (row.factory >= 0) { if (actions.chooseFactory) actions.chooseFactory (row.factory); }
    else if (actions.chooseUser) actions.chooseUser (row.user);
}

void Browser::paint (ui::Graphics& g)
{
    const auto b = getLocalBounds();
    const auto f = face();
    g.setColour (Colour::black (0.5f)); g.fillRoundedRect ({ 2, 4, b.w - 4, b.h - 4 }, 8);
    g.setColour (theme.panel); g.fillRoundedRect (f, 8);
    g.setColour (theme.accent); g.drawRoundedRect (f, 8, 1);

    // the toggle (two or more groupings): one segment each, the chosen one lit
    axisRects.clear();
    float y = 10;
    if (lib.axes.size() > 1)
    {
        g.setFont (theme.font (8.5f, true));
        float x = 10;
        for (int a = 0; a < (int) lib.axes.size(); ++a)
        {
            const float w = g.measureText (lib.axes[(size_t) a].label) + 22;
            const Rect r { x, y, w, 20 };
            axisRects.push_back ({ r, a });
            pill (g, theme, r, lib.axes[(size_t) a].label, a == axis, 1.0f, 8.5f);
            x += w;
        }
        g.setColour (theme.dimText);
        g.setFont (theme.font (8.5f));
        g.drawText ("group the presets by", { x + 10, y, 200, 20 }, ui::Justification::Left);
        y += 26;
    }

    // the tabs, in rows; the current preset's category marked with a dot (the chosen tab is filled)
    tabRects.clear();
    if (! lib.axes.empty())
    {
        const int marked = markedTab (axis);
        g.setFont (theme.font (8.5f, true));
        float x = 10;
        const auto& tabs = lib.axes[(size_t) axis].tabs;
        for (int i = 0; i < (int) tabs.size(); ++i)
        {
            const float w = g.measureText (tabs[(size_t) i].label) + 14 + (i == marked ? 8.0f : 0.0f);
            if (x + w > f.w - 10 && x > 10) { x = 10; y += 25; }
            const Rect r { x, y, w, 20 };
            tabRects.push_back ({ r, i });
            g.setColour (i == tab ? theme.accent : theme.ink); g.fillRoundedRect (r, 4);
            g.setColour (theme.accent.withAlpha (0.7f)); g.drawRoundedRect (r, 4, 1);
            g.setColour (i == tab ? Colour::black() : theme.accent);
            g.drawText (tabs[(size_t) i].label, { r.x + (i == marked ? 9.0f : 0.0f), r.y, r.w - (i == marked ? 9.0f : 0.0f), r.h },
                        ui::Justification::Centred);
            if (i == marked)
            {
                g.setColour (i == tab ? Colour::black() : theme.accent);
                g.fillRoundedRect ({ r.x + 7, r.y + 7, 6, 6 }, 3);
            }
            x += w + 5;
        }
        y += 25;
    }
    tabsBottom = y + 5;
    g.setColour (theme.edge); g.drawLine ({ 10, tabsBottom - 2 }, { f.w - 10, tabsBottom - 2 }, 1);

    // the list
    const int n = visibleRows();
    for (int i = 0; i < n && scroll + i < (int) rows.size(); ++i)
    {
        const auto& row = rows[(size_t) (scroll + i)];
        const float ry = tabsBottom + 4 + (float) i * rowH;
        const bool current = row.factory >= 0 ? row.factory == lib.currentFactory && lib.currentUser < 0
                                              : row.user == lib.currentUser;
        if (current) { g.setColour (theme.accent.withAlpha (0.18f)); g.fillRoundedRect ({ 8, ry, f.w - 20, rowH - 4 }, 4); }
        g.setColour (current ? theme.accent : theme.text); g.setFont (theme.font (11.0f, true));
        g.drawText (row.title, { 18, ry + 2, f.w - 46, 16 }, ui::Justification::Left);
        g.setColour (theme.dimText); g.setFont (theme.font (8.5f));
        g.drawText (row.line, { 18, ry + 17, f.w - 46, 12 }, ui::Justification::Left);
    }
    if ((int) rows.size() > n)   // a scroll bar
    {
        const float top = tabsBottom + 4, h = (float) n * rowH, frac = (float) n / (float) rows.size();
        const float sy = top + h * (float) scroll / (float) rows.size();
        g.setColour (theme.edge); g.fillRoundedRect ({ f.w - 10, top, 4, h }, 2);
        g.setColour (theme.accent.withAlpha (0.6f)); g.fillRoundedRect ({ f.w - 10, sy, 4, h * frac }, 2);
    }

    // the user's presets
    const float fy = f.h - footH;
    g.setColour (theme.edge); g.drawLine ({ 10, fy }, { f.w - 10, fy }, 1);
    g.setColour (theme.dimText); g.setFont (theme.font (8.5f, true));
    g.drawText (lib.userHeading, { 18, fy + 6, 200, 14 }, ui::Justification::Left);
    chipRects.clear(); chipCloses.clear();
    if (lib.user.empty())
    {
        g.setColour (theme.dimText); g.setFont (theme.font (9.5f));
        g.drawText (lib.noUserText, { 18, fy + 26, f.w - 36, 16 }, ui::Justification::Left);
        return;
    }
    const bool canDelete = (bool) actions.askDelete;
    float cx = 18, cy = fy + 24;
    g.setFont (theme.font (9.5f, true));
    for (int u = 0; u < (int) lib.user.size(); ++u)
    {
        const auto& nameText = lib.user[(size_t) u];
        const float w = std::min (g.measureText (nameText) + (canDelete ? 30.0f : 16.0f), f.w - 36);
        if (cx + w > f.w - 14) { cx = 18; cy += 24; }
        if (cy > f.h - 22) break;   // no room for more (an "all" tab lists every one)
        const Rect r { cx, cy, w, 20 }, close { cx + w - 18, cy, 18, 20 };
        const bool current = u == lib.currentUser;
        g.setColour (current ? theme.accent : theme.ink); g.fillRoundedRect (r, 4);
        g.setColour (theme.accent.withAlpha (0.7f)); g.drawRoundedRect (r, 4, 1);
        g.setColour (current ? Colour::black() : theme.text);
        g.drawText (nameText, { r.x + 8, r.y, w - (canDelete ? 26.0f : 12.0f), 20 }, ui::Justification::Left);
        if (canDelete)
        {
            g.setColour (current ? Colour::black (0.6f) : theme.dimText);
            g.drawText ("x", close, ui::Justification::Centred);
            chipCloses.push_back ({ close, u });
        }
        chipRects.push_back ({ r, u });
        cx += w + 6;
    }
}

void Browser::mouseUp (const ui::MouseEvent& e)
{
    if (! face().contains (e.position)) { if (actions.close) actions.close(); return; }
    for (const auto& [r, a] : axisRects) if (r.contains (e.position)) { setAxis (a); return; }
    for (const auto& [r, i] : tabRects) if (r.contains (e.position)) { tab = i; scroll = 0; rebuild(); return; }
    for (const auto& [r, u] : chipCloses) if (r.contains (e.position)) { if (actions.askDelete) actions.askDelete (u); return; }
    for (const auto& [r, u] : chipRects) if (r.contains (e.position)) { if (actions.chooseUser) actions.chooseUser (u); return; }
    const float y = e.position.y - (tabsBottom + 4);
    if (y >= 0 && y < (float) visibleRows() * rowH)
        clickRow (scroll + (int) (y / rowH));
}

bool Browser::mouseWheelMove (const ui::MouseEvent& e)
{
    scroll = std::clamp (scroll + (e.wheelDelta.y > 0 ? -1 : 1), 0, std::max (0, (int) rows.size() - visibleRows()));
    repaint();
    return true;
}

// ------------------------------------------------------------------------------------------------ save
SavePrompt::SavePrompt (Theme t) : theme (std::move (t))
{
    setInterceptsMouseClicks (true);
    addAndMakeVisible (field);
    field.setFont (theme.font (12.0f));
    field.setColour (theme.text);
    field.setAccentColour (theme.accent);
    field.setPlaceholder ("Preset name");
    field.onReturnKey = [this] (const std::string&) { commit(); };
    field.onEscapeKey = [this] { setVisible (false); };
    field.onTextChange = [this] (const std::string&) { repaint(); };
}

void SavePrompt::open (const std::string& suggested)
{
    field.setText (suggested);
    field.selectAll();
    setVisible (true);
    toFront();
    field.grabKeyboardFocus();
    repaint();
}

void SavePrompt::commit()
{
    const auto text = field.getText();
    if (valid && ! valid (text)) return;
    if (save) save (text);
    setVisible (false);
}

void SavePrompt::resized()
{
    box = centredBox (getLocalBounds().center(), 420, 160);
    field.setBounds ({ box.x + 20, box.y + 42, box.w - 40, 26 });
    yes = { box.right() - 40 - 110 - 10 - 110, box.bottom() - 46, 110, 26 };
    no = { box.right() - 40 - 110, box.bottom() - 46, 110, 26 };
}

void SavePrompt::paint (ui::Graphics& g)
{
    promptFrame (g, theme, getLocalBounds(), box, "SAVE PRESET");
    const auto text = field.getText();
    g.setColour (theme.dimText); g.setFont (theme.font (9.0f));
    const bool replaces = exists && exists (text);
    g.drawText (replaces ? std::string ("A preset of this name exists: saving replaces it.") : "Kept in " + folderText + ".",
                { box.x + 20, box.y + 74, box.w - 40, 14 }, ui::Justification::Left);
    const bool ok = ! valid || valid (text);
    pill (g, theme, yes, "SAVE", ok, ok ? 1.0f : 0.4f);
    pill (g, theme, no, "CANCEL", false);
}

void SavePrompt::mouseUp (const ui::MouseEvent& e)
{
    if (yes.contains (e.position)) commit();
    else if (no.contains (e.position) || ! box.contains (e.position)) setVisible (false);
}

// ------------------------------------------------------------------------------------------------ delete
DeletePrompt::DeletePrompt (Theme t) : theme (std::move (t)) { setInterceptsMouseClicks (true); }

void DeletePrompt::ask (const std::string& presetName)
{
    name = presetName;
    setVisible (true);
    toFront();
    repaint();
}

void DeletePrompt::resized()
{
    box = centredBox (getLocalBounds().center(), 420, 130);
    yes = { box.x + 40, box.bottom() - 46, 170, 26 };
    no = { box.right() - 40 - 110, box.bottom() - 46, 110, 26 };
}

void DeletePrompt::paint (ui::Graphics& g)
{
    promptFrame (g, theme, getLocalBounds(), box, "DELETE PRESET");
    g.setColour (theme.text); g.setFont (theme.font (10.0f));
    g.drawText ("\"" + name + "\" goes to the " + trashName + " (you can take it back from there).",
                { box.x + 20, box.y + 40, box.w - 40, 16 }, ui::Justification::Left);
    pill (g, theme, yes, "MOVE TO TRASH", true);
    pill (g, theme, no, "CANCEL", false);
}

void DeletePrompt::mouseUp (const ui::MouseEvent& e)
{
    if (yes.contains (e.position) && confirm) confirm();
    if (yes.contains (e.position) || no.contains (e.position) || ! box.contains (e.position)) setVisible (false);
}
} // namespace presetviews
