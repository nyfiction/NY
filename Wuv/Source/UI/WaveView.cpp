#include "WaveView.h"
#include "Theme.h"
#include "Dialogs.h"
#include "Core/Platform.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace wuv
{
namespace
{
using Cursor = eacp::Graphics::MouseCursor;

// A rectangle with its right-hand corners rounded (a marker's flag)
ui::PathBuilder rightRoundedRect (const ui::Box& r, float radius)
{
    const float c = std::min (radius, std::min (r.w, r.h) * 0.5f);
    ui::PathBuilder p;
    p.moveTo ({ r.x, r.y });
    p.lineTo ({ r.getRight() - c, r.y });
    p.quadTo (r.getRight(), r.y, r.getRight(), r.y + c);
    p.lineTo ({ r.getRight(), r.getBottom() - c });
    p.quadTo (r.getRight(), r.getBottom(), r.getRight() - c, r.getBottom());
    p.lineTo ({ r.x, r.getBottom() });
    p.close();
    return p;
}

// A vertical dashed line, 1 point wide (4 on, 3 off)
void dashedVerticalLine (ui::Painter& g, float x, float top, float bottom)
{
    for (float y = top; y < bottom; y += 7.0f)
        g.fillRect (x - 0.5f, y, 1.0f, std::min (4.0f, bottom - y));
}

// Is macOS's "natural" scrolling on (the wheel's figures arrive inverted from the device)? Unset = on.
bool naturalScrolling() { return platform::naturalScrolling(); }

// The wheel's movement in the units the scroll and zoom speeds below were tuned for: 1/512 per point on a trackpad,
// 10/256 per line on a notched wheel
float wheelUnits (float v, bool precise) { return v * (precise ? 0.5f / 256.0f : 10.0f / 256.0f); }

// Is the object behind a Watch handle still there?
bool stillThere (const std::weak_ptr<bool>& h)
{
    const auto p = h.lock();
    return p != nullptr && *p;
}
}

WaveView::WaveView (DocView& o) : owner (o)
{
    // the waveform (no accessibility title: the kit has none)
    setMouseCursor (Cursor::IBeam);
    startTimerHz (30);
}

double WaveView::xToSample (float x) const
{
    return owner.viewStart() + (double) (x - (float) scaleWidth) * owner.samplesPerPixel();
}

float WaveView::sampleToX (double s) const
{
    return (float) scaleWidth + (float) ((s - owner.viewStart()) / owner.samplesPerPixel());
}

int WaveView::maskAt (float y) const
{
    if (owner.document().numChannels() != 2) return -1;
    const auto lanes = laneArea();
    const float laneH = lanes.getHeight() / 2.0f;
    const float rel = y - lanes.getY();
    if (rel < laneH * 0.25f) return 1;            // top of the left lane: left only
    if (rel > laneH * 2.0f - laneH * 0.25f) return 2;   // bottom of the right lane: right only
    return -1;
}

void WaveView::paint (ui::Painter& g)
{
    ++paintCount;
    g.fillAll (colours::lane);
    auto& doc = owner.document();
    paintRuler (g, getLocalBox().removeFromTop ((float) rulerHeight));

    const auto lanes = laneArea();
    const int channels = std::max (1, doc.numChannels());
    const auto& sel = doc.selection;
    const int lanesY = (int) lanes.getY(), lanesH = (int) lanes.getHeight();   // lanes start on whole pixels
    for (int c = 0; c < channels; ++c)
    {
        const int y0 = lanesY + lanesH * c / channels;
        const int y1 = lanesY + lanesH * (c + 1) / channels;
        auto lane = ui::Box (lanes.getX(), (float) y0, lanes.getWidth(), (float) (y1 - y0));
        std::vector<std::pair<float, float>> spans;   // every selected range in this channel, on screen
        for (const auto& r : doc.selectedRanges())
            if (r.channelMask == -1 || ((r.channelMask >> c) & 1))
            {
                const float a = std::max (lanes.getX(), sampleToX ((double) r.start)), b = std::min (lanes.getRight(), sampleToX ((double) r.end));
                if (b > a) spans.emplace_back (a, b);
            }
        const auto mode = owner.app().view;
        auto waveRect = lane, specRect = ui::Box();
        if (mode == ViewMode::spectrogram) { specRect = lane; waveRect = {}; }
        else if (mode == ViewMode::split) specRect = waveRect.removeFromBottom ((float) ((y1 - y0) / 2));
        if ((int) waveRects.size() != channels) waveRects.assign ((size_t) channels, {});
        waveRects[(size_t) c] = waveRect;
        if (! waveRect.isEmpty())
        {
            // 1.1.0 (the owner's new look): each channel's waveform on its own old-TV glass screen
            ui::paintScreen (g, waveRect, colours::screenGlow, colours::screenEdge, 0.0f);
            paintLane (g, c, waveRect, spans);
        }
        if (! specRect.isEmpty())
        {
            if ((int) spectrograms.size() < channels) spectrograms.resize ((size_t) channels);
            spectrograms[(size_t) c].paint (g, specRect, doc, c, owner.viewStart(), owner.samplesPerPixel(), owner.app().spectrogram);
            for (const auto& [sx0, sx1] : spans)
            {
                {
                    g.setColour (colours::accentLight.withAlpha (0.16f));
                    g.fillRect (sx0, specRect.getY(), sx1 - sx0, specRect.getHeight());
                    g.setColour (colours::accentLight.withAlpha (0.6f));
                    g.fillRect (sx0, specRect.getY(), 1.0f, specRect.getHeight());
                    g.fillRect (sx1 - 1.0f, specRect.getY(), 1.0f, specRect.getHeight());
                }
            }
            if (! waveRect.isEmpty())
            {
                g.setColour (colours::line);
                g.drawHorizontalLine (specRect.getY(), lanes.getX(), lanes.getRight());
            }
        }

        // the scales: dB for the waveform, Hz for the spectrogram
        g.setColour (ui::argb (0xff16181c));
        g.fillRect (ui::Box (0.0f, (float) y0, (float) scaleWidth, (float) (y1 - y0)));
        g.setColour (colours::line);
        g.drawHorizontalLine ((float) (y1 - 1), 0.0f, getWidth());
        if (! waveRect.isEmpty())
        {
            g.setFont (monoFont (10.0f));
            g.setColour (ui::argb (0xff8d949e));
            const float wy0 = waveRect.getY(), wy1 = waveRect.getBottom();
            const float h = wy1 - wy0, mid = wy0 + h * 0.5f;
            struct Tick { float level; const char* text; };
            for (const auto& t : { Tick { 1.0f, "0" }, Tick { 0.5f, "-6" }, Tick { 0.0f, "-inf" }, Tick { -0.5f, "-6" }, Tick { -1.0f, "0" } })
            {
                const float y = std::clamp (mid - t.level * (h * 0.5f - 4.0f), wy0 + 6.0f, std::max (wy0 + 6.0f, wy1 - 6.0f));
                if (h < 90.0f && std::abs (t.level) == 0.5f) continue;
                if (h < 50.0f && std::abs (t.level) == 1.0f) continue;
                g.drawText (t.text, ui::Box (0.0f, y - 6.0f, (float) scaleWidth - 6.0f, 12.0f), ui::Align::right);
            }
        }
        if (! specRect.isEmpty())
            SpectrogramPainter::paintScale (g, ui::Box (0.0f, specRect.getY(), (float) scaleWidth, specRect.getHeight()),
                                            doc.sampleRate(), owner.app().spectrogram);
        g.setFont (uiFont (11.0f, true));
        g.setColour (colours::accentLight);
        const std::string name = channels == 2 ? (c == 0 ? "L" : "R") : channels == 1 ? "M" : std::to_string (c + 1);
        g.drawText (name, ui::Box (6.0f, (float) (y0 + 4), 20.0f, 14.0f), ui::Align::left);
    }
    g.setColour (colours::line);
    g.drawVerticalLine ((float) (scaleWidth - 1), (float) rulerHeight, getHeight());

    paintMarkers (g);
    if (drag == Drag::pencil && ! pencil.empty() && pencilChannel >= 0 && pencilChannel < (int) waveRects.size())
    {
        const auto r = waveRects[(size_t) pencilChannel];
        const float mid = r.getCentreY(), half = r.getHeight() * 0.5f - 4.0f;
        ui::PathBuilder p;
        bool first = true;
        for (const auto& [i, v] : pencil)
        {
            const float x = sampleToX ((double) i), y = mid - std::clamp (v, -1.0f, 1.0f) * half;
            if (first) { p.moveTo ({ x, y }); first = false; } else p.lineTo ({ x, y });
        }
        g.setColour (colours::amber);
        g.strokePath (p, 2.0f);
    }

    // cursor and playhead
    g.save();
    g.clipTo (lanes.withTop (0));
    if (! sel.hasRange())
    {
        const float cx = sampleToX ((double) sel.start);
        g.setColour (colours::textSoft.withAlpha (0.8f));
        g.fillRect (cx, lanes.getY(), 1.0f, lanes.getHeight());
    }
    if (owner.isPlayingThis())
    {
        const float px = sampleToX ((double) owner.playhead());
        g.setColour (colours::amber);
        g.fillRect (px - 1.0f, 0.0f, 2.0f, getHeight());
    }
    g.restore();
}

void WaveView::paintRuler (ui::Painter& g, ui::Box r)
{
    auto& doc = owner.document();
    g.setColour (ui::argb (0xff16181c));
    g.fillRect (r);
    g.setColour (colours::line);
    g.drawHorizontalLine (r.getBottom() - 1.0f, 0.0f, getWidth());
    const double rate = std::max (1.0, doc.sampleRate());
    const double spp = owner.samplesPerPixel();
    const bool samples = owner.app().unit == TimeUnit::samples;
    // a step that leaves about 90 px between labels
    double step = 1.0;   // in seconds (or samples)
    const double minUnits = 90.0 * spp / (samples ? 1.0 : rate);
    if (samples)
    {
        step = 1.0;
        for (double base = 1.0;; base *= 10.0)
        {
            bool found = false;
            for (double m : { 1.0, 2.0, 5.0 })
                if (base * m >= minUnits) { step = base * m; found = true; break; }
            if (found) break;
        }
    }
    else
    {
        static const double steps[] = { 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 15, 30, 60,
                                        120, 300, 600, 900, 1800, 3600, 7200 };
        step = steps[std::size (steps) - 1];
        for (double s : steps) if (s >= minUnits) { step = s; break; }
    }
    const double unitsPerSample = samples ? 1.0 : 1.0 / rate;
    const double first = std::floor (owner.viewStart() * unitsPerSample / step) * step;
    const double last = (owner.viewStart() + spp * owner.waveWidth()) * unitsPerSample;
    g.setFont (monoFont (10.5f));
    g.save();
    g.clipTo (r.withTrimmedLeft ((float) scaleWidth));
    gridXs.clear();
    for (double t = first; t <= last + step; t += step)
    {
        const float x = sampleToX (t / unitsPerSample);
        if (x >= (float) scaleWidth) gridXs.push_back (x);
        g.setColour (ui::argb (0xff3a3f48));
        g.fillRect (x, r.getY(), 1.0f, r.getHeight());
        for (int k = 1; k < 5; ++k)   // minor ticks
        {
            const float mx = sampleToX ((t + step * k / 5.0) / unitsPerSample);
            g.fillRect (mx, r.getBottom() - 5.0f, 1.0f, 4.0f);
        }
        const std::string label = samples ? std::to_string ((long long) std::llround (t)) : formatRulerTime (t, step);
        const float labelW = ui::textWidth (label, monoFont (10.5f));
        if (x + 4.0f < (float) scaleWidth || x + 4.0f + labelW > r.getRight()) continue;   // no half labels at the edges
        g.setColour (colours::muted);
        g.drawText (label, ui::Box (x + 4.0f, r.getY(), 90.0f, r.getHeight() - 4.0f), ui::Align::left);
    }
    g.restore();
}

void WaveView::paintLane (ui::Painter& g, int c, ui::Box lane, const std::vector<std::pair<float, float>>& spans)
{
    auto& doc = owner.document();
    const auto& audio = doc.audio();
    const float h = lane.getHeight();
    const float mid = lane.getY() + h * 0.5f, half = h * 0.5f - 4.0f;
    // the selected ranges
    for (const auto& [sx0, sx1] : spans)
    {
        g.setColour (colours::accentLight.withAlpha (0.14f));
        g.fillRect (sx0, lane.getY(), sx1 - sx0, h);
        if (spans.size() > 1)   // several: their edges marked, so neighbouring ranges read apart
        {
            g.setColour (colours::accentLight.withAlpha (0.55f));
            g.fillRect (sx0, lane.getY(), 1.0f, h);
            g.fillRect (sx1 - 1.0f, lane.getY(), 1.0f, h);
        }
    }
    // grid (1.1.0: warm lines on the screen, and one down from each of the ruler's main marks)
    g.setColour (colours::screenGrid);
    for (float x : gridXs)
        if (x > lane.getX() && x < lane.getRight()) g.fillRect (x, lane.getY(), 1.0f, h);
    g.drawHorizontalLine ((float) (int) mid, lane.getX(), lane.getRight());
    for (float level : { 0.5f, -0.5f })
    {
        const float y = mid - level * half;
        for (float x = lane.getX(); x < lane.getRight(); x += 6.0f)
            g.fillRect (x, y, 3.0f, 1.0f);
    }
    const int64 n = doc.numSamples();
    if (n == 0 || c >= audio.numChannels()) return;
    const double spp = owner.samplesPerPixel();
    auto colourAt = [&] (float x)
    {
        for (const auto& [a, b] : spans) if (x >= a && x < b) return colours::accentLight;
        return colours::accent;
    };
    if (spp >= 1.0)
    {
        const int left = (int) lane.getX(), right = (int) lane.getRight();
        struct Column { float x, top, height; };
        std::vector<Column> columns;
        columns.reserve ((size_t) std::max (0, right - left));
        for (int x = left; x < right; ++x)   // one pixel column at a time
        {
            const double s0 = xToSample ((float) x), s1 = s0 + spp;
            if (s1 <= 0 || s0 >= (double) n) continue;
            const auto m = owner.peaks().get (audio, c, (int64) std::floor (s0), (int64) std::ceil (s1));
            const float top = mid - std::clamp (m.max, -1.0f, 1.0f) * half;
            const float bottom = mid - std::clamp (m.min, -1.0f, 1.0f) * half;
            columns.push_back ({ (float) x, top, std::max (1.0f, bottom - top) });
        }
        // 1.1.0: the glow - the same columns, wider and faint, under the waveform (the GPU draws them as one batch;
        // the drawing library has no blur, and this needs none)
        g.save();
        g.clipTo (lane);
        for (const auto& [spread, alpha] : { std::pair { 4.0f, 0.07f }, std::pair { 2.0f, 0.12f } })
        {
            g.setColour (colours::accent.withAlpha (alpha));
            for (const auto& col : columns)
                g.fillRect (col.x - spread * 0.5f, col.top - spread, 1.0f + spread, col.height + 2 * spread);
        }
        g.restore();
        for (const auto& col : columns)
        {
            g.setColour (colourAt (col.x));
            g.fillRect (col.x, col.top, 1.0f, col.height);
        }
    }
    else
    {
        // zoomed in past one sample per pixel: a line through the samples (dots when very close)
        const int64 first = std::max<int64> (0, (int64) std::floor (xToSample (lane.getX())) - 1);
        const int64 last = std::min<int64> (n - 1, (int64) std::ceil (xToSample (lane.getRight())) + 1);
        const float* p = audio.readChannel (c);
        ui::PathBuilder path;
        for (int64 i = first; i <= last; ++i)
        {
            const float x = sampleToX ((double) i), y = mid - std::clamp (p[i], -1.0f, 1.0f) * half;
            if (i == first) path.moveTo ({ x, y }); else path.lineTo ({ x, y });
        }
        g.save();
        g.clipTo (lane);
        g.setColour (colours::accent.withAlpha (0.18f));   // 1.1.0: the glow
        g.strokePath (path, 6.0f);
        g.setColour (colours::accent);
        g.strokePath (path, 1.5f);
        if (spp < 1.0 / 6.0)
            for (int64 i = first; i <= last; ++i)
            {
                const float x = sampleToX ((double) i), y = mid - std::clamp (p[i], -1.0f, 1.0f) * half;
                g.setColour (colourAt (x));
                g.fillEllipse ({ x - 2.5f, y - 2.5f, 5.0f, 5.0f });
            }
        g.restore();
    }
}

// ------------------------------------------------------------------------------------------------ markers
void WaveView::paintMarkers (ui::Painter& g)
{
    flags.clear();
    const auto& markers = owner.document().markers();
    if (markers.empty()) return;
    const auto lanes = laneArea();
    g.save();
    g.clipTo (getLocalBox().withTrimmedLeft ((float) scaleWidth));
    const auto flagFont = uiFont (10.5f, true);
    g.setFont (flagFont);
    int number = 0;
    for (const auto& m : markers)
    {
        ++number;
        const int64 pos = m.id == dragMarkerId && drag == Drag::marker ? dragMarkerPos : m.position;
        const float x = sampleToX ((double) pos);
        if (m.isRegion())
        {
            const float x2 = sampleToX ((double) (pos + m.length));
            if (x2 < (float) scaleWidth || x > getWidth()) continue;
            g.setColour (colours::marker.withAlpha (0.22f));
            g.fillRect (x, 0.0f, x2 - x, (float) rulerHeight - 1.0f);
            g.setColour (colours::marker.withAlpha (0.05f));
            g.fillRect (x, lanes.getY(), x2 - x, lanes.getHeight());
            g.setColour (colours::marker.withAlpha (0.7f));
            dashedVerticalLine (g, x2, 0.0f, getHeight());
        }
        else if (x < (float) scaleWidth - 120.0f || x > getWidth())
            continue;
        g.setColour (colours::marker.withAlpha (0.8f));
        dashedVerticalLine (g, x, 0.0f, getHeight());
        // the flag, as in the mockup: "1 · Intro"
        const auto label = std::to_string (number) + " \xc2\xb7 " + m.name;
        // as wide as its label, but stopping short of the next flag (the label is cut, with "...")
        float room = 220.0f;
        for (size_t k = (size_t) number; k < markers.size(); ++k)
        {
            const auto& next = markers[k];
            const float nx = sampleToX ((double) (next.id == dragMarkerId && drag == Drag::marker ? dragMarkerPos : next.position));
            if (nx > x) { room = std::min (room, nx - x - 2.0f); break; }
        }
        const float w = std::max (22.0f, std::min (room, ui::textWidth (label, flagFont) + 12.0f));
        const ui::Box flag (x, 1.0f, w, 15.0f);
        g.setColour (m.id == dragMarkerId && drag == Drag::marker ? colours::marker.brighter (0.3f) : colours::marker);
        g.fillPath (rightRoundedRect (flag, 3.0f));
        g.setColour (ui::argb (0xff14101c));
        g.drawText (label, flag.withTrimmedLeft (6.0f).withTrimmedRight (4.0f), ui::Align::left, true);
        flags.emplace_back (m.id, flag);
    }
    g.restore();
}

int WaveView::markerAt (ui::Point p) const
{
    for (auto it = flags.rbegin(); it != flags.rend(); ++it)   // the last drawn is on top
        if (it->second.expanded (2.0f).contains (p)) return it->first;
    return -1;
}

void WaveView::renameMarker (int id)
{
    auto& doc = owner.document();
    for (const auto& m : doc.markers())
        if (m.id == id)
        {
            dialogs::askText (m.isRegion() ? "Rename Region" : "Rename Marker", {}, "Name", m.name,
                              [alive = watch.handle(), this, id] (std::string name)
            {
                if (! stillThere (alive)) return;
                auto list = owner.document().markers();
                for (auto& x : list) if (x.id == id) x.name = name;
                owner.document().setMarkers ("Rename Marker", std::move (list));
            });
            return;
        }
}

void WaveView::markerMenu (int id, const ui::Mouse& e)
{
    auto& doc = owner.document();
    const Marker* found = nullptr;
    for (const auto& m : doc.markers()) if (m.id == id) found = &m;
    if (found == nullptr) return;
    const auto marker = *found;
    ui::PopupMenu menu;
    menu.addSectionHeader (marker.name);
    menu.addItem ("Rename...", ui::ifAlive (watch, [this, id] { renameMarker (id); }));
    if (marker.isRegion())
    {
        menu.addItem ("Select the Region", ui::ifAlive (watch, [this, marker] { owner.document().setSelection ({ marker.position, marker.end(), -1 }); }));
        menu.addItem ("Play the Region", ui::ifAlive (watch, [this, marker]
        {
            owner.document().setSelection ({ marker.position, marker.end(), -1 });
            owner.app().player.setDocument (&owner.document());
            owner.app().player.play (marker.position, marker.end(), false);
        }));
    }
    else if (doc.selection.hasRange())
        menu.addItem ("Make It a Region to the Selection's End", ui::ifAlive (watch, [this, id]
        {
            auto& d = owner.document();
            auto list = d.markers();
            for (auto& x : list)
                if (x.id == id && d.selection.end > x.position) x.length = d.selection.end - x.position;
            d.setMarkers ("Make Region", std::move (list));
        }));
    menu.addItem ("Play from Here", ui::ifAlive (watch, [this, marker]
    {
        owner.app().player.setDocument (&owner.document());
        owner.app().player.play (marker.position, -1, false);
    }));
    menu.addSeparator();
    menu.addItem ("Delete", ui::ifAlive (watch, [this, id]
    {
        auto list = owner.document().markers();
        list.erase (std::remove_if (list.begin(), list.end(), [id] (const Marker& x) { return x.id == id; }), list.end());
        owner.document().setMarkers ("Delete Marker", std::move (list));
    }));
    menu.showAtMouse (*this, e);
}

// ------------------------------------------------------------------------------------------------ mouse
void WaveView::mouseDown (const ui::Mouse& e)
{
    auto& doc = owner.document();
    const auto pos = std::clamp<int64> ((int64) std::llround (xToSample (e.position.x)), 0, doc.numSamples());
    lastDragX = e.position.x;
    if (const int id = e.position.y < rulerHeight ? markerAt (e.position) : -1; id >= 0)   // a marker's flag
    {
        if (e.mods.isPopupMenu()) { drag = Drag::none; markerMenu (id, e); return; }
        for (const auto& m : doc.markers())
            if (m.id == id)
            {
                drag = Drag::marker;
                dragMarkerId = id;
                dragMarkerPos = m.position;
                dragGrab = e.position.x - sampleToX ((double) m.position);
                markerMoved = false;
                doc.setSelection (m.isRegion() ? Selection { m.position, m.end(), -1 } : Selection { m.position, m.position, -1 });
            }
        return;
    }
    if (e.position.y < rulerHeight)
    {
        drag = Drag::ruler;
        doc.setSelection ({ pos, pos, -1 });
        if (owner.isPlayingThis()) owner.app().player.play (pos, -1, false);
        return;
    }
    if (e.position.x < scaleWidth) { drag = Drag::none; return; }
    if (e.mods.isAltDown() && pencilAllowed())
        for (size_t c = 0; c < waveRects.size(); ++c)
            if (waveRects[c].contains (e.position))
            {
                drag = Drag::pencil;
                pencilChannel = (int) c;
                pencil.clear();
                lastPencil = -1;
                pencilTo (e.position);
                return;
            }
    const auto& sel = doc.selection;
    if (sel.hasRange() && ! e.mods.isShiftDown())
    {
        if (std::abs (e.position.x - sampleToX ((double) sel.start)) <= 4.0f) { drag = Drag::startEdge; anchor = sel.end; dragMask = sel.channelMask; return; }
        if (std::abs (e.position.x - sampleToX ((double) sel.end)) <= 4.0f)   { drag = Drag::endEdge; anchor = sel.start; dragMask = sel.channelMask; return; }
    }
    drag = Drag::select;
    if (e.mods.isCommandDown() && ! e.mods.isShiftDown())
    {
        // several ranges: Cmd-click inside an extra range removes it (on release, if not dragged); else the current
        // selection joins the extra ranges and a new one starts here
        cmdClickRemoves = false;
        for (const auto& x : doc.extraRanges())
            if (pos >= x.start && pos < x.end) { cmdClickRemoves = true; cmdClickAt = pos; }
        if (! cmdClickRemoves && sel.hasRange())
        {
            auto extras = doc.extraRanges();
            extras.push_back (sel);
            doc.setExtraRanges (extras);
        }
        anchor = pos;
        dragMask = maskAt (e.position.y);
        doc.setSelection ({ pos, pos, dragMask });
        return;
    }
    cmdClickRemoves = false;
    if (! doc.extraRanges().empty() && ! e.mods.isShiftDown()) doc.setExtraRanges ({});   // a plain click starts over
    if (e.mods.isShiftDown())
    {
        anchor = (double) pos < (double) (sel.start + sel.end) / 2.0 && sel.hasRange() ? sel.end : sel.start;
        dragMask = sel.channelMask;
        selectTo (e.position.x);
        return;
    }
    anchor = pos;
    dragMask = maskAt (e.position.y);
    doc.setSelection ({ pos, pos, dragMask });
}

void WaveView::selectTo (float x)
{
    auto& doc = owner.document();
    const auto pos = std::clamp<int64> ((int64) std::llround (xToSample (x)), 0, doc.numSamples());
    doc.setSelection ({ std::min (anchor, pos), std::max (anchor, pos), dragMask });
}

void WaveView::pencilTo (ui::Point p)
{
    const auto& doc = owner.document();
    const auto r = waveRects[(size_t) pencilChannel];
    const float mid = r.getCentreY(), half = r.getHeight() * 0.5f - 4.0f;
    const auto index = std::clamp<int64> ((int64) std::llround (xToSample (p.x)), 0, std::max<int64> (0, doc.numSamples() - 1));
    const float value = std::clamp ((mid - p.y) / half, -1.0f, 1.0f);
    if (lastPencil >= 0 && lastPencil != index)   // fill the samples between, so a fast stroke leaves no gaps
    {
        const float from = pencil[lastPencil];
        const int64 step = index > lastPencil ? 1 : -1;
        for (int64 i = lastPencil + step; i != index; i += step)
            pencil[i] = from + (value - from) * (float) (i - lastPencil) / (float) (index - lastPencil);
    }
    pencil[index] = value;
    lastPencil = index;
    repaint();
}

void WaveView::mouseDrag (const ui::Mouse& e)
{
    lastDragX = e.position.x;
    if (drag == Drag::pencil) { pencilTo (e.position); return; }
    if (drag == Drag::marker)
    {
        auto& doc = owner.document();
        int64 len = 0;
        for (const auto& m : doc.markers()) if (m.id == dragMarkerId) len = m.length;
        dragMarkerPos = std::clamp<int64> ((int64) std::llround (xToSample (e.position.x - dragGrab)), 0, std::max<int64> (0, doc.numSamples() - len));
        if (e.distanceFromDragStart() > 2.0f) markerMoved = true;
        repaint();
        return;
    }
    if (drag == Drag::ruler)
    {
        const auto pos = std::clamp<int64> ((int64) std::llround (xToSample (e.position.x)), 0, owner.document().numSamples());
        owner.document().setSelection ({ pos, pos, -1 });
        return;
    }
    if (drag != Drag::none) selectTo (e.position.x);
}

void WaveView::mouseUp (const ui::Mouse& e)
{
    auto& doc = owner.document();
    if (drag == Drag::pencil)
    {
        drag = Drag::none;
        if (! pencil.empty())
        {
            const int64 first = pencil.begin()->first, last = pencil.rbegin()->first;
            Buffer segment = copyRange (doc.audio(), first, last - first + 1);
            for (const auto& [i, v] : pencil) segment.setSampleAt (pencilChannel, (int) (i - first), v);
            const auto keep = doc.selection;
            doc.replace ("Pencil", first, last - first + 1, std::move (segment), keep);
        }
        pencil.clear();
        repaint();
        return;
    }
    if (drag == Drag::marker)
    {
        drag = Drag::none;
        if (markerMoved)
        {
            auto list = doc.markers();
            bool region = false;
            for (auto& m : list)
                if (m.id == dragMarkerId) { m.position = dragMarkerPos; region = m.isRegion(); }
            doc.setMarkers (region ? "Move Region" : "Move Marker", std::move (list));
            for (const auto& m : doc.markers())
                if (m.id == dragMarkerId)
                    doc.setSelection (m.isRegion() ? Selection { m.position, m.end(), -1 } : Selection { m.position, m.position, -1 });
        }
        dragMarkerId = -1;
        repaint();
        return;
    }
    if (drag == Drag::ruler && owner.isPlayingThis())
        owner.app().player.play (doc.selection.start, -1, false);
    if ((drag == Drag::select || drag == Drag::startEdge || drag == Drag::endEdge) && doc.selection.hasRange() && owner.app().snapToZero)
    {
        auto s = doc.selection;
        const int mask = s.channelMask == -1 ? -1 : s.channelMask;
        const auto radius = (int64) std::clamp (owner.samplesPerPixel() * 3.0, 64.0, 4800.0);
        s.start = nearestZeroCrossing (doc.audio(), s.start, mask, radius);
        s.end = nearestZeroCrossing (doc.audio(), s.end, mask, radius);
        if (s.end > s.start) doc.setSelection (s);
    }
    if (cmdClickRemoves && ! e.mouseWasDragged())
    {
        auto extras = doc.extraRanges();
        extras.erase (std::remove_if (extras.begin(), extras.end(), [this] (const Selection& x) { return cmdClickAt >= x.start && cmdClickAt < x.end; }),
                      extras.end());
        doc.setExtraRanges (extras);
        // the last one left becomes the selection again
        if (! doc.selection.hasRange() && ! extras.empty()) { doc.setSelection (extras.back()); extras.pop_back(); doc.setExtraRanges (extras); }
        cmdClickRemoves = false;
    }
    if (drag == Drag::select && ! doc.selection.hasRange() && owner.isPlayingThis() && ! e.mouseWasDragged())
        owner.app().player.play (doc.selection.start, -1, false);
    drag = Drag::none;
}

void WaveView::mouseDoubleClick (const ui::Mouse& e)
{
    if (e.position.y < rulerHeight)
        if (const int id = markerAt (e.position); id >= 0) { renameMarker (id); return; }
    if (e.position.y < rulerHeight || e.position.x < scaleWidth) return;
    auto& doc = owner.document();
    doc.setExtraRanges ({});
    doc.setSelection ({ 0, doc.numSamples(), -1 });
}

void WaveView::mouseMove (const ui::Mouse& e)
{
    const auto& sel = owner.document().selection;
    const bool onEdge = sel.hasRange() && e.position.y >= rulerHeight
                        && (std::abs (e.position.x - sampleToX ((double) sel.start)) <= 4.0f
                            || std::abs (e.position.x - sampleToX ((double) sel.end)) <= 4.0f);
    // a flag: sideways arrows (it moves along the time line)
    if (e.position.y < rulerHeight && markerAt (e.position) >= 0) { setMouseCursor (Cursor::ResizeLeftRight); return; }
    if (e.mods.isAltDown() && pencilAllowed() && e.position.y >= rulerHeight) { setMouseCursor (Cursor::Crosshair); return; }
    setMouseCursor (e.position.y < rulerHeight ? Cursor::PointingHand
                    : onEdge ? Cursor::ResizeLeftRight : Cursor::IBeam);
}

void WaveView::mouseWheelMove (const ui::Mouse& e)
{
    const float dx = wheelUnits (e.wheelX, e.preciseWheel), dy = wheelUnits (e.wheelY, e.preciseWheel);
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        owner.zoomAround (xToSample (e.position.x), std::exp (-(double) dy * 2.0));
        return;
    }
    // (the same direction whichever way macOS's natural scrolling is set)
    const float d = std::abs (dx) > std::abs (dy) ? dx : dy;
    owner.scrollBy (-(double) d * (e.preciseWheel ? 600.0 : 300.0) * (naturalScrolling() ? -1.0 : 1.0));
}

void WaveView::mouseMagnify (const ui::Mouse& e)
{
    if (e.magnify > 0.0f) owner.zoomAround (xToSample (e.position.x), 1.0 / e.magnify);
}

void WaveView::timerCallback()
{
    // dragging past an edge scrolls
    if (drag == Drag::select || drag == Drag::startEdge || drag == Drag::endEdge)
    {
        const auto lanes = laneArea();
        float over = 0.0f;
        if (lastDragX < lanes.getX()) over = lastDragX - lanes.getX();
        else if (lastDragX > lanes.getRight()) over = lastDragX - lanes.getRight();
        if (over != 0.0f)
        {
            owner.scrollBy (over * 0.5);
            selectTo (lastDragX);
        }
    }
    // playback: follow the playhead a page at a time
    const bool playing = owner.isPlayingThis();
    const int64 ph = playing ? owner.playhead() : -1;
    if (playing && drag == Drag::none)
    {
        const double visible = owner.samplesPerPixel() * owner.waveWidth();
        if ((double) ph > owner.viewStart() + visible || (double) ph < owner.viewStart())
            owner.setView ((double) ph - visible * 0.02, owner.samplesPerPixel());
    }
    if (ph != lastPlayhead)
    {
        lastPlayhead = ph;
        repaint();
        owner.repaint();   // the overview's playhead
    }
}
} // namespace wuv
