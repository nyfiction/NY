// GuideButton: the tiny "?" that opens an NY app's Getting Started guide (the owner, 2026-12-22: in every app and
// plug-in, small, out of the other controls' way). See README.md for where the guide is looked for.
#pragma once

#include <eacp/UI/UI.h>

#include <functional>
#include <string>

namespace ny
{
// The guide's file on this computer, or empty when it isn't there.
std::string guideFile (const std::string& app);
// Opens it, or else the app's download page ("eeq-releases").
void openGuide (const std::string& app, const std::string& releases);

class GuideButton final : public eacp::UI::Component
{
public:
    // app: "Eeq" (the guide is "Eeq - Getting Started.pdf"); releases: "eeq-releases" (its download page)
    GuideButton (std::string app, std::string releases);

    eacp::UI::Color ink = eacp::UI::Color::fromARGB (0xffe8e6dc);    // the "?" (and the ring under the pointer)
    eacp::UI::Color ring = eacp::UI::Color::fromARGB (0xff989a98);   // the circle round it
    std::function<eacp::UI::Font (float size)> font;                 // the app's own bold face

    void open() const;                                               // as a click
    static std::function<void (const std::string&)> opener;          // tests: gets the file or address instead

    void paint (eacp::UI::Graphics& g) override;
    void mouseUp (const eacp::UI::MouseEvent& e) override;
    void mouseEnter (const eacp::UI::MouseEvent&) override { over = true; repaint(); }
    void mouseExit (const eacp::UI::MouseEvent&) override { over = false; repaint(); }

private:
    std::string app, releases;
    bool over = false;
};
} // namespace ny
