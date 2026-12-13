#include "ShowoffOverlay.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace jung::window
{
namespace
{
using showoff::Icon;
using Path = kit::PathBuilder;
using Transform = eacp::GPUWidgets::AffineTransform;

constexpr float pi = 3.14159265358979f;
constexpr float twoPi = 2.0f * pi;

// A four-pointed sparkle centred at (x, y).
void sparkle (Path& p, float x, float y, float r)
{
    p.moveTo ({ x, y - r });
    p.quadTo (x, y, x + r, y);
    p.quadTo (x, y, x, y + r);
    p.quadTo (x, y, x - r, y);
    p.quadTo (x, y, x, y - r);
    p.close();
}

void line (Path& p, float x1, float y1, float x2, float y2)
{
    p.moveTo ({ x1, y1 });
    p.lineTo ({ x2, y2 });
}

void ellipse (Path& p, float x, float y, float w, float h) { p.addEllipse (Box { x, y, w, h }); }
void rectangle (Path& p, float x, float y, float w, float h) { p.addRect (Box { x, y, w, h }); }
void roundedRect (Path& p, float x, float y, float w, float h, float r) { p.addRoundedRect (Box { x, y, w, h }, r); }

void snare (Path& p, float x, float y, float w, float h)   // a drum seen from the front, slightly from above
{
    const float e = w * 0.28f;
    ellipse (p, x, y, w, e);
    line (p, x, y + e * 0.5f, x, y + h);
    line (p, x + w, y + e * 0.5f, x + w, y + h);
    p.moveTo ({ x, y + h });
    p.quadTo (x + w * 0.5f, y + h + e * 0.9f, x + w, y + h);
    for (int i = 1; i < 5; ++i)   // tension rods
    {
        const float lx = x + w * (float) i / 5.0f;
        const float sag = e * 0.45f * std::sin (pi * (float) i / 5.0f);
        line (p, lx, y + e * 0.5f + sag, lx, y + h + sag);
    }
}

// The words: wrapped at spaces into lines no wider than `width` (a word wider than that stays on its own line).
std::vector<std::string> wrap (std::string_view text, float width, const kit::Font& f)
{
    std::vector<std::string> lines;
    std::string current, word;
    auto put = [&]
    {
        if (word.empty()) return;
        const auto tried = current.empty() ? word : current + " " + word;
        if (! current.empty() && kit::textWidth (tried, f) > width)
        {
            lines.push_back (current);
            current = word;
        }
        else
            current = tried;
        word.clear();
    };
    for (const char c : text)
    {
        if (c == ' ') put();
        else if (c == '\n') { put(); lines.push_back (current); current.clear(); }
        else word += c;
    }
    put();
    if (! current.empty() || lines.empty()) lines.push_back (current);
    return lines;
}
} // namespace

//==============================================================================

namespace showoffdraw
{
kit::Font helvetica (float height, bool bold)
{
    kit::Font f;
#if defined (_WIN32)
    f.family = "Arial";
#else
    f.family = "Helvetica Neue";
#endif
    f.pointSize = height / 1.19f;
    f.style = bold ? eacp::UI::FontStyle::Bold : eacp::UI::FontStyle::Regular;
    return f;
}

void drawFitted (Painter& g, std::string_view text, const Box& area, float height, bool bold, int maxLines,
                 kit::Align vertical, kit::Align horizontal, float scale, kit::Point centre)
{
    if (text.empty() || area.w <= 0.0f) return;
    maxLines = std::max (1, maxLines);

    // The largest size (down to 0.7 of the asked one) at which every line fits.
    float size = height;
    std::vector<std::string> lines;
    for (;;)
    {
        const auto f = helvetica (size, bold);
        lines = wrap (text, area.w, f);
        bool fits = (int) lines.size() <= maxLines && (float) lines.size() * size <= area.h + 0.5f;
        for (const auto& l : lines)
            fits = fits && kit::textWidth (l, f) <= area.w + 0.5f;
        if (fits || size <= height * 0.7f) break;
        size = std::max (height * 0.7f, size * 0.95f);
    }
    if ((int) lines.size() > maxLines)   // still too many: the rest joins the last line, cut with "..." when drawn
    {
        for (size_t i = (size_t) maxLines; i < lines.size(); ++i)
            lines[(size_t) maxLines - 1] += " " + lines[i];
        lines.resize ((size_t) maxLines);
    }

    const float n = (float) lines.size();
    float top = area.y;
    if (vertical == kit::Align::bottomLeft) top = area.getBottom() - n * size;
    else if (vertical == kit::Align::left) top = area.y + (area.h - n * size) * 0.5f;

    auto map = [&] (const Box& b)
    {
        return Box { centre.x + (b.x - centre.x) * scale, centre.y + (b.y - centre.y) * scale, b.w * scale, b.h * scale };
    };
    g.setFont (helvetica (size * scale, bold));
    for (size_t i = 0; i < lines.size(); ++i)
        g.drawText (lines[i], map (Box { area.x, top + (float) i * size, area.w, size }), horizontal, true);
}

Transform fitInto (const kit::PathBuilder& p, const Box& area)
{
    const auto b = p.getBounds();
    if (b.w <= 0.0f && b.h <= 0.0f) return {};
    const float s = std::min (b.w > 0.0f ? area.w / b.w : 1.0e6f, b.h > 0.0f ? area.h / b.h : 1.0e6f);
    const float x = area.x + (area.w - b.w * s) * 0.5f, y = area.y + (area.h - b.h * s) * 0.5f;
    return Transform::translation (-b.x, -b.y).then (Transform::scaling (s, s)).then (Transform::translation (x, y));
}

void dropShadow (Painter& g, const Box& box, float cornerRadius, float offsetY, float blur, Color colour)
{
    g.drawShadow (box, cornerRadius, offsetY, blur, colour);
}
} // namespace showoffdraw

//==============================================================================

Color ShowoffOverlay::iconColourFor (Icon icon)
{
    switch (icon)
    {
        case Icon::bass:        return colours::bass;
        case Icon::drums:       return colours::voice (0);
        case Icon::chorus:      return colours::accent;
        case Icon::breakdown:   return colours::warning;
        case Icon::acoustic:    return colours::voice (7);
        case Icon::synth:       return colours::voice (2);
        case Icon::polyrhythm:  return colours::voice (4);
        case Icon::rolls:       return colours::voice (1);
        case Icon::bend:        return colours::voice (3);
        case Icon::fusion:      return colours::voice (6);
        case Icon::jungle:      return colours::playing;
        case Icon::dnb:         return colours::voice (3);
        case Icon::electronic:  return colours::voice (2);
        case Icon::dubstep:     return colours::voice (4);
        case Icon::funk:        return colours::voice (5);
        case Icon::bendDown:    return colours::voice (3);
        case Icon::modWheel:    return colours::accent;
        case Icon::bassPressure: return colours::bass;
        case Icon::upright:     return colours::voice (7);
        case Icon::synthBass:   return colours::voice (2);
    }
    return colours::accent;
}

kit::PathBuilder ShowoffOverlay::iconPath (Icon icon)
{
    Path p;
    switch (icon)
    {
        case Icon::bass:
        {
            // A bass guitar: body, pickup, a long neck with frets, the headstock with four pegs; laid at an angle.
            ellipse (p, 4, 34, 34, 32);
            ellipse (p, 22, 39, 18, 22);
            roundedRect (p, 14, 44, 8, 12, 2);
            rectangle (p, 38, 46, 46, 8);
            for (float fx : { 46.0f, 54.0f, 62.0f, 70.0f, 78.0f })
                line (p, fx, 46, fx, 54);
            roundedRect (p, 84, 42, 14, 16, 3);
            for (float py : { 44.0f, 49.0f, 54.0f })
                ellipse (p, 99, py - 1.5f, 3, 3);
            for (float sy : { 47.5f, 50.0f, 52.5f })
                line (p, 10, sy, 86, sy);
            p.applyTransform (Transform::rotationAbout (-0.62f, { 50, 50 }));
            break;
        }
        case Icon::drums:
            snare (p, 14, 46, 72, 30);
            line (p, 22, 10, 58, 44);   // two sticks
            line (p, 78, 10, 42, 44);
            ellipse (p, 19, 7, 6, 6);
            ellipse (p, 75, 7, 6, 6);
            break;
        case Icon::acoustic:
            ellipse (p, 28, 42, 44, 44);   // the bass drum
            ellipse (p, 40, 54, 20, 20);
            snare (p, 8, 30, 26, 16);        // two toms
            snare (p, 66, 30, 26, 16);
            ellipse (p, 2, 8, 40, 7);         // a cymbal on its stand
            line (p, 22, 15, 22, 28);
            line (p, 34, 86, 28, 96);         // the spurs
            line (p, 66, 86, 72, 96);
            break;
        case Icon::synth:
            roundedRect (p, 6, 22, 88, 58, 6);
            for (int i = 0; i < 3; ++i)   // knobs
            {
                const float cx = 20.0f + (float) i * 14.0f;
                ellipse (p, cx - 5, 30, 10, 10);
                line (p, cx, 35, cx + 3, 31);
            }
            roundedRect (p, 64, 30, 22, 10, 2);   // the display
            for (int r = 0; r < 2; ++r)
                for (int c = 0; c < 4; ++c)
                    roundedRect (p, 14.0f + (float) c * 19.0f, 48.0f + (float) r * 15.0f, 14, 11, 2);
            break;
        case Icon::chorus:
            line (p, 50, 90, 50, 22);   // an arrow up, with sparkles
            line (p, 50, 22, 36, 38);
            line (p, 50, 22, 64, 38);
            sparkle (p, 22, 22, 10);
            sparkle (p, 80, 34, 8);
            sparkle (p, 76, 76, 11);
            sparkle (p, 24, 66, 6);
            break;
        case Icon::breakdown:
            p.moveTo ({ 58, 4 });   // a lightning bolt
            p.lineTo ({ 24, 54 });
            p.lineTo ({ 46, 54 });
            p.lineTo ({ 38, 96 });
            p.lineTo ({ 78, 40 });
            p.lineTo ({ 55, 40 });
            p.close();
            break;
        case Icon::polyrhythm:
        {
            ellipse (p, 8, 8, 84, 84);   // three against four
            ellipse (p, 28, 28, 44, 44);
            for (int i = 0; i < 3; ++i)
            {
                const float a = twoPi * (float) i / 3.0f - pi * 0.5f;
                ellipse (p, 50 + 42 * std::cos (a) - 6, 50 + 42 * std::sin (a) - 6, 12, 12);
            }
            for (int i = 0; i < 4; ++i)
            {
                const float a = twoPi * (float) i / 4.0f - pi * 0.5f;
                rectangle (p, 50 + 22 * std::cos (a) - 4, 50 + 22 * std::sin (a) - 4, 8, 8);
            }
            break;
        }
        case Icon::rolls:
            for (int i = 0; i < 3; ++i)   // chevrons and speed lines
            {
                const float x = 34.0f + (float) i * 20.0f;
                p.moveTo ({ x, 28 });
                p.lineTo ({ x + 18, 50 });
                p.lineTo ({ x, 72 });
            }
            line (p, 4, 36, 26, 36);
            line (p, 0, 50, 26, 50);
            line (p, 4, 64, 26, 64);
            break;
        case Icon::bend:
            p.moveTo ({ 6, 80 });   // a curve bending upward, with an arrow
            p.cubicTo (40, 80, 50, 70, 60, 50);
            p.cubicTo (68, 34, 76, 24, 90, 20);
            line (p, 90, 20, 76, 14);
            line (p, 90, 20, 82, 33);
            line (p, 6, 90, 94, 90);
            break;
        case Icon::bendDown:
            p.moveTo ({ 6, 20 });   // a curve bending downward, with an arrow
            p.cubicTo (40, 20, 50, 30, 60, 50);
            p.cubicTo (68, 66, 76, 76, 90, 80);
            line (p, 90, 80, 76, 86);
            line (p, 90, 80, 82, 67);
            line (p, 6, 10, 94, 10);
            break;
        case Icon::modWheel:
            roundedRect (p, 30, 6, 40, 88, 8);   // a wheel in its slot, ribbed, and an arrow up
            roundedRect (p, 40, 16, 20, 68, 6);
            for (int i = 0; i < 7; ++i)
                line (p, 44, 26.0f + (float) i * 8.0f, 56, 26.0f + (float) i * 8.0f);
            line (p, 86, 80, 86, 22);
            line (p, 86, 22, 78, 32);
            line (p, 86, 22, 94, 32);
            break;
        case Icon::bassPressure:
            roundedRect (p, 30, 50, 40, 46, 5);   // a key pressed down: arrows onto it
            line (p, 30, 62, 70, 62);
            for (float x : { 34.0f, 50.0f, 66.0f })
            {
                line (p, x, 6, x, 36);
                line (p, x, 36, x - 7, 28);
                line (p, x, 36, x + 7, 28);
            }
            break;
        case Icon::upright:
            // A double bass: sloping shoulders, the C-bout waist, a wide lower bout, f-holes, bridge, strings, the
            // short neck with its scroll, the endpin.
            p.moveTo ({ 45, 30 });
            p.cubicTo (36, 32, 30, 38, 30, 46);
            p.cubicTo (30, 54, 35, 58, 33, 62);
            p.cubicTo (20, 70, 20, 92, 50, 96);
            p.cubicTo (80, 92, 80, 70, 67, 62);
            p.cubicTo (65, 58, 70, 54, 70, 46);
            p.cubicTo (70, 38, 64, 32, 55, 30);
            p.close();
            roundedRect (p, 45, 8, 10, 24, 2);
            ellipse (p, 44, 0, 12, 9);
            p.moveTo ({ 38, 64 }); p.cubicTo (34, 68, 42, 74, 37, 80);
            p.moveTo ({ 62, 64 }); p.cubicTo (66, 68, 58, 74, 63, 80);
            line (p, 42, 80, 58, 80);
            line (p, 48, 10, 48, 88);
            line (p, 52, 10, 52, 88);
            line (p, 50, 96, 50, 100);
            break;
        case Icon::synthBass:
            p.moveTo ({ 6, 44 });   // a sawtooth over three keys
            for (int i = 0; i < 4; ++i)
            {
                const float x = 6.0f + (float) i * 22.0f;
                p.lineTo ({ x + 22, 10 });
                p.lineTo ({ x + 22, 44 });
            }
            rectangle (p, 14, 56, 24, 40);
            rectangle (p, 38, 56, 24, 40);
            rectangle (p, 62, 56, 24, 40);
            rectangle (p, 32, 56, 12, 24);
            rectangle (p, 56, 56, 12, 24);
            break;
        case Icon::fusion:
            ellipse (p, 14, 68, 22, 16);   // two beamed eighth notes
            ellipse (p, 58, 58, 22, 16);
            line (p, 35, 74, 35, 22);
            line (p, 79, 64, 79, 12);
            line (p, 35, 22, 79, 12);
            line (p, 35, 32, 79, 22);
            sparkle (p, 88, 82, 7);
            break;
        case Icon::jungle:
            p.moveTo ({ 50, 96 });   // a leaf, its rib and veins
            p.cubicTo (48, 70, 52, 40, 50, 6);
            p.moveTo ({ 50, 6 });
            p.cubicTo (88, 26, 86, 70, 50, 88);
            p.cubicTo (14, 70, 12, 26, 50, 6);
            for (int i = 0; i < 4; ++i)
            {
                const float y = 28.0f + (float) i * 14.0f;
                line (p, 50, y, 72 - (float) i * 2, y - 10);
                line (p, 50, y, 28 + (float) i * 2, y - 10);
            }
            break;
        case Icon::dnb:
            roundedRect (p, 18, 4, 64, 92, 6);   // a speaker cabinet
            ellipse (p, 30, 40, 40, 40);
            ellipse (p, 42, 52, 16, 16);
            ellipse (p, 42, 14, 16, 16);
            break;
        case Icon::electronic:
            p.moveTo ({ 6, 32 });   // a sine over a square wave
            for (int i = 1; i <= 44; ++i)
                p.lineTo ({ 6.0f + (float) i * 2.0f, 32.0f - 16.0f * std::sin ((float) i / 44.0f * twoPi * 2.0f) });
            p.moveTo ({ 6, 82 });
            for (int i = 0; i < 4; ++i)
            {
                const float x = 6.0f + (float) i * 22.0f;
                p.lineTo ({ x, 62 });
                p.lineTo ({ x + 11, 62 });
                p.lineTo ({ x + 11, 82 });
                p.lineTo ({ x + 22, 82 });
            }
            break;
        case Icon::dubstep:
            p.moveTo ({ 4, 50 });   // a wobble: a wave swelling and shrinking
            for (int i = 1; i <= 92; ++i)
            {
                const float t = (float) i / 92.0f;
                const float env = 6.0f + 34.0f * std::abs (std::sin (t * pi * 2.0f));
                p.lineTo ({ 4.0f + (float) i, 50.0f - env * std::sin (t * twoPi * 6.0f) });
            }
            break;
        case Icon::funk:
            ellipse (p, 4, 10, 80, 80);   // a record and its tone arm
            ellipse (p, 30, 36, 28, 28);
            ellipse (p, 42, 48, 4, 4);
            ellipse (p, 14, 20, 60, 60);
            line (p, 92, 6, 92, 40);
            line (p, 92, 40, 66, 66);
            roundedRect (p, 60, 62, 10, 8, 2);
            break;
    }
    return p;
}

//==============================================================================

ShowoffOverlay::ShowoffOverlay()
{
    setInterceptsMouseClicks (false);
    setVisible (false);
}

void ShowoffOverlay::show (const showoff::Message& m)
{
    message = m;
    startMs = kit::milliseconds();
    frozenMs = -1.0;
    setVisible (true);
    toFront();
    startTimerHz (60);
    repaint();
}

void ShowoffOverlay::setFrozenAt (double ms)
{
    frozenMs = ms;
    startMs = 1.0;
    stopTimer();
    setVisible (true);
    repaint();
}

double ShowoffOverlay::elapsed() const
{
    return frozenMs >= 0.0 ? frozenMs : kit::milliseconds() - startMs;
}

void ShowoffOverlay::timerCallback()
{
    if (elapsed() >= durationMs)
    {
        stopTimer();
        startMs = 0.0;
        setVisible (false);
        return;
    }
    repaint();
}

void ShowoffOverlay::paint (Painter& g)
{
    if (! isShowing())
        return;
    const double t = elapsed();
    // Pop in (180 ms, a little overshoot), hold, fade out (the last 350 ms).
    const float in = (float) std::clamp (t / 180.0, 0.0, 1.0);
    const float out = (float) std::clamp ((durationMs - t) / 350.0, 0.0, 1.0);
    const float alpha = std::min (in, out);
    const float back = 1.70158f, u = in - 1.0f;
    const float scale = (0.86f + 0.14f * (1.0f + (back + 1.0f) * u * u * u + back * u * u)) * (1.0f + 0.03f * (1.0f - out));
    auto faded = [alpha] (Color c) { return kit::withMultipliedAlpha (c, alpha); };

    g.fillAll (colours::black.withAlpha (0.5f * alpha));

    // Everything on the card is drawn scaled by `scale` about the card's centre; the whole card fades by `alpha`.
    const auto colour = iconColourFor (message.icon);
    const Box card = getLocalBox().withSizeKeepingCentre (700.0f, 290.0f);
    const kit::Point centre = card.getCentre();
    auto map = [&] (const Box& b)
    {
        return Box { centre.x + (b.x - centre.x) * scale, centre.y + (b.y - centre.y) * scale, b.w * scale, b.h * scale };
    };
    const auto toCard = Transform::translation (-centre.x, -centre.y)
                            .then (Transform::scaling (scale, scale)).then (Transform::translation (centre.x, centre.y));

    const Box shown = map (card);
    showoffdraw::dropShadow (g, shown, 28.0f * scale, 16.0f * scale, 48.0f * scale, colours::black.withAlpha (0.7f * alpha));
    g.setGradient ({ shown.x, shown.y }, faded (colours::argb (0xff292723)), { shown.x, shown.getBottom() },
                   faded (colours::argb (0xff121110)));
    g.fillRoundedRect (shown, 28.0f * scale);
    // The outline (2.5 wide, centred on the card's edge).
    g.setGradient ({ shown.x, shown.y }, colour.withAlpha (0.9f * alpha), { shown.getRight(), shown.getBottom() },
                   colours::accent.withAlpha (0.35f * alpha));
    g.drawRoundedRect (shown.expanded (1.25f * scale), (28.0f + 1.25f) * scale, 2.5f * scale);
    g.clearGradient();

    // The drawing, in a soft halo.
    const Box iconBox { card.x + 36.0f, card.getCentreY() - 95.0f, 190.0f, 190.0f };
    const Box halo = map (iconBox);
    g.setRadialGradient ({ halo.getCentreX(), halo.getCentreY() }, colour.withAlpha (0.28f * alpha),
                         { halo.getRight(), halo.getCentreY() }, colour.withAlpha (0.0f));
    g.fillEllipse (halo);
    g.clearGradient();
    auto icon = iconPath (message.icon);
    icon.applyTransform (showoffdraw::fitInto (icon, iconBox.reduced (36.0f)));
    icon.applyTransform (toCard);
    g.setColour (faded (colour));
    g.strokePath (icon, 5.0f * scale, true);

    // The words: the title (up to 2 lines, shrunk to fit), a short bar, the subtitle.
    const float tx = iconBox.getRight() + 20.0f, tw = card.getRight() - tx - 40.0f;
    const Box titleBox { tx, card.y + 30.0f, tw, 150.0f };
    g.setColour (colours::white.withAlpha (alpha));
    showoffdraw::drawFitted (g, message.title, titleBox, 64.0f, true, 2, kit::Align::bottomLeft, kit::Align::left, scale, centre);
    g.setColour (faded (colour));
    g.fillRoundedRect (map (Box { tx, titleBox.getBottom() + 12.0f, 64.0f, 5.0f }), 2.5f * scale);
    g.setColour (colours::text.withAlpha (0.85f * alpha));
    showoffdraw::drawFitted (g, message.subtitle, Box { tx, titleBox.getBottom() + 26.0f, tw, 56.0f }, 22.0f, false, 2,
                             kit::Align::topLeft, kit::Align::left, scale, centre);
}
} // namespace jung::window
