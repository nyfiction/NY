#include "Metal.h"
#include <ResEmbed/ResEmbed.h>
#include <cmath>

namespace wuvi::metal
{
namespace
{
// Decoded once (at the first paint), kept: the window's texture is made from it once too
const eacp::Graphics::Image& picture (const char* name)
{
    auto load = [] (const char* file)
    {
        const auto data = ResEmbed::get (file, "WuviMetal");
        return eacp::Graphics::Image::decode (data.data(), (int) data.size());
    };
    static const auto plate = load ("wuvi-metal-plate.jpg");
    static const auto frame = load ("wuvi-metal-frame.jpg");
    return name[0] == 'p' ? plate : frame;
}

constexpr float pixelsPerPoint = 2;   // (2048 pixels: 1024 points)
// The plates a little darker than the picture: Wuvi's small grey captions keep the contrast they had on the smooth cards
constexpr float plateLevel = 0.85f;

ui::Color level (ui::Color c, float f) { return { c.r * f, c.g * f, c.b * f, 1.f }; }
} // namespace

bool ready() { return picture ("plate").isValid() && picture ("frame").isValid(); }

void drawFrame (ui::Painter& g, ui::Box b, float dim)
{
    g.setColour (ui::argb (0xff1c1d1f));   // (seen only if the picture can't be read)
    g.fillRect (b);
    g.drawTiled (picture ("frame"), b, 0, { b.x, b.y }, pixelsPerPoint, level (ui::Color::white(), dim));
}

void drawPlate (ui::Painter& g, ui::Box b, float radius, std::optional<ui::Color> edge, ui::Color tint)
{
    if (b.w < 4 || b.h < 4) return;
    g.setColour (ui::Color::black().withAlpha (0.22f));
    g.fillRoundedRect (b.translated (0, 2).expanded (1), radius + 1);
    g.setColour (level (ui::argb (0xff373a3e), plateLevel));
    g.fillRoundedRect (b, radius);
    // where in the picture it starts: from its place, so neighbours differ and a panel keeps its own marks
    const ui::Point start { std::fmod (std::abs (b.x * 1.7f + b.w * 0.9f + 137.f), 1024.f), std::fmod (std::abs (b.y * 2.3f + b.w * 0.6f + 71.f), 1024.f) };
    g.drawTiled (picture ("plate"), b, radius, start, pixelsPerPoint, level (tint, plateLevel));
    // darker over the last points
    constexpr int steps = 8;
    for (int i = 0; i < steps; ++i)
    {
        const float k = 1.f - (float) i / steps;
        g.setColour (ui::Color::black().withAlpha (0.30f * k * k));
        g.drawRoundedRect (b.reduced ((float) i), std::max (0.f, radius - (float) i), 1.f);
    }
    g.setColour (ui::argb (0xff9a9891).withAlpha (0.30f));
    g.drawRoundedRect (b.reduced (1.f), std::max (0.f, radius - 1), 1.f);
    g.setColour (edge ? *edge : ui::argb (0xff0c0d0e));
    g.drawRoundedRect (b, radius, 1.f);
}

// (a calm part of the picture: the labels on it are small)
void drawBar (ui::Painter& g, ui::Box b)
{
    g.setColour (level (ui::argb (0xff373a3e), plateLevel));
    g.fillRect (b);
    g.drawTiled (picture ("plate"), b, 0, { 311, 200 }, pixelsPerPoint, level (ui::Color::white(), plateLevel));
    for (int i = 0; i < 8; ++i)
    {
        const float k = 1.f - i / 8.f;
        g.setColour (ui::Color::black().withAlpha (0.30f * k * k));
        g.fillRect (b.x, b.y + (float) i, b.w, 1);
        g.fillRect (b.x, b.getBottom() - 1 - (float) i, b.w, 1);
    }
    g.setColour (ui::argb (0xff9a9891).withAlpha (0.30f));
    g.fillRect (b.x, b.getBottom() - 2, b.w, 1);
    g.setColour (ui::argb (0xff0c0d0e));
    g.fillRect (b.x, b.getBottom() - 1, b.w, 1);
}

void drawBed (ui::Painter& g, ui::Box b)
{
    if (b.w < 4 || b.h < 4) return;
    ui::drawWell (g, b, 5, ui::argb (0xff1d2024), ui::argb (0xff0f1113));
}
} // namespace wuvi::metal
