#include "Dialogs.h"
#include <algorithm>

namespace jung::window
{
Dialogs::Dialogs()
{
    setVisible (false);
}

Dialogs::~Dialogs() = default;

void Dialogs::message (std::string t, std::string text, bool isWarning)
{
    open (std::move (t), std::move (text), { { "OK", 1 } }, false, {}, {});
    warning = isWarning;
}

void Dialogs::ask (std::string t, std::string text, std::vector<Button> b, std::function<void (int)> done)
{
    open (std::move (t), std::move (text), std::move (b), false, {},
          [done = std::move (done)] (int r, std::string) { if (done) done (r); });
}

void Dialogs::askText (std::string t, std::string text, std::string initial, std::string okText,
                       std::function<void (int, std::string)> done)
{
    open (std::move (t), std::move (text), { { std::move (okText), 1 }, { "Cancel", 0 } }, true, std::move (initial), std::move (done));
}

void Dialogs::open (std::string t, std::string b, std::vector<Button> list, bool withField, std::string initial,
                    std::function<void (int, std::string)> done)
{
    title = std::move (t);
    body = std::move (b);
    warning = false;
    choices = std::move (list);
    finished = std::move (done);
    buttons.clear();
    for (const auto& c : choices)
    {
        auto button = std::make_unique<kit::TextButton> (c.text);
        styleButton (*button);
        const int result = c.result;
        button->onClick = [this, result] { press (result); };
        addAndMakeVisible (*button);
        buttons.push_back (std::move (button));
    }
    if (! buttons.empty())
        buttons.front()->setToggleState (true);   // the default (Return)
    field.reset();
    if (withField)
    {
        field = std::make_unique<kit::TextField> (initial);
        field->setFont (font (14.0f));
        field->onReturnKey = [this] { press (choices.empty() ? 1 : choices.front().result); };
        field->onEscapeKey = [this] { press (choices.empty() ? 0 : choices.back().result); };
        addAndMakeVisible (*field);
    }
    setVisible (true);
    toFront();
    resized();
    repaint();
    if (field != nullptr)
    {
        field->focus();
        field->selectAll();
    }
}

std::string Dialogs::fieldText() const { return field != nullptr ? field->getText() : std::string(); }
void Dialogs::setFieldText (const std::string& t) { if (field != nullptr) field->setText (t); }

void Dialogs::press (int result)
{
    if (! isVisible())
        return;
    auto done = std::move (finished);
    const auto text = fieldText();
    setVisible (false);
    // (the buttons stay until the next dialog: this may run inside one of their clicks)
    if (done)
        done (result, text);
}

Box Dialogs::card() const
{
    const float w = 460.0f;
    float h = 130.0f + (field != nullptr ? 40.0f : 0.0f);
    const float lines = std::max (1.0f, std::ceil (kit::textWidth (body, font (14.0f)) / (w - 48.0f)))
                        + (float) std::count (body.begin(), body.end(), '\n');
    h += std::min (12.0f, lines) * 19.0f;
    return { (getWidth() - w) * 0.5f, (getHeight() - h) * 0.42f, w, h };
}

void Dialogs::resized()
{
    const auto c = card();
    float x = c.getRight() - 24.0f;
    for (auto& b : buttons)
    {
        const float w = std::max (90.0f, kit::textWidth (b->getButtonText(), font (12.5f)) + 28.0f);
        x -= w;
        b->setBounds (Box { x, c.getBottom() - 46.0f, w, 28.0f });
        x -= 8.0f;
    }
    if (field != nullptr)
        field->setBounds (Box { c.x + 24.0f, c.getBottom() - 94.0f, c.w - 48.0f, 30.0f });
}

void Dialogs::paint (Painter& g)
{
    g.fillAll (colours::black.withAlpha (0.55f));
    const auto c = card();
    g.setColour (colours::panel);
    g.fillRoundedRect (c, 10.0f);
    g.setColour (warning ? colours::warning : colours::panelEdge);
    g.drawRoundedRect (c.reduced (0.5f), 10.0f, 1.0f);
    g.setColour (warning ? colours::warning : colours::accent);
    g.setFont (font (17.0f, true));
    g.drawText (title, Box { c.x + 24.0f, c.y + 18.0f, c.w - 48.0f, 24.0f }, kit::Align::left);
    g.setColour (colours::text);
    g.setFont (font (14.0f));
    const float bottom = c.getBottom() - 56.0f - (field != nullptr ? 44.0f : 0.0f);
    g.drawWrapped (body, Box { c.x + 24.0f, c.y + 52.0f, c.w - 48.0f, bottom - c.y - 52.0f });
    if (field != nullptr)
    {
        g.setColour (colours::control);
        g.fillRoundedRect (field->getBox(), 5.0f);
        g.setColour (colours::accent.withAlpha (0.6f));
        g.drawRoundedRect (field->getBox().reduced (0.5f), 5.0f, 1.0f);
    }
}

bool Dialogs::keyPressed (const kit::Key& k)
{
    if (! isVisible() || choices.empty())
        return false;
    if (k.key == kit::Key::escape) { press (choices.back().result); return true; }
    if (k.key == kit::Key::returnKey) { press (choices.front().result); return true; }
    return true;   // a dialog keeps the keys while it is open
}
} // namespace jung::window
