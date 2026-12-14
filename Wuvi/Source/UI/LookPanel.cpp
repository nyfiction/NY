#include "LookPanel.h"
#include "Core/Look.h"
#include <cstring>

namespace wuvi
{
eacp::Graphics::Image lookSample (const std::string& presetId, int w, int h)
{
    eacp::Graphics::Image img;
    const auto px = look::sampleScene (w, h, presetId);
    if (auto* p = img.prepareForOverwrite (w, h)) std::memcpy (p, px.data(), px.size());
    return img;
}

// ------------------------------------------------------------------------------------------ the presets' grid
LookPicker::LookPicker (App& a) : app (a)
{
    setVisible (false);
    for (const auto& p : look::presets()) thumbs.push_back (lookSample (p.id, thumbW * 2, thumbH * 2));
    close.onClick = [this] { setVisible (false); };
    addAndMakeVisible (close);
}

void LookPicker::show()
{
    setVisible (true);
    toFront();
    repaint();
}

ui::Box LookPicker::cell (int i) const
{
    const int c = i % columns, r = i / columns;
    return { 12.f + c * (thumbW + 12), 40.f + r * (thumbH + 34), (float) thumbW, (float) thumbH };
}

void LookPicker::paint (ui::Painter& g)
{
    const auto b = getLocalBox();
    g.setColour (ui::Color::black().withAlpha (0.35f));
    g.fillRoundedRect (b.translated (0, 4).reduced (2), 10);
    g.setColour (colours::window);
    g.fillRoundedRect (b.withHeight (b.h - 4), 9);
    g.setColour (colours::border);
    g.drawRoundedRect (b.withHeight (b.h - 4).reduced (0.5f), 9, 1.0f);
    drawHeading (g, "LOOK PRESETS", { 14, 13, 200, 14 });
    g.setColour (colours::faint);
    g.setFont (uiFont (11));
    g.drawText ("The shot's cameras: fixed automatically, matched to each other, then this look", { 130, 11, width - 144, 18 });
    auto* shot = app.currentShot();
    const auto current = shot != nullptr ? shot->look : std::string ("natural");
    const auto& list = look::presets();
    for (int i = 0; i < (int) list.size() && i < (int) thumbs.size(); ++i)
    {
        const auto c = cell (i);
        g.drawImage (thumbs[(size_t) i], c);
        const bool chosen = list[(size_t) i].id == current;
        g.setColour (chosen ? colours::accentLight : colours::border);
        g.drawRoundedRect (c.expanded (chosen ? 2.f : 0.5f), 4, chosen ? 2.f : 1.f);
        g.setColour (chosen ? colours::accentLight : colours::textSoft);
        g.setFont (uiFont (12, chosen));
        g.drawText (list[(size_t) i].name, { c.x, c.getBottom() + 4, c.w, 18 }, ui::Align::centred);
    }
}

void LookPicker::mouseUp (const ui::Mouse& m)
{
    auto* shot = app.currentShot();
    const auto& list = look::presets();
    for (int i = 0; i < (int) list.size(); ++i)
        if (cell (i).expanded (4, 22).contains (m.position) && shot != nullptr)
        {
            shot->look = list[(size_t) i].id;
            shot->lookOn = true;   // (choosing a look turns it on)
            app.changed (false);
            setVisible (false);
            if (onChosen) onChosen();
            return;
        }
}

// ------------------------------------------------------------------------------------------ the panel
LookPanel::LookPanel (App& a, LookPicker& p) : app (a), picker (p)
{
    onOff.setClickingTogglesState (false);
    onOff.setFont (uiFont (11.5f, true));
    onOff.setTooltip ("Camera colour for this shot: fixed automatically (brightness, white balance), cameras matched to "
                      "each other, then the look. The displays, apps, windows and texts keep their colours.");
    onOff.onClick = [this]
    {
        auto* shot = app.currentShot();
        if (shot == nullptr || ! hasCamera()) return;
        shot->lookOn = ! shot->lookOn;
        app.changed (false);
        refresh();
    };
    addAndMakeVisible (onOff);
}

bool LookPanel::hasCamera() const
{
    auto* shot = const_cast<App&> (app).currentShot();
    if (shot == nullptr) return false;
    for (const auto& v : shot->video) if (v.kind == VideoKind::camera || v.kind == VideoKind::testPattern) return true;
    return false;
}

void LookPanel::refresh()
{
    auto* shot = app.currentShot();
    const bool on = shot != nullptr && shot->lookOn && hasCamera();
    onOff.setButtonText (on ? "ON" : "OFF");
    onOff.setToggleState (on);
    onOff.setEnabled (hasCamera());
    const auto id = shot != nullptr ? shot->look : std::string ("natural");
    if (id != thumbFor) { thumb = lookSample (id, 96 * 2, 54 * 2); thumbFor = id; }
    repaint();
}

ui::Box LookPanel::presetBox() const { return { 12, 72, getWidth() - 24, 76 }; }

void LookPanel::paint (ui::Painter& g)
{
    g.setColour (colours::panel);
    g.fillRoundedRect (getLocalBox(), 8);
    g.setColour (colours::line);
    g.drawRoundedRect (getLocalBox().reduced (0.5f), 8, 1.0f);
    drawHeading (g, "LOOK", { 14, 13, 60, 14 });
    g.setColour (colours::faint);
    g.setFont (uiFont (11));
    g.drawText (hasCamera() ? "Cameras only" : "No camera in this shot", { 14, 38, getWidth() - 28, 16 });
    // the preset: its sample and name (a click: all of them)
    const auto b = presetBox();
    auto* shot = app.currentShot();
    const bool on = shot != nullptr && shot->lookOn && hasCamera();
    g.setColour (colours::button);
    g.fillRoundedRect (b, 6);
    g.setColour (colours::border);
    g.drawRoundedRect (b.reduced (0.5f), 6, 1);
    const ui::Box t { b.x + 8, b.y + 11, 88, 50 };
    if (thumb.isValid()) g.drawImage (thumb, t, on ? 1.f : 0.45f);
    std::string name = "Natural";
    for (const auto& p : look::presets()) if (shot != nullptr && p.id == shot->look) name = p.name;
    g.setColour (on ? colours::text : colours::muted);
    g.setFont (uiFont (12.5f, true));
    g.drawText (name, { t.getRight() + 10, b.y + 14, b.getRight() - t.getRight() - 16, 18 });
    g.setColour (colours::faint);
    g.setFont (uiFont (11));
    g.drawText ("Change\xE2\x80\xA6", { t.getRight() + 10, b.y + 36, 80, 16 });
}

void LookPanel::resized()
{
    onOff.setBounds (getWidth() - 12 - 52, 8, 52, 24);
}

void LookPanel::mouseUp (const ui::Mouse& m)
{
    if (presetBox().contains (m.position) && hasCamera() && onOpenPicker) onOpenPicker();
}
} // namespace wuvi
