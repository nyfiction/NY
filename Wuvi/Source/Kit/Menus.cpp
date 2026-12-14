#include "Menus.h"
#include "Window.h"

namespace wuvi::ui
{
bool Shortcut::matches (const Key& k) const
{
    return k.key == key && k.mods.command == command && k.mods.shift == shift && k.mods.alt == alt && k.mods.control == control;
}

std::string Shortcut::describe() const
{
    std::string s;
    if (control) s += "Ctrl-";
    if (alt) s += "Option-";
    if (shift) s += "Shift-";
    if (command) s += "Cmd-";
    switch (key)
    {
        case ' ': return s + "Space";
        case Key::returnKey: return s + "Return";
        case Key::escape: return s + "Esc";
        case Key::backspace: return s + "Delete";
        case Key::del: return s + "Forward Delete";
        case Key::left: return s + "Left";
        case Key::right: return s + "Right";
        case Key::up: return s + "Up";
        case Key::down: return s + "Down";
        case Key::home: return s + "Home";
        case Key::end: return s + "End";
        default: break;
    }
    if (key > 0 && key < 128) s += (char) std::toupper (key);
    return s;
}

CommandInfo Commands::info (int id) const
{
    CommandInfo i;
    if (target != nullptr) target->commandInfo (id, i);
    return i;
}

bool Commands::invoke (int id)
{
    if (target == nullptr || ! info (id).enabled) return false;
    return target->perform (id);
}

bool Commands::keyPressed (const Key& k)
{
    if (target == nullptr || k.mods.command) return false;   // (Command keys are the menus')
    for (const int id : target->allCommands())
    {
        const auto i = info (id);
        for (const auto& s : i.keys)
            if (s.matches (k)) return i.enabled ? target->perform (id) : true;
    }
    return false;
}

std::string Commands::shortcutText (int id) const
{
    const auto i = info (id);
    return i.keys.empty() ? std::string() : i.keys.front().describe();
}

// ------------------------------------------------------------------------------------------ native menus
namespace
{
// macOS's key-equivalent characters for keys that aren't characters (NSUpArrowFunctionKey ...), in UTF-8
std::string keyEquivalentText (int key)
{
    auto utf8 = [] (unsigned cp)
    {
        std::string s;
        if (cp < 0x80) s += (char) cp;
        else if (cp < 0x800) { s += (char) (0xc0 | (cp >> 6)); s += (char) (0x80 | (cp & 0x3f)); }
        else { s += (char) (0xe0 | (cp >> 12)); s += (char) (0x80 | ((cp >> 6) & 0x3f)); s += (char) (0x80 | (cp & 0x3f)); }
        return s;
    };
    switch (key)
    {
        case Key::up: return utf8 (0xF700);
        case Key::down: return utf8 (0xF701);
        case Key::left: return utf8 (0xF702);
        case Key::right: return utf8 (0xF703);
        case Key::home: return utf8 (0xF729);
        case Key::end: return utf8 (0xF72B);
        case Key::pageUp: return utf8 (0xF72C);
        case Key::pageDown: return utf8 (0xF72D);
        case Key::del: return utf8 (0xF728);
        case Key::backspace: return utf8 (0x08);
        case Key::returnKey: return "\r";
        case Key::escape: return "\x1b";
        default: break;
    }
    return key > 0 && key < 128 ? std::string (1, (char) key) : std::string();
}
} // namespace

struct Menu::Item
{
    enum Kind { command, action, separator, sub } kind = command;
    int id = 0;
    std::string title;
    std::function<void()> run;
    bool enabled = true, ticked = false;
    std::shared_ptr<Menu> subMenu;
};

Menu::Menu (Commands& c, std::string t) : commands (&c), title (std::move (t)) {}

void Menu::add (int id)
{
    auto i = std::make_shared<Item>();
    i->id = id;
    items.push_back (i);
}

void Menu::addAction (std::string t, std::function<void()> action, bool enabled, bool ticked)
{
    auto i = std::make_shared<Item>();
    i->kind = Item::action; i->title = std::move (t); i->run = std::move (action); i->enabled = enabled; i->ticked = ticked;
    items.push_back (i);
}

void Menu::addSeparator()
{
    auto i = std::make_shared<Item>();
    i->kind = Item::separator;
    items.push_back (i);
}

void Menu::addSubMenu (std::string t, Menu sub, bool enabled)
{
    auto i = std::make_shared<Item>();
    i->kind = Item::sub; i->title = std::move (t); i->enabled = enabled; i->subMenu = std::make_shared<Menu> (std::move (sub));
    items.push_back (i);
}

eacp::Graphics::Menu Menu::build() const
{
    using eacp::Graphics::MenuItem;
    eacp::Graphics::Menu m (title);
    for (const auto& i : items)
    {
        switch (i->kind)
        {
            case Item::separator: m.addSeparator(); break;
            case Item::sub:
                if (i->subMenu != nullptr) m.add (MenuItem::withSubmenu (i->title, i->subMenu->build()));
                break;
            case Item::action:
            {
                const bool enabled = i->enabled, ticked = i->ticked;
                m.add (MenuItem::withCheckableAction (i->title, i->run, [ticked] { return ticked; }, {}, [enabled] { return enabled; }));
                break;
            }
            case Item::command:
            {
                auto* c = commands;
                const int id = i->id;
                const auto info = c->info (id);
                std::optional<eacp::Graphics::KeyEquivalent> key;
                for (const auto& s : info.keys)
                    if (s.command || s.control)
                    {
                        eacp::Graphics::KeyEquivalent k;
                        k.key = keyEquivalentText (s.key);
                        k.modifiers.command = s.command; k.modifiers.shift = s.shift; k.modifiers.alt = s.alt; k.modifiers.control = s.control;
                        if (! k.key.empty()) { key = k; break; }
                    }
                m.add (MenuItem::withCheckableAction (info.name, [c, id] { c->invoke (id); },
                                                      [c, id] { return c->info (id).ticked; }, key,
                                                      [c, id] { return c->info (id).enabled; }));
                break;
            }
        }
    }
    return m;
}

void setMenuBar (const std::string& appName, const std::vector<Menu>& menus, Window& window, std::function<void()> about)
{
    eacp::Graphics::MenuBar bar;
    auto app = eacp::Graphics::standardApplicationMenu (appName);
    if (about)
        for (auto& item : app.items)
            if (item.title.rfind ("About ", 0) == 0) { item.action = about; break; }
    bar.add (std::move (app));
    for (const auto& m : menus) bar.add (m.build());
    eacp::Graphics::setApplicationMenuBar (bar, window.native());
}
} // namespace wuvi::ui
