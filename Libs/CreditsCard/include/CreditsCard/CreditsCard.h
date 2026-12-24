// CreditsCard: the credits window of the NY plug-ins (the owner, 2026-12-24: in every app and plug-in). A click on
// NY | Name at the panel's top left (CreditsMark) opens it over the panel: name, version, "Created by Nir Yaniv" (a link),
// what it is built with, the licence texts, and at the bottom the way to Nir's other apps. See README.md.
#pragma once

#include <eacp/Graphics/Graphics/Keyboard.h>
#include <eacp/UI/UI.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ny
{
// What the card says (the licence texts and the metal are built in: creditscard_use in CMake)
struct CreditsText
{
    std::string name;        // "Eeq"
    std::string version;     // "0.9.5"
    struct Library { std::string names, by; };   // { "MakeASound", "Eyal Amir - the Audio Unit" }
    std::vector<Library> builtWith;
    std::string note;        // a line under them ("VST is a trademark of ..."), or empty
};

// The NY plug-ins' colours; change what differs
struct CreditsLook
{
    using Color = eacp::UI::Color;
    Color text = Color::fromARGB (0xffe8e6dc), dim = Color::fromARGB (0xffb4b6b2), accent = Color::fromARGB (0xfff2a33a);
    Color well = Color::fromARGB (0xe6121315), line = Color::fromARGB (0xff060708), light = Color::fromARGB (0x4d9a9891);
    Color buttonTop = Color::fromARGB (0xffdfe0dc), buttonBottom = Color::fromARGB (0xffa3a5a2), buttonInk = Color::fromARGB (0xff22252a);
    std::function<eacp::UI::Font (float size, bool bold)> font;   // the plug-in's own face (else the system's)
};

// The clickable place over the panel's own NY | Name: draws nothing, shows the hand
class CreditsMark final : public eacp::UI::Component
{
public:
    CreditsMark();
    std::function<void()> onClick;
    void mouseUp (const eacp::UI::MouseEvent& e) override;
};

class CreditsCard final : public eacp::UI::Component
{
public:
    explicit CreditsCard (CreditsText text, CreditsLook look = {});
    ~CreditsCard() override;

    void open();        // over the whole parent, in front of everything
    void close();
    bool isOpen() const { return isVisible(); }

    // From the panel's keyDown / keyUp, first: true = used (Esc while open); every other key stays the host's
    bool keyDown (const eacp::Graphics::KeyEvent& key) override;
    bool keyUp (const eacp::Graphics::KeyEvent& key) override;

    static std::function<void (const std::string&)> opener;   // tests: gets the address instead of the browser

    // where things are, in this component's space (tests)
    eacp::UI::Rect cardBounds() const { return card; }
    eacp::UI::Rect linkBounds() const, hereBounds() const, closeBounds() const, textBounds() const;
    std::string shownText() const;      // everything in the scrolling part, one line each
    float scrolled() const;

    void paint (eacp::UI::Graphics& g) override;
    void resized() override;
    void mouseDown (const eacp::UI::MouseEvent& e) override;
    void mouseUp (const eacp::UI::MouseEvent& e) override;
    bool mouseWheelMove (const eacp::UI::MouseEvent&) override { return true; }   // (nothing under the card scrolls)

private:
    struct Parts;
    CreditsText text;
    CreditsLook look;
    eacp::UI::Rect card;
    std::unique_ptr<Parts> parts;
    bool pressedOutside = false, escapeDown = false;
    void layout();
};
} // namespace ny
