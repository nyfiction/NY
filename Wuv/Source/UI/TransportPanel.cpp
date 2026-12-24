#include "TransportPanel.h"
#include "Kit/Widgets.h"
#include "Theme.h"
#include <GuideButton/GuideButton.h>
#include <algorithm>
#include <cmath>

namespace wuv
{
void GuideKey::paint (ui::Painter& g)
{
    const auto r = getLocalBox().reduced (1.0f);
    g.setColour (over ? colours::text : colours::muted);
    g.drawRoundedRect (r, r.getHeight() / 2, 1.2f);
    g.setColour (colours::text);
    g.setFont (uiFont (11.0f, true));
    g.drawText ("?", r, ui::Align::centred, false);
}
void GuideKey::mouseUp (const ui::Mouse& m) { if (getLocalBox().contains (m.position)) ny::openGuide ("Wuv", "wuv-releases"); }

TransportPanel::Button::Button (const std::string& n, Icon i, ui::Color f, ui::Color g)
    : name (n), icon (i), fill (f), glyph (g) {}

void TransportPanel::Button::mouseUp (const ui::Mouse& m)
{
    down = false;
    repaint();
    if (getLocalBox().contains (m.position) && onClick) onClick();
}

void TransportPanel::Button::paint (ui::Painter& g)
{
    // 1.1.0 (the owner's new look): hardware keys - cream, Record red; a toggle that's on (Loop) lights its icon
    auto r = getLocalBox().reduced (0.5f);
    const bool isRecord = icon == Icon::record;
    const bool on = toggled, enabled = isEnabled();
    ui::paintRaised (g, getLocalBox(), isRecord ? recordRed() : colours::cream, 7.0f, over, down, enabled);
    if (! down) r = r.withHeight (r.getHeight() - 1.5f);   // the face (above its lip)
    ui::Color c = isRecord ? colours::white : on ? colours::accent.darker (0.35f) : colours::creamText;
    if (! enabled) c = ui::widgetColours().keyOffText;   // (on the dark grey of an unavailable key)
    g.setColour (c);
    const bool coloured = isRecord;
    const float s = std::min (r.getWidth(), r.getHeight());
    if (icon == Icon::record)   // a white dot in the red: the universal record sign
        g.fillEllipse (r.withSizeKeepingCentre (s * 0.42f, s * 0.42f));
    else
        drawIcon (g, icon, r.withSizeKeepingCentre (s * (coloured ? 0.48f : 0.44f), s * (coloured ? 0.48f : 0.44f)));
}

TransportPanel::TransportPanel (ui::Commands& cm, AppState& s)
    : commands (cm), state (s),
      record ("Record", Icon::record, recordRed(), colours::white),
      play ("Play", Icon::play, colours::accent, ui::argb (0xff0d1013)),
      toStart ("Go to start", Icon::toStart),
      stop ("Stop", Icon::stop),
      loop ("Loop", Icon::loop)
{
    record.setTooltip ("Record (Cmd-R): opens the Record window");
    play.setTooltip ("Play / Pause (Space)");
    toStart.setTooltip ("Go to start (Home)");
    stop.setTooltip ("Stop (Return to where it started)");
    loop.setTooltip ("Loop the selection (L)");
    for (auto [b, id] : { std::pair<Button*, int> { &record, cmd::recordNew }, { &play, cmd::playStop },
                          { &toStart, cmd::toStart }, { &stop, cmd::stop }, { &loop, cmd::loop } })
    {
        addAndMakeVisible (*b);
        const auto commandId = id;
        b->onClick = [this, commandId] { commands.invoke (commandId); };
    }
    guide.setTooltip ("The Getting Started guide");
    addAndMakeVisible (guide);
    refresh();
}

void TransportPanel::refresh()
{
    const bool playing = view != nullptr && view->isPlayingThis();
    play.setIcon (playing ? Icon::pause : Icon::play);
    loop.setToggleState (state.player.isLooping());
    for (auto* b : { &play, &toStart, &stop, &loop })
        b->setEnabled (view != nullptr);
    // (Record is always on: it can start a new recording with nothing open)
}

void TransportPanel::paint (ui::Painter& g)
{
    ui::paintPlate (g, getLocalBox(), 0.0f, { 130, 610 });   // 1.3.0 (the owner): Tarnished Steel
    // NY | WUV v<version> (as Chop, Jung and Mug Synth). 1.0.22 (the owner): the letters' middles on the buttons'
    // middle line (measured on the drawn letters: WUV sat 0.5 pt low, the version 3 pt low), and the divider halfway
    // between NY's last letter and WUV's first (it was 3 pt from NY, 9.5 from WUV)
    const float x = 16, h = (float) getHeight();
    ui::Font ny;
    ny.family = "Georgia";
    ny.pointSize = 22;
    ny.style = eacp::UI::FontStyle::Bold;
    // 1.1.0 (the owner's new look): NY on a small cream plate (it takes the divider's place), WUV in white
    const float nyW = std::ceil (ui::textWidth ("NY", ny));
    g.setColour (colours::cream);
    g.fillRoundedRect ({ x - 4, std::round (h / 2) - 14, nyW + 8, 28 }, 3.0f);
    g.setColour (colours::creamText);
    g.setFont (ny);
    g.drawText ("NY", { x, 0, 36, h }, ui::Align::left, false);
    const auto name = uiFont (26.0f, true);
    g.setColour (colours::text);
    g.setFont (name);
    g.drawText ("WUV", { x + 48, -0.5f, 90, h }, ui::Align::left, false);
    const float nameW = std::ceil (ui::textWidth ("WUV", name));
    g.setColour (colours::muted);
    g.setFont (uiFont (11.5f));
    g.drawText (std::string ("v") + WUV_VERSION, { x + 48 + nameW + 8, 0, 80, h }, ui::Align::left, false);
}

void TransportPanel::mouseUp (const ui::Mouse& m)
{
    if (markBox().contains (m.position) && onAbout) onAbout();
}

void TransportPanel::mouseMove (const ui::Mouse& m)
{
    setMouseCursor (markBox().contains (m.position) ? eacp::Graphics::MouseCursor::PointingHand : eacp::Graphics::MouseCursor::Default);
}

void TransportPanel::resized()
{
    guide.setBounds (fileButtonsX - 34, std::round ((getHeight() - 18) / 2.0f), 18, 18);   // after the version
    // one row on the right, all the same size, Go to start first (1.0.20, the owner)
    float x = std::round (getWidth() - layout::rightMargin - transportWidth());
    const float y = std::round ((getHeight() - buttonHeight) / 2);
    for (auto* b : { &toStart, &record, &play, &stop, &loop })
    {
        b->setBounds (x, y, buttonWidth, buttonHeight);
        x += buttonWidth + buttonGap;
    }
}
} // namespace wuv
