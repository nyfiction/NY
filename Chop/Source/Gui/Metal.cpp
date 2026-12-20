#include "Metal.h"
#include "Widgets.h"
#include <ResEmbed/ResEmbed.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace sc::metal
{
namespace
{
    using gui::Box;
    using gui::Canvas;
    using gui::Rgb;
    using eacp::Graphics::Image;
    namespace UI = eacp::UI;

    constexpr float tilePoints = 1024.0f;   // a picture is 2048 x 2048, two pixels a point
    const Rgb bare = Rgb::hex (0xff9a9891);   // steel worn bare

    Image decoded (const char* name)
    {
        const auto file = ResEmbed::get (name, "Metal");
        return file ? Image::decode (reinterpret_cast<const std::uint8_t*> (file.data()), (int) file.size()) : Image();
    }
    const Image& plateImage() { static const Image i = decoded ("plate.jpg"); return i; }   // (decoded once a program)
    const Image& frameImage() { static const Image i = decoded ("frame.jpg"); return i; }

    UI::Rect rectOf (Box b) { return { b.x, b.y, b.w, b.h }; }

    // the picture repeated over the box from (u, v) points in, cut to its round corners
    void tiled (Canvas& g, const Image& image, Box b, float radius, float u, float v, Rgb under, float strength = 1.0f)
    {
        const auto texture = g.texture (image);
        g.colour (texture != nullptr ? under : under.lighter (0.1f));   // (a picture that can't be read: plain grey)
        g.fillRound (b, radius);
        if (texture == nullptr)
            return;
        const float scale = (float) image.width() / tilePoints;
        UI::RoundedRect corners;
        corners.rect = rectOf (b);
        corners.radii = UI::CornerRadii::all (radius);
        for (float y = b.y, sv = v; y < b.bottom();)
        {
            const float h = std::min (b.bottom() - y, tilePoints - sv);
            for (float x = b.x, su = u; x < b.right();)
            {
                const float w = std::min (b.right() - x, tilePoints - su);
                g.raw().drawImage (texture, { su * scale, sv * scale, w * scale, h * scale }, { x, y, w, h }, corners, g.faded() * strength);
                x += w;
                su = 0;
            }
            y += h;
            sv = 0;
        }
    }

    void edges (Canvas& g, Box b, float radius)
    {
        g.colour (Rgb { 0, 0, 0, 0.30f });   // darker over its last 8 points
        g.raw().drawShadow ({ rectOf (b), radius, {}, 8.0f, 0.0f, true });
        g.colour (bare.withAlpha (0.30f));
        g.raw().drawRoundedRect (rectOf (b.inset (1.0f)), std::max (0.0f, radius - 1.0f), 1.0f);
        g.colour (Rgb::hex (0xff0a0b0c));
        g.raw().drawRoundedRect (rectOf (b), radius, 1.0f);
    }

    float noise (int i, int salt)   // 0..1, the same every time
    {
        auto h = (std::uint32_t) i * 374761393u + (std::uint32_t) salt * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return (float) ((h ^ (h >> 16)) & 0xffff) / 65535.0f;
    }
    float smoothNoise (float x, int salt)
    {
        const int i = (int) std::floor (x);
        const float t = x - (float) i, k = t * t * (3 - 2 * t);
        return noise (i, salt) * (1 - k) + noise (i + 1, salt) * k;
    }
} // namespace

void plate (Canvas& g, Box b, float radius, Place at)
{
    if (b.empty())
        return;
    // the picture at 90 % over near-black: Chop has many small grey captions, and they read better on it
    tiled (g, plateImage(), b, radius, at.u, at.v, Rgb::hex (0xff0c0d0e), 0.9f);
    edges (g, b, radius);
}

void shadow (Canvas& g, Box b, float radius)
{
    if (b.empty())
        return;
    g.colour (Rgb { 0, 0, 0, 0.55f });
    g.raw().drawShadow ({ rectOf (b), radius, { 0.0f, 2.0f }, 7.0f });
}

void window (Canvas& g, Box b)
{
    tiled (g, frameImage(), b, 0.0f, 0.0f, 0.0f, Rgb::hex (0xff121314));
    // the outer edge, worn: short bare flecks, up to 3 points deep, in patches
    const auto side = [&] (float length, int salt, auto&& box)
    {
        for (int i = 0; i < (int) length; ++i)
        {
            const float patch = smoothNoise ((float) i / 34.0f, salt) - 0.46f;
            const float depth = std::floor ((patch * 5.0f + (noise (i, salt + 1) - 0.45f) * 2.4f) * 2.0f) * 0.5f;
            if (patch <= 0.0f || depth < 0.5f)
                continue;
            g.colour (bare.withAlpha (0.18f + 0.34f * noise (i, salt + 2)));
            g.fill (box ((float) i, std::min (depth, 3.0f)));
        }
    };
    side (b.w, 11, [&] (float i, float d) { return Box { b.x + i, b.y, 1, d }; });
    side (b.w, 23, [&] (float i, float d) { return Box { b.x + i, b.bottom() - d, 1, d }; });
    side (b.h, 37, [&] (float i, float d) { return Box { b.x, b.y + i, d, 1 }; });
    side (b.h, 51, [&] (float i, float d) { return Box { b.right() - d, b.y + i, d, 1 }; });
}

void panel (Canvas& g, Box b, float radius)
{
    tiled (g, frameImage(), b, radius, 420.0f, 260.0f, Rgb::hex (0xff121314));
    edges (g, b, radius);
}
} // namespace sc::metal
