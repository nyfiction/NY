#include "Metal.h"
#include <algorithm>
#include <cmath>

namespace wuv::ui
{
namespace
{
struct Metal { eacp::Graphics::Image plate, frame; };
Metal& metal() { static Metal m; return m; }

constexpr float pixelsPerPoint = 2.0f;

void tile (Painter& g, const eacp::Graphics::Image& image, const Box& area, float radius, Point at, Color plain)
{
    if (! image.isValid())
    {
        g.setColour (plain);
        g.fillRoundedRect (area, radius);
        return;
    }
    g.tileImage (image, area, radius, at, pixelsPerPoint);
}
} // namespace

void loadMetal (const std::filesystem::path& folder)
{
    auto load = [&] (const char* name) -> eacp::Graphics::Image
    {
        const auto f = folder / name;
        std::error_code ec;
        if (! std::filesystem::exists (f, ec)) return {};
        return eacp::Graphics::Image::load (eacp::FilePath (f.string()));
    };
    metal().plate = load ("metal-plate.jpg");
    metal().frame = load ("metal-frame.jpg");
}

void paintFrameMetal (Painter& g, const Box& area, Point at) { tile (g, metal().frame, area, 0.0f, at, argb (0xff141619)); }

void paintPlate (Painter& g, const Box& r, float radius, Point at)
{
    tile (g, metal().plate, r, radius, at, argb (0xff1b1d22));
    g.setColour (Color::black().withAlpha (0.15f));   // (a little darker than the picture: small grey captions stay at 4 : 1)
    g.fillRoundedRect (r, radius);
    // darker over the last 8 points at each edge
    const float d = std::min ({ 8.0f, r.getWidth() / 2, r.getHeight() / 2 });
    const auto dark = Color::black().withAlpha (0.3f), clear = Color::black().withAlpha (0.0f);
    g.save();
    g.raw().reduceClipRegion (r, eacp::UI::CornerRadii::all (radius));
    g.setGradient ({ 0, r.getY() }, dark, { 0, r.getY() + d }, clear);
    g.fillRect (r.withHeight (d));
    g.setGradient ({ 0, r.getBottom() }, dark, { 0, r.getBottom() - d }, clear);
    g.fillRect (r.withTop (r.getBottom() - d));
    g.setGradient ({ r.getX(), 0 }, dark, { r.getX() + d, 0 }, clear);
    g.fillRect (r.withWidth (d));
    g.setGradient ({ r.getRight(), 0 }, dark, { r.getRight() - d, 0 }, clear);
    g.fillRect (r.withLeft (r.getRight() - d));
    g.restore();
    g.setColour (argb (0xff9a9891).withAlpha (0.3f));   // the worn edge
    g.drawRoundedRect (r.reduced (1.0f), std::max (0.0f, radius - 1.0f), 1.0f);
    g.setColour (argb (0xff0a0b0c));
    g.drawRoundedRect (r, radius, 1.0f);
}

void paintGroove (Painter& g, float x, float top, float height)
{
    g.setColour (Color::black().withAlpha (0.55f));
    g.fillRect (x, top, 1, height);
    g.setColour (Color::white().withAlpha (0.1f));
    g.fillRect (x + 1, top, 1, height);
}
} // namespace wuv::ui
