#pragma once
// Writing a text element in place (the owner, 2026-12-13): the Mac's own rich-text editor, laid over the text in the
// shot's picture at the size it shows there. Bold, italic and size per letter; one font family for the whole text.
// Enter starts a new line. (macOS: TextEditor.mm; Windows later.)
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wuvi
{
class TextEditor
{
public:
    TextEditor();
    ~TextEditor();
    // The window's content view (an NSView), where the editor goes
    void attach (void* contentView);
    // Starts writing: the text's box in the window (points, top-left origin), and how many points a text pixel is
    void begin (const std::string& rtf, const std::string& family, double x, double y, double w, double h, double scale);
    bool editing() const;
    // The text as written (RTF), and ends writing (the editor goes)
    std::string rtf() const;
    void end();
    void focus();
    void fit();   // the editor's box to the text (as it's typed)

    // The floating panel's buttons: on the selection (or what's typed next, with nothing selected)
    void toggleBold();
    void toggleItalic();
    void setSize (double pixels);
    void setFamily (const std::string&);
    std::string family() const;
    // Paragraphs (the ones the selection touches): alignment 0 left, 1 centre, 2 right; direction right-to-left or not
    void setAlignment (int);
    void setRightToLeft (bool);
    // The selected letters' colour (r, g, b, a: 0..1)
    void setColour (double r, double g, double b, double a = 1);
    // Shown behind the text while it's written (none: the editor's own dimmed backdrop)
    void setBackdrop (bool on, double r = 0, double g = 0, double b = 0, double a = 1);
    struct State
    {
        bool bold = false, italic = false;
        double size = 120;
        int alignment = 1;
        bool rightToLeft = false;
        double r = 1, g = 1, b = 1, a = 1;   // the colour at the selection
    };
    State selection() const;
    std::function<void()> onSelectionChange;   // (the panel shows the selection's bold / italic / size)
    std::function<void()> onEscape;            // Escape: done
    std::function<void()> onTextChange;        // (the text's box follows it as it's typed)

    // A native pop-up menu at a point of the window (points, top-left origin): above everything, the editor too (a
    // menu the UI kit draws would sit under it). `done` gets the chosen item's index (not called if none was chosen).
    void popUpMenu (const std::vector<std::string>& items, int checked, double x, double y, std::function<void (int)> done);

    // The font list (native, above the editor): under (or over) a box of the window (points, top-left origin), a
    // search field and the families, each with a sample in its own font; scrolls. `done` gets the family chosen.
    void showFontList (double x, double y, double w, double h, const std::string& current, std::function<void (std::string)> done);

    // The Mac's font families, for the font menu
    static std::vector<std::string> families();
    // The Mac's colour sampler (a loupe: a click anywhere on the screen takes its colour); `done` gets false if cancelled
    static void pickColourOnScreen (std::function<void (bool, double, double, double)> done);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace wuvi
