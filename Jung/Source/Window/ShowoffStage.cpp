#include "ShowoffStage.h"
#include <eacp/SVG/SVGPathParser.h>
#include "ShowoffOverlay.h"
#include "../Text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace jung::window
{
namespace
{
using Path = kit::PathBuilder;
using Pt = kit::Point;
using Transform = eacp::GPUWidgets::AffineTransform;

// The figures are drawn in a 260 x 220 frame of their own, shown 1.36 times as large on the card.
constexpr float figureScale = 1.36f;
const Transform figure = Transform::scaling (figureScale, figureScale);

// The figures' own colours (flat, no shading); clothes take the theme's accent (drums) and bass colours.
const Color skinDrummer = colours::argb (0xfff1cfae), skinBassist = colours::argb (0xffd9a57f);
const Color hairDrummer = colours::argb (0xff3a2a20), hairBassist = colours::argb (0xff1f1a17);
const Color trousers = colours::argb (0xff4a4540), shoes = colours::argb (0xff2a2826), stick = colours::argb (0xffe8d6a8);
const Color brass = colours::argb (0xffd8b85a), brassDark = colours::argb (0xffc7a748), shell = colours::argb (0xff8a8680);
const Color head = colours::argb (0xffe9e4d8), stand = colours::argb (0xff9d968a);

Path ellipse (float cx, float cy, float rx, float ry) { Path p; p.addEllipse (Box { cx - rx, cy - ry, rx * 2, ry * 2 }); return p; }
Path rect (float x, float y, float w, float h, float r = 0)
{
    Path p;
    if (r > 0.0f) p.addRoundedRect (Box { x, y, w, h }, r);
    else p.addRect (Box { x, y, w, h });
    return p;
}
Path line (Pt a, Pt b) { Path p; p.moveTo (a); p.lineTo (b); return p; }
Pt lerp (Pt a, Pt b, float t) { return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t }; }

// An outline written as SVG path data, read by eacp's SVG path parser (1.1.2; was Jung's own). `flatness` is how far a
// curve's segments may stray from it, in the outline's own units (finer for outlines drawn much smaller).
Path outline (const char* d, float flatness = 0.05f)
{
    Path p;
    p.setFlatness (flatness);
    eacp::SVG::parseSVGPathInto (d, p);
    return p;
}

// The Jazz Bass, traced from a photo of one (body and headstock outline), in the photo's pixel frame, then strapped
// onto the bassist by jazzBassTransform().
Transform jazzBassTransform()
{
    return Transform::translation (-630.0f, -1490.0f).then (Transform::scaling (0.105f, 0.105f))
        .then (Transform::rotation (66.0f * 3.14159265358979f / 180.0f)).then (Transform::translation (98.0f, 130.0f));
}

const char* const jbHead = "M603 292 L598 45 C598 28 615 22 640 24 C680 26 708 38 706 62 C704 82 690 92 692 110 L700 215 C703 250 683 280 664 292 Z";
const char* const jbBody = "M602 1100 C575 1078 545 1060 520 1038 C500 1022 470 1022 445 1032 C418 1045 410 1075 412 1110 C414 1170 430 1230 455 1285 "
                           "C472 1320 445 1400 410 1460 C385 1505 380 1580 400 1640 C430 1730 520 1780 620 1776 C720 1772 820 1740 880 1690 "
                           "C920 1650 935 1590 920 1530 C900 1450 840 1380 838 1300 C836 1240 870 1200 872 1150 C874 1110 850 1090 830 1092 "
                           "C800 1095 790 1120 770 1140 C735 1170 700 1160 680 1150 Z";
const char* const jbGuard = "M602 1092 C575 1105 545 1125 524 1142 C545 1220 556 1320 548 1410 C600 1460 690 1480 735 1470 C770 1440 810 1400 840 1370 "
                            "C848 1300 852 1200 846 1130 C835 1105 810 1105 795 1112 C760 1140 720 1170 680 1160 Z";
const char* const jbPlate = "M725 1472 L842 1372 C872 1430 902 1560 906 1622 C890 1650 865 1652 850 1640 Z";
const char* const jbNeck = "M603 292 L664 292 L682 1150 L600 1150 Z";

const char* const roleNames[] { "kick", "snare", "hi-hat", "open hat", "ghost", "tom", "ride", "perc" };

// The drummer's arm poses (figure units, 260 x 220): shoulder, elbow, hand, stick tip.
struct Arm { Pt shoulder, elbow, hand, tip; };
const Arm leftReady  { { 103, 78 }, { 92, 100 }, { 100, 112 }, { 84, 100 } };    // viewer's left: ride / floor tom
const Arm leftRide   { { 103, 78 }, { 90, 92 },  { 76, 96 },   { 52, 88 } };
const Arm leftTom    { { 103, 78 }, { 90, 102 }, { 80, 122 },  { 70, 146 } };
const Arm leftHat    { { 103, 78 }, { 124, 94 }, { 154, 98 },  { 180, 94 } };   // 0.65.1: crossed over to the hi-hat
const Arm rightReady { { 157, 78 }, { 166, 100 }, { 160, 112 }, { 176, 100 } };  // viewer's right: snare
const Arm rightSnare { { 157, 78 }, { 168, 96 },  { 170, 108 }, { 178, 126 } };

Arm blend (const Arm& a, const Arm& b, float t)
{
    return { a.shoulder, lerp (a.elbow, b.elbow, t), lerp (a.hand, b.hand, t), lerp (a.tip, b.tip, t) };
}

// A player standing idle: the colour without its hue, at half its brightness.
Color idle (Color c)
{
    const float grey = std::max ({ c.r, c.g, c.b }) * 0.5f;
    return Color (grey, grey, grey, c.a);
}
} // namespace

ShowoffStage::ShowoffStage()
    : drummer ([this] (Painter& g) { drawDrummer (g); }),
      bassist ([this] (Painter& g) { drawBassist (g); }),
      strip ([this] (Painter& g) { drawStrip (g); })
{
    // The card covers the panels: no hidden clicks through it (the parts pass their clicks to the stage).
    setInterceptsMouseClicks (true);
    setVisible (false);
    hitAt.fill (-1.0e9);
    hitStrength.fill (1.0f);
    buildShapes();
    addAndMakeVisible (drummer);
    addAndMakeVisible (bassist);
    addAndMakeVisible (strip);
}

void ShowoffStage::buildShapes()
{
    auto add = [] (std::vector<Shape>& v, Path p, Color c, float stroke = 0.0f)
    {
        p.applyTransform (figure);
        v.push_back ({ std::move (p), c, stroke * figureScale });
    };
    auto& d = drummerShapes;
    add (d, line ({ 14, 212 }, { 250, 212 }), colours::panelEdge, 2.0f);
    add (d, line ({ 48, 97 }, { 48, 212 }), stand, 3.0f);
    add (d, ellipse (48, 92, 27, 5), brass);                       // ride
    add (d, rect (51, 150, 38, 28), shell);                        // floor tom
    add (d, ellipse (70, 178, 19, 5), shell);
    add (d, ellipse (70, 150, 19, 5), head);
    add (d, line ({ 196, 106 }, { 196, 212 }), stand, 3.0f);      // hi-hat (0.65.1: closer in, the cymbal hand crosses to it)
    add (d, ellipse (196, 102, 18, 4), brassDark);
    add (d, ellipse (196, 96, 18, 4), brass);
    add (d, line ({ 176, 142 }, { 176, 212 }), stand, 3.0f);      // snare
    add (d, rect (155, 128, 42, 11), shell);
    add (d, ellipse (176, 139, 21, 6), shell);
    add (d, ellipse (176, 128, 21, 6), head);
    add (d, outline ("M118 114 L104 140 L102 204 L116 204 L118 146 L130 126 L142 146 L144 204 L158 204 L156 140 L142 114 Z"), trousers);
    add (d, ellipse (108, 206, 10, 4), shoes);
    add (d, ellipse (152, 206, 10, 4), shoes);
    add (d, outline ("M112 56 L148 56 L162 74 L151 81 L146 72 L146 118 L114 118 L114 72 L109 81 L98 74 Z"), colours::accent);
    add (d, rect (125, 46, 10, 10), skinDrummer);
    add (d, ellipse (130, 36, 14, 14), skinDrummer);
    add (d, outline ("M116 36 Q117 20 130 21 Q144 21 144 36 Q138 28 130 29 Q122 28 116 36 Z"), hairDrummer);

    auto& b = bassistShapes;
    add (b, line ({ 14, 212 }, { 250, 212 }), colours::panelEdge, 2.0f);
    add (b, outline ("M100 128 L92 206 L105 206 L112 152 L119 206 L132 206 L124 128 Z"), trousers);
    add (b, ellipse (98, 208, 9, 4), shoes);
    add (b, ellipse (126, 208, 9, 4), shoes);
    add (b, outline ("M98 62 L126 62 L138 80 L129 85 L124 76 L124 130 L100 130 L100 76 L95 85 L86 80 Z"), colours::bass);
    add (b, rect (107, 52, 10, 10), skinBassist);
    add (b, ellipse (112, 42, 14, 14), skinBassist);
    add (b, outline ("M98 42 Q98 26 112 26 Q126 26 126 40 L126 34 Q120 31 112 32 Q104 32 98 42 Z"), hairBassist);
    const auto jb = jazzBassTransform();
    // The photo's outlines end up about 1/7 of their size: their curves are flattened coarser to match.
    const float photoFlatness = 0.05f / (0.105f * figureScale);
    auto bassPart = [&] (Path p, Color c, float stroke = 0.0f) { p.applyTransform (jb); add (b, std::move (p), c, stroke); };
    const Color chrome = colours::argb (0xffc9cfd6);
    for (float y : { 72.0f, 137.0f, 202.0f, 264.0f })   // tuners: keys out on the tuner side
    {
        bassPart (line ({ 558, y }, { 628, y }), chrome, 0.9f);
        bassPart (ellipse (548, y, 16, 12), chrome);
    }
    bassPart (outline (jbHead, photoFlatness), colours::argb (0xffe2c28c));
    bassPart (outline (jbBody, photoFlatness), colours::argb (0xffece6c8));
    bassPart (outline (jbGuard, photoFlatness), colours::argb (0xff7a2418));
    bassPart (outline (jbPlate, photoFlatness), colours::argb (0xff22262b));
    for (auto [x, y] : { std::pair { 800.0f, 1440.0f }, { 812.0f, 1500.0f }, { 838.0f, 1560.0f } })
        bassPart (ellipse (x, y, 15, 15), chrome);
    bassPart (outline (jbNeck, photoFlatness), colours::argb (0xff4b2b20));
    for (auto [x, y] : { std::pair { 636.0f, 500.0f }, { 638.0f, 600.0f }, { 639.0f, 700.0f }, { 640.0f, 790.0f }, { 620.0f, 930.0f },
                         { 662.0f, 930.0f }, { 642.0f, 1020.0f } })
        bassPart (ellipse (x, y, 6, 6), colours::argb (0xffe8e2d0));
    bassPart (rect (566, 1418, 126, 24, 8), colours::argb (0xff1a1c20));
    bassPart (rect (562, 1536, 134, 24, 8), colours::argb (0xff1a1c20));
    bassPart (rect (566, 1632, 124, 66, 4), chrome);
    for (auto [x0, x1] : { std::pair { 612.0f, 628.0f }, { 627.0f, 630.0f }, { 642.0f, 632.0f }, { 657.0f, 634.0f } })
        bassPart (line ({ x0, 1680 }, { x1, 290 }), colours::argb (0xfff2f2f2), 0.35f);
}

Box ShowoffStage::cardBounds() const
{
    // Centred on whole units, as the layout is.
    const float cx = std::floor (std::round (getWidth()) / 2.0f), cy = std::floor (std::round (getHeight()) / 2.0f);
    return { cx - (float) (cardW / 2), cy - (float) (cardH / 2), (float) cardW, (float) cardH };
}

Box ShowoffStage::headerArea() const { return cardBounds().reduced (28.0f, 0.0f).withTrimmedTop (14.0f).withHeight (40.0f); }
Box ShowoffStage::drummerArea() const
{
    const auto c = cardBounds();
    return { c.x + 60.0f, c.y + 58.0f, 354.0f, 322.0f };   // 260 x 220 at 1.36, plus a label line
}
Box ShowoffStage::bassistArea() const
{
    const auto c = cardBounds();
    return { c.getRight() - 60.0f - 354.0f, c.y + 58.0f, 354.0f, 322.0f };
}
Box ShowoffStage::stripArea() const
{
    const auto c = cardBounds();
    return { c.x + 22.0f, c.getBottom() - 22.0f - 52.0f, c.w - 44.0f, 52.0f };
}

void ShowoffStage::resized()
{
    drummer.setBounds (drummerArea());
    bassist.setBounds (bassistArea());
    strip.setBounds (stripArea());
}

void ShowoffStage::repaintAll()
{
    repaint();
    drummer.repaint();
    bassist.repaint();
    strip.repaint();
}

std::string ShowoffStage::bassText() const { return bassLabel; }

float ShowoffStage::snareStroke() const
{
    return last.drums ? std::max (envelope (hitAt[1]) * hitStrength[1], envelope (hitAt[4]) * hitStrength[4]) : 0.0f;
}

float ShowoffStage::envelope (double at) const
{
    return (float) std::clamp (1.0 - (now - at) / hitMs, 0.0, 1.0);
}

float ShowoffStage::messageAlpha() const
{
    if (messageAt < 0.0)
        return 0.0f;
    const double t = now - messageAt;
    if (t < 0.0 || t > ShowoffOverlay::durationMs)
        return 0.0f;
    return (float) std::min ({ 1.0, t / 120.0, (ShowoffOverlay::durationMs - t) / fadeMs });
}

Color ShowoffStage::faded (Color c) const { return kit::withMultipliedAlpha (c, alpha); }

void ShowoffStage::update (const Input& in, double nowMs)
{
    const double before = now;
    now = nowMs;
    if (! started)
    {
        last = in;            // counters already counted before Showoff 2 began are not hits
        started = true;
    }
    const bool active = in.drums || in.bass;

    // Show: fade in when something starts; hold 2 s after everything stops, then fade out.
    const float wasAlpha = alpha;
    if (active)
    {
        if (activeSince < 0.0 || ! isVisible())
            activeSince = now;
        lastActive = now;
        alpha = (float) std::clamp ((now - activeSince) / fadeInMs, 0.05, 1.0);   // shown from the first look
    }
    else if (lastActive >= 0.0)
    {
        activeSince = -1.0;
        const double t = now - lastActive - holdMs;
        alpha = t <= 0.0 ? (isVisible() ? 1.0f : 0.0f) : (float) std::clamp (1.0 - t / fadeMs, 0.0, 1.0);
    }
    else
        alpha = 0.0f;
    if (alpha > 0.0f && ! isVisible())
        setVisible (true);
    if (alpha <= 0.0f && isVisible())
    {
        setVisible (false);
        lastActive = -1.0;
    }

    // Hits since the last look.
    bool drumMoved = false, bassMoved = false;
    std::vector<std::string> hitNames;
    for (int v = 0; v < jung::numVoices; ++v)
        if (in.voiceHits[(size_t) v] != last.voiceHits[(size_t) v])
        {
            hitAt[(size_t) v] = now;
            // 0.65.2: a ghost (the ghost voice, or any hit below half velocity) is a small tap; the backbeat a full stroke.
            const float vel = in.voiceVelocity[(size_t) v] > 0.0f ? in.voiceVelocity[(size_t) v] : 1.0f;
            hitStrength[(size_t) v] = v == 4 || vel < 0.5f ? 0.3f : 1.0f;
            if (std::find (hitNames.begin(), hitNames.end(), roleNames[v]) == hitNames.end())
                hitNames.emplace_back (roleNames[v]);
            drumMoved = true;
        }
    if (in.bassHits != last.bassHits)
    {
        bassHitAt = now;
        bassMoved = true;
    }
    // The cymbal arm goes to whichever it played last: the ride, the floor tom (toms, perc) or the hi-hat (closed, open).
    const double ride = hitAt[6], tom = std::max (hitAt[5], hitAt[7]), hat = std::max (hitAt[2], hitAt[3]);
    leftTarget = hat >= ride && hat >= tom ? 2 : tom > ride ? 1 : 0;
    if (in.drums && ! hitNames.empty())
    {
        drumLabel = "drums: ";
        for (size_t i = 0; i < hitNames.size(); ++i)
            drumLabel += (i > 0 ? " + " : "") + hitNames[i];
    }
    else if (! in.drums)
        drumLabel = "drums: waiting for a pattern key";
    if (in.bass && in.bassNote >= 0)
        bassLabel = "bass: " + text::noteName (in.bassNote, 4) + (in.bassKey.empty() ? std::string() : " \xc2\xb7 " + in.bassKey);
    else if (! in.bass)
        bassLabel = "bass: waiting for a bass key";
    // The fretting hand follows the pitch: low notes toward the nut.
    if (in.bassNote >= 0)
    {
        const float target = std::clamp (0.9f - (float) (in.bassNote - 28) / 27.0f * 0.75f, 0.15f, 0.9f);
        if (std::abs (target - fret) > 0.002f)
        {
            fret += (target - fret) * 0.5f;
            bassMoved = true;
        }
    }

    // Repaint only what changed.
    if (isVisible())
    {
        const bool stateChanged = in.drums != last.drums || in.bass != last.bass || in.title != last.title || in.info != last.info;
        if (std::abs (alpha - wasAlpha) > 0.001f || stateChanged)
            repaintAll();
        else
        {
            const double prev = now - before;
            auto stillMoving = [&] (double at) { return now - at < hitMs + prev + 1.0; };
            bool drumAnim = drumMoved;
            for (double at : hitAt)
                drumAnim = drumAnim || stillMoving (at);
            if (drumAnim)
                drummer.repaint();
            if (bassMoved || stillMoving (bassHitAt))
                bassist.repaint();
            if (messageAt >= 0.0 && now - messageAt < ShowoffOverlay::durationMs + prev + 1.0)
                strip.repaint();
        }
    }
    last = in;
}

void ShowoffStage::showMessage (const showoff::Message& m, double nowMs)
{
    message = m;
    messageAt = nowMs;
    if (isVisible())
        strip.repaint();
}

void ShowoffStage::hideNow()
{
    alpha = 0.0f;
    activeSince = lastActive = -1.0;
    started = false;
    setVisible (false);
}

void ShowoffStage::drawShapes (Painter& g, const std::vector<Shape>& shapes, bool active) const
{
    for (const auto& s : shapes)
    {
        g.setColour (faded (active ? s.colour : idle (s.colour)));
        if (s.stroke > 0.0f)
            g.strokePath (s.path, s.stroke, true);
        else
            g.fillPath (s.path);
    }
}

void ShowoffStage::drawLabel (Painter& g, const Box& area, const std::string& text, bool on, Color c) const
{
    g.setColour (faded (on ? c : colours::dimText));
    showoffdraw::drawFitted (g, text, Box { area.x, area.getBottom() - 24.0f, area.w, 24.0f }, 17.0f, false, 1,
                             kit::Align::left, kit::Align::centred);
}

// The players draw in their own part (origin = the part's top-left), in figure units shown at figureScale.
void ShowoffStage::drawDrummer (Painter& g) const
{
    if (alpha <= 0.0f)
        return;
    const bool active = last.drums;
    drawShapes (g, drummerShapes, active);
    auto col = [&] (Color c) { return faded (active ? c : idle (c)); };
    auto stroke = [&] (Path p, Color c, float w)
    {
        p.applyTransform (figure);
        g.setColour (col (c));
        g.strokePath (p, w * figureScale, true);
    };
    auto arm = [&] (const Arm& a)
    {
        Path p;
        p.moveTo (a.shoulder);
        p.lineTo (a.elbow);
        p.lineTo (a.hand);
        stroke (p, skinDrummer, 9.0f);
        stroke (line (a.hand, a.tip), stick, 4.0f);
    };
    const float snare = snareStroke();
    const float cymbal = active ? std::max ({ envelope (hitAt[2]), envelope (hitAt[3]), envelope (hitAt[6]), envelope (hitAt[5]),
                                              envelope (hitAt[7]) }) : 0.0f;
    const float kick = active ? envelope (hitAt[0]) : 0.0f;
    arm (blend (leftReady, leftTarget == 2 ? leftHat : leftTarget == 1 ? leftTom : leftRide, cymbal));
    arm (blend (rightReady, rightSnare, snare));

    // The kick drum: see-through, so the legs, the pedal and the beater show behind it.
    auto kickDrum = ellipse (130, 170, 40, 40);
    kickDrum.applyTransform (figure);
    g.setColour (col (colours::accent).withAlpha (0.16f * alpha));
    g.fillPath (kickDrum);
    g.setColour (col (stand));
    g.strokePath (kickDrum, 3.0f * figureScale, true);
    const Pt ball = lerp ({ 122, 186 }, { 130, 171 }, kick);
    stroke (line ({ 120, 206 }, ball), stand, 3.0f);
    {
        auto beater = ellipse (ball.x, ball.y, 5, 5);
        beater.applyTransform (figure);
        g.setColour (col (colours::text));
        g.fillPath (beater);
    }
    // Impact marks, while a hit is fresh.
    auto marks = [&] (std::initializer_list<std::pair<Pt, Pt>> ls)
    {
        Path p;
        for (auto [a, b] : ls) { p.moveTo (a); p.lineTo (b); }
        stroke (p, colours::text, 3.0f);
    };
    if (kick > 0.4f)
        marks ({ { { 130, 156 }, { 130, 148 } }, { { 144, 162 }, { 150, 157 } }, { { 116, 162 }, { 110, 157 } } });
    if (snare > 0.4f)
        marks ({ { { 188, 112 }, { 195, 105 } }, { { 192, 122 }, { 201, 120 } } });
    if (cymbal > 0.4f)
    {
        if (leftTarget == 2)
            marks ({ { { 214, 86 }, { 220, 80 } }, { { 218, 96 }, { 226, 94 } } });
        else if (leftTarget == 1)
            marks ({ { { 58, 136 }, { 52, 130 } }, { { 54, 146 }, { 46, 144 } } });
        else
            marks ({ { { 30, 80 }, { 24, 74 } }, { { 26, 92 }, { 18, 92 } } });
    }
    drawLabel (g, drummer.getLocalBox(), drumLabel, last.drums, colours::accent);
}

void ShowoffStage::drawBassist (Painter& g) const
{
    if (alpha <= 0.0f)
        return;
    const bool active = last.bass;
    drawShapes (g, bassistShapes, active);
    auto stroke = [&] (Path p, Color c, float w)
    {
        p.applyTransform (figure);
        g.setColour (faded (active ? c : idle (c)));
        g.strokePath (p, w * figureScale, true);
    };
    const float pluck = active ? envelope (bassHitAt) : 0.0f;
    Path pluckArm;
    pluckArm.moveTo ({ 95, 82 });
    pluckArm.lineTo (lerp ({ 84, 108 }, { 86, 113 }, pluck));
    pluckArm.lineTo (lerp ({ 98, 128 }, { 101, 136 }, pluck));
    stroke (pluckArm, skinBassist, 9.0f);
    // The fretting hand on the neck: from the body joint (photo y 1150) toward the nut (y 292).
    const Pt hand = jazzBassTransform().apply (Pt { 640.0f, 1150.0f - (active ? fret : 0.55f) * (1150.0f - 292.0f) });
    const Pt shoulder { 130, 82 };
    const Pt elbow { (shoulder.x + hand.x) * 0.5f, (shoulder.y + hand.y) * 0.5f + 12.0f };
    Path fretArm;
    fretArm.moveTo (shoulder);
    fretArm.lineTo (elbow);
    fretArm.lineTo (hand);
    stroke (fretArm, skinBassist, 9.0f);
    if (pluck > 0.3f)
    {
        Path p;
        p.moveTo ({ 76, 142 }); p.quadTo (82, 140, 86, 144);
        p.moveTo ({ 84, 152 }); p.quadTo (90, 150, 94, 154);
        stroke (p, colours::text, 3.0f);
    }
    drawLabel (g, bassist.getLocalBox(), bassLabel, last.bass, colours::bass);
}

void ShowoffStage::drawStrip (Painter& g) const
{
    if (alpha <= 0.0f)
        return;
    const Box r = strip.getLocalBox();
    g.setColour (faded (colours::control.withAlpha (0.8f)));
    g.fillRoundedRect (r, 10.0f);
    g.setColour (faded (colours::panelEdge));
    g.drawRoundedRect (r, 10.0f, 1.0f);
    const float a = messageAlpha() * alpha;
    if (a <= 0.0f)
        return;
    auto icon = ShowoffOverlay::iconPath (message.icon);
    const Box box { r.x + 34.0f - 18.0f, r.getCentreY() - 18.0f, 36.0f, 36.0f };
    icon.applyTransform (showoffdraw::fitInto (icon, box));
    g.setColour (kit::withMultipliedAlpha (ShowoffOverlay::iconColourFor (message.icon), a));
    g.strokePath (icon, 2.6f, true);
    Box text = r.withTrimmedLeft (66.0f).withTrimmedRight (16.0f);
    const float tw = std::min (text.w * 0.6f, kit::textWidth (message.title, showoffdraw::helvetica (24.0f, true)) + 4.0f);
    g.setColour (kit::withMultipliedAlpha (colours::text, a));
    showoffdraw::drawFitted (g, message.title, text.removeFromLeft (tw), 24.0f, true, 1, kit::Align::left);
    g.setColour (kit::withMultipliedAlpha (colours::dimText, a));
    showoffdraw::drawFitted (g, message.subtitle, text.withTrimmedLeft (16.0f), 16.0f, false, 1, kit::Align::left);
}

void ShowoffStage::paint (Painter& g)
{
    if (alpha <= 0.0f)
        return;
    g.fillAll (colours::black.withAlpha (0.5f * alpha));
    const Box card = cardBounds();
    showoffdraw::dropShadow (g, card, 18.0f, 14.0f, 40.0f, colours::black.withAlpha (0.7f * alpha));
    g.setGradient ({ card.x, card.y }, faded (colours::argb (0xff292723)), { card.x, card.getBottom() }, faded (colours::argb (0xff141311)));
    g.fillRoundedRect (card, 18.0f);
    g.clearGradient();
    g.setColour (faded (colours::panelEdge));
    g.drawRoundedRect (card.expanded (0.5f), 18.5f, 1.0f);   // (centred on the card's edge)

    const Box header = headerArea();
    g.setColour (faded (colours::text));
    showoffdraw::drawFitted (g, last.title, header.withTrimmedRight (300.0f), 30.0f, true, 1, kit::Align::left);
    g.setColour (faded (colours::dimText));
    showoffdraw::drawFitted (g, last.info, header.withLeft (header.getRight() - 300.0f), 17.0f, false, 1, kit::Align::left,
                             kit::Align::right);
}
} // namespace jung::window
