// PresetViews (DEV/Libs/PresetViews, 1.0.0, 2026-12-18): an NY plug-in's preset selector on eacp, shared by the NY
// apps. Made for Mug Synth from Ox's selector (Ox 0.6.0's design, which the owner approved), so Ox and OxLite can use it
// as they are and other apps can follow.
//
//   PresetBar     < > (step), the current preset (its category, its name, " *" once changed) which opens the browser,
//                 and an optional SAVE.
//   Browser       tabs, a line per preset (title + a dim line under it), scrolling, the user's presets as chips at the
//                 foot (x: ask to delete). Tabs come from groupings ("axes"): with more than one, a toggle at the top
//                 chooses which grouping's tabs show (Mug: ROLE | CHARACTER). Every preset has one category in each
//                 grouping, so the current preset's category is marked in each (a different tab in each, usually).
//                 A tab is a category, "all" (the user's presets listed too) or a filter (Ox's QUICK).
//   SavePrompt    a name field (Return saves, Escape closes), SAVE / CANCEL.
//   DeletePrompt  "<name> goes to the Trash", MOVE TO TRASH / CANCEL.
//
// The app owns the presets: it fills a Library, says what happens on a choice (Actions) and repaints / rebuilds when
// the list or the current preset changes. Colours and type come from a Theme (default: Ox's and Mug's dark console with
// amber). Needs eacp's UI only (target eacp-ui). No JUCE.
#pragma once

#include <eacp/UI/UI.h>
#include <functional>
#include <string>
#include <vector>

namespace presetviews
{
using Colour = eacp::UI::Color;

struct Theme
{
    Colour panel = Colour::fromARGB (0xff1d1c1a);      // the browser's and prompts' face
    Colour edge = Colour::fromARGB (0xff3b3834);       // lines inside it
    Colour accent = Colour::fromARGB (0xffe8a33a);     // frames, the chosen tab / preset (amber)
    Colour ink = Colour::fromARGB (0xff0f0e0d);        // pills' fill
    Colour text = Colour::fromARGB (0xffece5d3);       // names
    Colour dimText = Colour::fromARGB (0xff8f887c);    // lines, categories
    Colour shade = Colour::fromARGB (0x8c000000);      // under a prompt
    std::string fontFamily;                            // empty: the system's UI font
    eacp::UI::Font font (float size, bool bold = false) const
    {
        eacp::UI::Font f;
        f.family = fontFamily.empty() ? eacp::UI::defaultUIFontFamily() : fontFamily;
        f.pointSize = size;
        f.style = bold ? eacp::UI::FontStyle::Bold : eacp::UI::FontStyle::Regular;
        return f;
    }
};

struct Tab
{
    enum class Kind { category, all, filter };
    std::string label;                                 // as shown ("BASS")
    Kind kind = Kind::category;
    int category = -1;                                 // Kind::category: the presets whose category in this axis is this
    std::function<bool (int factory)> filter;          // Kind::filter: which factory presets it shows
};

struct Axis
{
    std::string label;                                 // the toggle's word for it ("ROLE"); unused with one axis
    std::vector<Tab> tabs;
};

struct Entry
{
    std::string title;                                 // as listed in an "all" or filter tab ("Vocal - Clean Lead")
    std::string shortTitle;                            // under a category tab, if shorter there ("Clean Lead"; empty: title)
    std::vector<int> category;                         // per axis: its category there (-1: none, only in "all" / filters)
    std::string line;                                  // the dim line under it
    std::vector<std::string> lineIn;                   // per axis, if it differs there (empty: line)
    const std::string& lineFor (int axis) const
    {
        return axis >= 0 && axis < (int) lineIn.size() && ! lineIn[(size_t) axis].empty() ? lineIn[(size_t) axis] : line;
    }
};

struct Library
{
    std::vector<Axis> axes;
    std::vector<Entry> factory;
    std::vector<int> order;                            // factory presets in list order (empty: by index)
    std::vector<std::string> user;                     // the user's presets, by name
    int currentFactory = -1, currentUser = -1;         // what is loaded now (-1: none)
    std::string userHeading = "USER PRESETS";
    std::string noUserText = "None yet: SAVE keeps the settings you have now.";
    std::string userLine = "your preset";              // a user preset's line in an "all" tab
    std::string trashName = "Trash";

    int count() const { return (int) factory.size(); }
    int categoryOf (int factoryIndex, int axis) const
    {
        if (factoryIndex < 0 || factoryIndex >= count()) return -1;
        const auto& c = factory[(size_t) factoryIndex].category;
        return axis >= 0 && axis < (int) c.size() ? c[(size_t) axis] : -1;
    }
    std::vector<int> listOrder() const;
};

struct Actions
{
    std::function<void (int factory)> chooseFactory;
    std::function<void (int user)> chooseUser;
    std::function<void (int user)> askDelete;          // the x on a user chip (empty: no x)
    std::function<void()> close;                       // a click outside the browser's face
    std::function<void (int axis)> axisChanged;        // the toggle (the app may keep the choice)
};

class PresetBar : public eacp::UI::Component
{
public:
    explicit PresetBar (Theme theme = {});
    std::string category, title = "Custom settings";
    bool edited = false, open = false;
    bool showSave = true;                              // Ox: SAVE in the bar; Mug keeps its own SAVE buttons
    std::function<void (int direction)> onStep;
    std::function<void()> onName, onSave;
    void setPreset (const std::string& categoryText, const std::string& titleText, bool editedNow, bool openNow);
    void resized() override;
    void paint (eacp::UI::Graphics& g) override;
    void mouseUp (const eacp::UI::MouseEvent& e) override;
private:
    Theme theme;
    eacp::UI::Rect prev, next, name, save;
};

class Browser : public eacp::UI::Component
{
public:
    Browser (const Library& library, Actions actions, Theme theme = {});
    int axis = 0, tab = 0, scroll = 0;
    float maxHeight = 560, rowH = 34;
    float footH = 74;
    float alignRight = -1;                             // >= 0: rebuild() keeps the right edge here (grows leftwards)

    // Shows the current preset's category in the current axis (else the first tab), then rebuild().
    void openOnCurrent();
    void setAxis (int a);                              // as the toggle does: that axis, on the current preset's tab
    void rebuild();                                    // after the library changed: rows, size (top kept), repaint

    // the test tool
    int rowCount() const { return (int) rows.size(); }
    int rowFactory (int i) const { return i >= 0 && i < rowCount() ? rows[(size_t) i].factory : -1; }
    int markedTab (int axisIndex) const;               // the current preset's category's tab in that axis (-1: none)
    void clickRow (int i);                             // as a click on row i does

    void paint (eacp::UI::Graphics& g) override;
    void mouseUp (const eacp::UI::MouseEvent& e) override;
    bool mouseWheelMove (const eacp::UI::MouseEvent& e) override;

private:
    struct Row { int factory = -1; int user = -1; std::string title, line; };
    const Library& lib;
    Actions actions;
    Theme theme;
    std::vector<Row> rows;
    std::vector<std::pair<eacp::UI::Rect, int>> tabRects, axisRects, chipRects, chipCloses;
    float tabsBottom = 40;                             // where the list starts (after the toggle and tab rows)
    bool shows (const Tab& t, int factory) const;
    int visibleRows() const;
    float layoutTabs (float width) const;              // the tab rows' height for this width
    eacp::UI::Rect face() const;
};

class SavePrompt : public eacp::UI::Component
{
public:
    explicit SavePrompt (Theme theme = {});
    std::function<bool (const std::string& name)> valid;      // a name it may save under
    std::function<bool (const std::string& name)> exists;     // a user preset of that name (saving replaces it)
    std::function<void (const std::string& name)> save;
    std::string folderText;                                    // "Kept in <folder>."
    void open (const std::string& suggested);
    void resized() override;
    void paint (eacp::UI::Graphics& g) override;
    void mouseUp (const eacp::UI::MouseEvent& e) override;
    eacp::UI::TextEditor field;
private:
    Theme theme;
    eacp::UI::Rect box, yes, no;
    void commit();
};

class DeletePrompt : public eacp::UI::Component
{
public:
    explicit DeletePrompt (Theme theme = {});
    std::string name, trashName = "Trash";
    std::function<void()> confirm;
    void ask (const std::string& presetName);
    void resized() override;
    void paint (eacp::UI::Graphics& g) override;
    void mouseUp (const eacp::UI::MouseEvent& e) override;
private:
    Theme theme;
    eacp::UI::Rect box, yes, no;
};
} // namespace presetviews
