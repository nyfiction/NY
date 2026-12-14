#pragma once
// Commands and the native menu bar (0.45.0). Every menu item, shortcut and toolbar button is a command: a target
// (MainComponent) lists them, describes each (name, menu, keys, enabled, ticked) and performs them. Menus are built
// from command ids; macOS draws them. Shortcuts with Command or Control become the menu items' key equivalents
// (macOS handles them, and shows them in the menu); plain keys (Space, M, R, arrows) are matched by the window.
#include "Kit.h"

namespace eacp::Graphics { class Menu; }

namespace wuvi::ui
{
struct Shortcut
{
    int key = 0;   // as Key::key: a lower-case character or a Key::Code
    bool command = false, shift = false, alt = false, control = false;
    bool matches (const Key&) const;
    std::string describe() const;   // "Cmd-Shift-E", for tooltips
};

struct CommandInfo
{
    std::string name, category;
    std::vector<Shortcut> keys;
    bool enabled = true, ticked = false;
    void set (std::string n, std::string c, bool on = true) { name = std::move (n); category = std::move (c); enabled = on; }
    void addKey (int key, bool command = false, bool shift = false, bool alt = false, bool control = false)
    {
        keys.push_back ({ key, command, shift, alt, control });
    }
};

class CommandTarget
{
public:
    virtual ~CommandTarget() = default;
    virtual std::vector<int> allCommands() = 0;
    virtual void commandInfo (int id, CommandInfo&) = 0;
    virtual bool perform (int id) = 0;
};

class Commands
{
public:
    void setTarget (CommandTarget* t) { target = t; }
    CommandInfo info (int id) const;
    bool invoke (int id);                  // if enabled
    bool keyPressed (const Key&);          // a plain shortcut (no Command / Control) of an enabled command
    std::string shortcutText (int id) const;
private:
    CommandTarget* target = nullptr;
};

// One native menu, built from commands and actions
class Menu
{
public:
    explicit Menu (Commands&, std::string title = {});
    void add (int commandId);
    void addAction (std::string title, std::function<void()> action, bool enabled = true, bool ticked = false);
    void addSeparator();
    void addSubMenu (std::string title, Menu sub, bool enabled = true);
    bool isEmpty() const { return items.empty(); }
    eacp::Graphics::Menu build() const;
private:
    struct Item;
    Commands* commands;
    std::string title;
    std::vector<std::shared_ptr<Item>> items;
};

class Window;
// Installs the app's menu bar (the application menu, then these); call again whenever menus change
// The app menu is macOS's standard one (About, Hide, Hide Others, Show All, Quit); `about`, if given, replaces what
// its About item does (0.46.0: Wuv's own About card)
void setMenuBar (const std::string& appName, const std::vector<Menu>& menus, Window&, std::function<void()> about = {});
} // namespace wuvi::ui
