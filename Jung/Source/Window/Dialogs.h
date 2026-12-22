// Jung's dialogs inside its window (1.1.0): a card over a dimmed window with a title, a message, an optional name field
// and buttons. A plug-in's window can't count on a window of its own (Logic hosts it in another process), so every
// question and message is drawn here, the same way the Edit panel and the import panel are.

#pragma once

#include "Controls.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace jung::window
{
class Dialogs final : public kit::Component
{
public:
    Dialogs();
    ~Dialogs() override;

    struct Button { std::string text; int result; };

    // A message with OK.
    void message (std::string title, std::string text, bool warning = false);
    // A question: `done` gets the chosen button's result (Escape = the last button's).
    void ask (std::string title, std::string text, std::vector<Button> buttons, std::function<void (int)> done);
    // A name: `done` gets (1 = OK, 0 = cancelled, the text).
    void askText (std::string title, std::string text, std::string initial, std::string okText,
                  std::function<void (int, std::string)> done);

    bool isOpen() const { return isVisible(); }
    std::string shownTitle() const { return title; }
    std::string shownText() const { return body; }
    std::string fieldText() const;
    void setFieldText (const std::string&);   // tests
    void press (int result);                  // as a click on that button would (tests)

    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const kit::Mouse&) override {}
    bool keyPressed (const kit::Key&) override;

private:
    std::string title, body;
    bool warning = false;
    std::vector<Button> choices;
    std::vector<std::unique_ptr<kit::TextButton>> buttons;
    std::unique_ptr<kit::TextField> field;
    std::function<void (int, std::string)> finished;
    void open (std::string t, std::string b, std::vector<Button>, bool withField, std::string initial,
               std::function<void (int, std::string)>);
    Box card() const;
};
} // namespace jung::window
