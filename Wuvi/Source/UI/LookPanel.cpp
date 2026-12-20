#include "LookPanel.h"
#include "Metal.h"
#include "Core/Look.h"
#include <cmath>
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

namespace
{
constexpr int columns = 4, gap = 6;
constexpr float gridTop = 70, labelH = 14;
} // namespace

LookPanel::LookPanel (App& a) : app (a)
{
    onOff.setClickingTogglesState (false);
    onOff.setFont (uiFont (11.5f, true));
    onOff.setTooltip ("Camera colour, for every shot: the cameras matched to each other, lightly corrected, then the look. "
                      "The displays, apps, windows and texts keep their colours.");
    onOff.onClick = [this]
    {
        auto* shot = app.currentShot();
        if (shot == nullptr || ! hasCamera()) return;
        cl().lookOn = ! cl().lookOn;
        app.changed (false);
        refresh();
    };
    addAndMakeVisible (onOff);
    match.setClickingTogglesState (false);
    match.setFont (uiFont (11.5f, true));
    match.setTooltip ("Two cameras or more: the best-looking one (the coolest skin, the most contrast) kept as it is, the "
                      "others brought to it - skin, clothes, contrast. Always on while Look is on (Look then corrects them "
                      "all lightly and adds its preset).");
    match.onClick = [this]
    {
        auto* shot = app.currentShot();
        if (shot == nullptr || cameraCount() < 2 || cl().lookOn) return;   // (Look on: Match on, always)
        cl().matchOn = ! cl().matchOn;
        app.changed (false);
        refresh();
    };
    addAndMakeVisible (match);
    // Disco / Jazz: one at a time, with or without Look and Match (the owner, 2026-12-15)
    for (auto [button, mode] : { std::pair { &disco, "disco" }, std::pair { &jazz, "jazz" } })
    {
        button->setClickingTogglesState (false);
        button->setFont (uiFont (11.5f, true));
        button->onClick = [this, mode = std::string (mode)]
        {
            auto* shot = app.currentShot();
            if (shot == nullptr || ! hasCamera()) return;
            cl().beat = cl().beat == mode ? "off" : mode;
            app.changed (false);
            refresh();
        };
        addAndMakeVisible (*button);
    }
    disco.setTooltip ("The cameras' brightness, contrast, hue and saturation jump to each shot's sound, at "
                      "every attack (at least 120 ms apart). For every shot.");
    jazz.setTooltip ("As Disco, at half the tempo (every second attack), gliding more smoothly.");
    // the knobs: the shot's own adjustments after the look (with Look on)
    struct K { ui::Knob* knob; double CameraLook::* field; const char* tip; };
    for (const auto& k : { K { &brightness, &CameraLook::lookBrightness, "Brightness (black and white stay). Double-click: none." },
                           K { &contrast, &CameraLook::lookContrast, "Contrast (black and white stay). Double-click: none." },
                           K { &hue, &CameraLook::lookHue, "Hue: the colours turned around (up to half a turn either way). Double-click: none." },
                           K { &saturation, &CameraLook::lookSaturation, "Saturation: from grey to twice as colourful. Double-click: none." } })
    {
        k.knob->setTooltip (k.tip);
        k.knob->onValueChange = [this, knob = k.knob, field = k.field]
        {
            auto* shot = app.currentShot();
            if (shot == nullptr) return;
            cl().*field = knob->getValue();
            app.changed (false);
            makeThumbs();
        };
        addAndMakeVisible (*k.knob);
    }
    sampleThumbs();
}

void LookPanel::sampleThumbs()
{
    thumbs.clear();
    for (const auto& p : look::presets()) thumbs.push_back (lookSample (p.id, 96 * 2, 54 * 2));
    live = false;
}

int LookPanel::cameraCount() const
{
    auto* shot = const_cast<App&> (app).currentShot();
    int n = 0;
    if (shot != nullptr)
        for (const auto& v : shot->video) if (v.kind == VideoKind::camera || v.kind == VideoKind::testPattern) ++n;
    return n;
}

bool LookPanel::hasCamera() const { return cameraCount() > 0; }

void LookPanel::refresh()
{
    auto* shot = app.currentShot();
    const bool on = shot != nullptr && cl().lookOn && hasCamera();
    onOff.setButtonText (on ? "ON" : "OFF");
    onOff.setToggleState (on);
    onOff.setEnabled (hasCamera());
    // Match: on by itself, or always while Look is on (the owner, 2026-12-14: then it can't be turned off)
    const bool lookOn = shot != nullptr && cl().lookOn;
    const bool matching = shot != nullptr && (cl().matchOn || lookOn) && cameraCount() >= 2;
    match.setButtonText (matching ? "ON" : "OFF");
    match.setToggleState (matching);
    match.setEnabled (cameraCount() >= 2 && ! lookOn);
    brightness.setValue (shot != nullptr ? cl().lookBrightness : 0);
    contrast.setValue (shot != nullptr ? cl().lookContrast : 0);
    hue.setValue (shot != nullptr ? cl().lookHue : 0);
    saturation.setValue (shot != nullptr ? cl().lookSaturation : 0);
    for (auto* k : { &brightness, &contrast, &hue, &saturation }) k->setEnabled (on);
    for (auto [button, mode] : { std::pair { &disco, "disco" }, std::pair { &jazz, "jazz" } })
    {
        const bool lit = shot != nullptr && hasCamera() && cl().beat == mode;
        button->setButtonText (lit ? "ON" : "OFF");
        button->setToggleState (lit);
        button->setEnabled (hasCamera());
    }
    // another shot, or no camera now: the sample scene until its camera's picture comes
    if (live && (shot == nullptr || shot->id != sourceShot || ! hasCamera())) sampleThumbs();
    repaint();
}

void LookPanel::setSource (const LookSource& src)
{
    auto* shot = app.currentShot();
    if (shot == nullptr || src.width <= 0 || src.pixels.size() != (size_t) (src.width * src.height)) return;
    source = src;
    sourceShot = shot->id;
    makeThumbs();
}

void LookPanel::makeThumbs()
{
    auto* shot = app.currentShot();
    if (shot == nullptr || source.width <= 0 || shot->id != sourceShot) return;
    // each look on the camera's picture: Natural's light correction, then the preset, then the knobs (as the engine
    // draws it)
    const look::Adjust adj { cl().lookBrightness, cl().lookContrast, cl().lookHue, cl().lookSaturation };
    const auto& list = look::presets();
    std::vector<look::Rgb> corrected;   // (the light correction once, then each preset)
    corrected.reserve (source.pixels.size());
    for (const auto& px : source.pixels) corrected.push_back (source.light.apply (px));
    thumbs.resize (list.size());
    for (size_t k = 0; k < list.size(); ++k)
    {
        auto& img = thumbs[k];
        auto* p = img.prepareForOverwrite (source.width, source.height);
        if (p == nullptr) continue;
        for (const auto& px : corrected)
        {
            const auto c = look::adjust (adj, look::applyLook (list[k].id, px));
            for (int i = 0; i < 3; ++i) *p++ = (std::uint8_t) std::lround (std::clamp (c[(size_t) i], 0.0, 1.0) * 255);
            *p++ = 255;
        }
    }
    live = true;
    repaint();
}

float LookPanel::contentRight() const { return getWidth() - 12 - 52 - 12; }

ui::Box LookPanel::cell (int i) const
{
    const float tw = (contentRight() - 12 - gap * (columns - 1)) / columns, th = std::round (tw * 9 / 16);
    const int c = i % columns, r = i / columns;
    // the bottom row's names on the same line as the Saturation knob's (the owner, 2026-12-14); the label sits 3 pt
    // under its thumbnail, labelH tall, its text centred, as the knob's (12 pt)
    const auto sat = saturation.labelBox().translated (saturation.getX(), saturation.getY());
    const float row = th + labelH + 6;
    const float top = std::max (gridTop, sat.getCentreY() - labelH / 2 - 3 - th - row);
    return { 12 + c * (tw + gap), top + r * row, tw, th };
}

void LookPanel::setMatching (bool on)
{
    if (! on && ! matching) return;
    matching = on;
    ++spin;
    repaint();
}

void LookPanel::paint (ui::Painter& g)
{
    auto* shot = app.currentShot();
    drawPanelCard (g, getLocalBox().withTrimmedBottom (2));
    // the switches at the left, their names after them; Disco and Jazz at the right, their names before them
    const float nameX = 12 + 52 + 8;
    drawHeading (g, "LOOK", { nameX, 13, 60, 14 });
    g.setColour (colours::faint);
    g.setFont (uiFont (11));
    g.drawText (hasCamera() ? "Cameras only" : "No camera", { nameX + 46, 13, 90, 14 });
    g.setColour (cameraCount() >= 2 ? colours::textSoft : colours::faint);
    g.setFont (uiFont (12, true));
    g.drawText ("Match cameras", { nameX, 40, 120, 18 });
    if (matching && cameraCount() >= 2)
    {
        // working it out (finding the faces can take a second on a slower Mac): a turning arc, "Matching..."
        const float x = nameX + ui::textWidth ("Match cameras", uiFont (12, true)) + 10, cy = 49, r = 6;
        g.setColour (colours::accent);
        ui::PathBuilder arc;
        const double start = spin * 0.35;
        for (int i = 0; i <= 16; ++i)
        {
            const double a = start + 4.4 * i / 16.0;
            const ui::Point p { x + r + r * (float) std::cos (a), cy + r * (float) std::sin (a) };
            if (i == 0) arc.moveTo (p); else arc.lineTo (p);
        }
        g.strokePath (arc, 1.8f);
        g.setFont (uiFont (11.5f));
        g.drawText ("Matching\xE2\x80\xA6", { x + 2 * r + 6, 41, 80, 16 });
    }
    else if (cameraCount() < 2)
    {
        g.setColour (colours::faint);
        g.setFont (uiFont (10.5f));
        g.drawText ("(2+ cameras)", { nameX + ui::textWidth ("Match cameras", uiFont (12, true)) + 6, 41, 80, 16 });
    }
    const bool on2 = shot != nullptr && hasCamera();
    g.setFont (uiFont (12, true));
    g.setColour (on2 ? colours::textSoft : colours::faint);
    g.drawText ("Disco", { contentRight() - 52 - 8 - 60, 11, 60, 18 }, ui::Align::right);
    g.drawText ("Jazz", { contentRight() - 52 - 8 - 60, 40, 60, 18 }, ui::Align::right);
    // (a line between the looks and the knobs)
    g.setColour (colours::line);
    g.fillRect (contentRight() + 6, 12, 1, getHeight() - 26);
    // every look, live; the chosen one framed (bright while Look is on)
    const bool on = shot != nullptr && cl().lookOn && hasCamera();
    const auto current = shot != nullptr ? cl().look : std::string ("natural");
    const auto& list = look::presets();
    if (! list.empty())
    {
        // (a plain dark bed: the looks are judged by their colours)
        const auto first = cell (0), last = cell ((int) list.size() - 1);
        metal::drawBed (g, { first.x - 5, first.y - 5, last.getRight() - first.x + 10, last.getBottom() + labelH + 4 - first.y + 5 });
    }
    for (int i = 0; i < (int) list.size() && i < (int) thumbs.size(); ++i)
    {
        const auto c = cell (i);
        const bool chosen = list[(size_t) i].id == current;
        ui::drawWell (g, c.expanded (1), 3, colours::lane, colours::line);
        if (thumbs[(size_t) i].isValid()) g.drawImage (thumbs[(size_t) i], c, on || ! hasCamera() ? 1.f : 0.6f);
        if (chosen)
        {
            g.setColour (on ? colours::accentLight : colours::muted);
            g.drawRoundedRect (c.expanded (2), 4, 2);
        }
        g.setColour (chosen && on ? colours::accentLight : (chosen ? colours::text : colours::muted));
        g.setFont (uiFont (9.5f, chosen));
        g.drawText (list[(size_t) i].name, { c.x - 3, c.getBottom() + 3, c.w + 6, labelH }, ui::Align::centred);
    }
}

void LookPanel::resized()
{
    onOff.setBounds (12, 8, 52, 24);
    match.setBounds (12, 37, 52, 24);
    disco.setBounds (contentRight() - 52, 8, 52, 24);
    jazz.setBounds (contentRight() - 52, 37, 52, 24);
    // the knobs: a column at the right, from the top to the bottom
    const float x = getWidth() - 10 - 52, top = 10, h = (getHeight() - 2 - top - 8) / 4;
    int i = 0;
    for (auto* k : { &brightness, &contrast, &hue, &saturation }) k->setBounds (x, top + h * (float) i++, 52, h);
}

void LookPanel::mouseUp (const ui::Mouse& m)
{
    auto* shot = app.currentShot();
    if (shot == nullptr || ! hasCamera()) return;
    const auto& list = look::presets();
    for (int i = 0; i < (int) list.size(); ++i)
        if (cell (i).expanded (3, 3).withHeight (cell (i).h + labelH + 6).contains (m.position))
        {
            cl().look = list[(size_t) i].id;
            cl().lookOn = true;   // (choosing a look turns it on)
            app.changed (false);
            refresh();
            return;
        }
}
} // namespace wuvi
