#include "TransportPanel.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>

namespace wuv
{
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
    auto r = getLocalBox().reduced (0.5f);
    const bool coloured = fill.a != 0;
    const bool on = toggled, enabled = isEnabled();
    auto f = ! enabled ? colours::button : coloured ? fill : on ? colours::buttonOn : colours::button;
    if (enabled && (over || down)) f = f.brighter (down ? 0.25f : 0.12f);
    g.setColour (f);
    g.fillRoundedRect (r, 7.0f);
    g.setColour (! enabled ? colours::border : coloured ? f.brighter (0.3f) : on ? colours::accent.withAlpha (0.7f) : colours::border);
    g.drawRoundedRect (r, 7.0f, 1.0f);
    ui::Color c = ! enabled ? colours::faint : coloured ? glyph : on ? colours::accentLight : colours::textSoft;
    g.setColour (c);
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
    g.fillAll (colours::chrome);
    g.setColour (colours::line);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, getWidth());
    // NY | WUV v<version> (as Chop, Jung and Mug Synth). 1.0.22 (the owner): the letters' middles on the buttons'
    // middle line (measured on the drawn letters: WUV sat 0.5 pt low, the version 3 pt low), and the divider halfway
    // between NY's last letter and WUV's first (it was 3 pt from NY, 9.5 from WUV)
    const float x = 16, h = (float) getHeight();
    ui::Font ny;
    ny.family = "Georgia";
    ny.pointSize = 22;
    ny.style = eacp::UI::FontStyle::Bold;
    g.setColour (colours::text);
    g.setFont (ny);
    g.drawText ("NY", { x, 0, 36, h }, ui::Align::left, false);
    g.setColour (colours::faint);
    g.fillRect (x + 41, 14, 1, h - 28);
    const auto name = uiFont (26.0f, true);
    g.setColour (colours::accent);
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

void TransportPanel::resized()
{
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
