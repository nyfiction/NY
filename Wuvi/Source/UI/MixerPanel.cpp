#include "MixerPanel.h"
#include <cmath>
#include <cstdio>

namespace wuvi
{
namespace
{
constexpr float stripW = 56, gap = 6, top = 38, minWaveW = 180, barH = 8;
constexpr double waveSeconds = 3;
constexpr double minDb = -60, maxDb = 12;

std::string dbText (double db)
{
    if (db <= minDb + 0.01) return "-inf";
    char b[16];
    std::snprintf (b, sizeof b, "%+.1f", db);
    if (std::abs (db) < 0.05) return "0.0";
    return b;
}
} // namespace

MixerPanel::MixerPanel (App& a) : app (a) {}

float MixerPanel::dbToPos (double db)
{
    // 0 dB at three quarters up; below it a gentle curve to -60
    db = std::clamp (db, minDb, maxDb);
    if (db >= 0) return (float) (0.75 + 0.25 * db / maxDb);
    return (float) (0.75 * std::pow ((db - minDb) / -minDb, 2.0));
}

double MixerPanel::posToDb (float pos)
{
    pos = std::clamp (pos, 0.f, 1.f);
    if (pos >= 0.75f) return (pos - 0.75) / 0.25 * maxDb;
    return minDb + std::sqrt (pos / 0.75) * -minDb;
}

float MixerPanel::contentWidth() const
{
    const float n = (float) app.project().audio.size();
    return 12 + n * (stripW + gap) + 8 + stripW + 8 + stripW + 8 + 12 + minWaveW + 12;
}

float MixerPanel::stripsBottom() const { return getHeight() - 12 - (overflow() > 0 ? barH + 4 : 0); }

ui::Box MixerPanel::waveBox() const
{
    const float n = (float) app.project().audio.size();
    const float x = 12 + n * (stripW + gap) + 8 + stripW + 8 + stripW + 8 + 12;   // (after the Master and the monitor)
    return { x - scrollX, top, std::max (minWaveW, getWidth() - 12 - x), stripsBottom() - top };
}

ui::Box MixerPanel::scrollTrack() const { return { 12, getHeight() - 12 - barH + 2, getWidth() - 24, barH }; }

ui::Box MixerPanel::scrollThumb() const
{
    const auto t = scrollTrack();
    const float content = contentWidth(), view = getWidth();
    const float w = std::max (24.f, t.w * view / std::max (view, content));
    const float x = overflow() > 0 ? t.x + (t.w - w) * scrollX / overflow() : t.x;
    return { x, t.y, w, t.h };
}

void MixerPanel::scrollTo (float x)
{
    const float next = std::clamp (x, 0.f, overflow());
    if (next != scrollX) { scrollX = next; repaint(); }
}

void MixerPanel::mouseWheelMove (const ui::Mouse& m)
{
    // (a trackpad's sideways swipe, or the wheel)
    scrollTo (scrollX - (std::abs (m.wheelX) > std::abs (m.wheelY) ? m.wheelX : m.wheelY));
}

std::vector<MixerPanel::Strip> MixerPanel::strips() const
{
    std::vector<Strip> out;
    const float boxH = stripsBottom() - top;
    float x = 12 - std::min (scrollX, overflow());
    int track = 1;
    auto ids = std::vector<std::string>();
    for (const auto& a : app.project().audio) ids.push_back (a.id);
    ids.push_back ("master");
    for (const auto& id : ids)
    {
        Strip s;
        s.id = id;
        s.track = id == "master" ? 0 : track++;
        if (id == "master") x += 8;   // (a little apart from the sources)
        s.box = { x, top, stripW, boxH };
        s.title = { s.box.x + 3, s.box.y + 3, s.box.w - 6, 16 };
        const float inner = s.box.y + 22, bottom = s.box.getBottom() - 52;
        s.meter = { s.box.x + 9, inner, 10, bottom - inner };
        s.fader = { s.box.x + 31, inner, 14, bottom - inner };
        s.mute = { s.box.x + 5, s.box.getBottom() - 46, 21, 18 };
        s.solo = { s.box.x + 30, s.box.getBottom() - 46, 21, 18 };
        out.push_back (s);
        x += stripW + gap;
    }
    // the monitor: a little apart from the sources
    Strip m;
    m.id = "monitor";
    m.track = 0;
    m.box = { x + 8, top, stripW + 8, boxH };
    const float inner = m.box.y + 22, bottom = m.box.getBottom() - 52;
    m.meter = { m.box.x + 10, inner, 10, bottom - inner };
    m.fader = { m.box.x + 35, inner, 14, bottom - inner };
    m.mute = { m.box.x + 6, m.box.getBottom() - 46, m.box.w - 12, 18 };
    out.push_back (m);
    return out;
}

double& MixerPanel::gainOf (const std::string& id, bool& ok)
{
    static double none = 0;
    ok = true;
    if (id == "monitor") return app.project().settings.monitorDb;
    if (id == "master") return app.project().master.gainDb;
    if (auto* a = app.project().findAudio (id)) return a->gainDb;
    ok = false;
    return none;
}

void MixerPanel::meters()
{
    bool any = false;
    // Falls about 25 dB a second, a muted one is at zero at once. Drawn again for every change, however small: a
    // meter is in dB, so a step too small to matter near full level is still several segments near the bottom
    // (with a threshold here the falling meters froze at about -40 dB).
    auto follow = [&any] (float& level, float peak, bool muted)
    {
        const float next = muted ? 0.0f : std::max (peak, level * 0.82f);
        const float shown = next < 0.001f ? 0.0f : next;
        if (shown != level) any = true;
        level = shown;
    };
    const auto& project = app.project();
    follow (masterLevel, app.engine().takeMasterPeak(), project.master.mute);
    follow (monitorLevel, app.engine().takeMonitorPeak(), false);
    for (const auto& a : project.audio) follow (levels[a.id], app.engine().takePeak (a), a.mute);
    // the mix's waveform: one column a point
    const bool live = app.engine().mixWave (waveSeconds, std::max (1, (int) waveBox().w - 8), waveLow, waveHigh);
    if (live || waveLive) any = true;
    waveLive = live;
    if (scrollX > overflow()) scrollTo (overflow());   // (a source taken away)
    if (any) repaint();
}

// A level meter (0..1 of -60..0 dB): lit segments, green to -18 dB, yellow to -6, red above; unlit ones dim
static void drawMeter (ui::Painter& g, ui::Box bar, float frac)
{
    g.setColour (ui::argb (0xff111214));
    g.fillRect (bar);
    const int n = std::max (6, (int) (bar.h / 4));
    const float seg = bar.h / n;
    for (int i = 0; i < n; ++i)
    {
        const float p = (i + 0.5f) / n;   // (from the bottom)
        const auto c = p > 0.9f ? colours::meterHigh : p > 0.7f ? colours::meterMid : colours::meterLow;
        const float y = bar.getBottom() - (i + 1) * seg;
        g.setColour (p <= frac ? c : c.withAlpha (0.12f));
        g.fillRect (bar.x, y + 0.5f, bar.w, std::max (1.f, seg - 1.f));
    }
}

void MixerPanel::paint (ui::Painter& g)
{
    drawPanelCard (g, getLocalBox().withTrimmedBottom (2));
    drawHeading (g, "AUDIO MIXER", { 14, 13, 120, 14 });
    g.setColour (colours::faint);
    g.setFont (uiFont (11));
    g.drawText (app.project().settings.mixdown ? "Mixed into one stereo track in the file (faders, mutes)"
                                               : "Each source is its own track in the file", { 108, 12, getWidth() - 120, 16 });
    const auto& sounds = app.project().audio;
    const auto list = strips();
    const bool anySolo = std::any_of (sounds.begin(), sounds.end(), [] (const AudioSource& a) { return a.solo; });
    // a channel's name: a small button (it opens the big mixer); lighter when pointed at
    auto drawTitle = [&] (const Strip& s, const std::string& name, bool master)
    {
        const bool hot = hoverTitle == s.id;
        ui::drawRaised (g, s.title, 4, hot ? ui::shade (colours::button, 1.25f) : colours::button,
                        hot ? colours::accentLight : colours::border);
        g.setColour (hot ? colours::text : master ? colours::accentLight : colours::textSoft);
        g.setFont (uiFont (10, true));
        const float tw = std::min (g.textWidth (name), s.title.w - 16);
        const float x0 = s.title.getCentreX() - (tw + 9) / 2;
        g.drawText (name, { x0, s.title.y, tw + 1, s.title.h }, ui::Align::left);
        // the window mark: a small box with an arrow out of its corner
        const float bx = x0 + tw + 3, by = s.title.getCentreY() - 3;
        g.setColour (hot ? colours::accentLight : colours::muted);
        g.drawLine (bx, by + 1, bx, by + 6, 1);
        g.drawLine (bx, by + 6, bx + 5, by + 6, 1);
        g.drawLine (bx + 5, by + 6, bx + 5, by + 4, 1);
        g.drawLine (bx + 2, by + 4, bx + 6, by, 1);
        g.drawLine (bx + 3.5f, by, bx + 6, by, 1);
        g.drawLine (bx + 6, by, bx + 6, by + 2.5f, 1);
    };
    g.save();
    g.clipTo ({ 4, top - 2, getWidth() - 8, stripsBottom() - top + 4 });
    // the mix's waveform (centre line; each column from its lowest to its highest sample)
    {
        const auto w = waveBox();
        ui::drawRaised (g, w, 6, ui::argb (0xff393f45), colours::line);
        g.setColour (colours::text);
        g.setFont (uiFont (10, true));
        g.drawText ("Mix", { w.x + 8, w.y + 5, 60, 13 });
        g.setColour (colours::faint);
        g.setFont (uiFont (9));
        g.drawText ("last 3 s", { w.getRight() - 68, w.y + 6, 60, 12 }, ui::Align::right);
        const ui::Box well { w.x + 4, w.y + 22, w.w - 8, w.h - 28 };
        ui::drawWell (g, well, 4, ui::argb (0xff111214), colours::line);
        const float mid = well.getCentreY(), half = well.h / 2 - 2;
        g.setColour (colours::line);
        g.fillRect (well.x + 2, mid, well.w - 4, 1);
        if (waveLive)
        {
            const size_t n = waveLow.size();
            const float colW = well.w / (float) std::max<size_t> (1, n);
            g.setColour (colours::meterLow);
            for (size_t i = 0; i < n && i < waveHigh.size(); ++i)
            {
                const float y0 = mid - waveHigh[i] * half, y1 = mid - waveLow[i] * half;
                g.fillRect (well.x + i * colW, y0, std::max (1.f, colW), std::max (1.f, y1 - y0));
            }
        }
        else
        {
            g.setColour (colours::faint);
            g.setFont (uiFont (10.5f));
            g.drawText (sounds.empty() ? "No audio sources: + Audio adds one" : "No sound", well, ui::Align::centred);
        }
    }
    for (const auto& s : list)
    {
        if (s.id == "monitor")
        {
            const auto& st = app.project().settings;
            const bool on = st.monitorOn;
            const auto problem = app.engine().monitorProblem();
            ui::drawRaised (g, s.box, 6, on ? colours::mixStrip : colours::cardTop, on ? colours::accent.withAlpha (0.6f) : colours::line);
            g.setColour (problem.empty() ? colours::text : colours::danger);
            g.setFont (uiFont (10, true));
            g.drawText ("Monitor", { s.box.x + 3, s.box.y + 5, s.box.w - 6, 13 }, ui::Align::centred);
            const float db = monitorLevel > 0 ? 20 * std::log10 (monitorLevel) : -100;
            const float frac = std::clamp ((db + 60) / 60, 0.f, 1.f);
            drawMeter (g, s.meter, frac);
            g.setColour (colours::lane);
            g.fillRoundedRect ({ s.fader.getCentreX() - 1, s.fader.y, 2, s.fader.h }, 1);   // (thin: not a meter)
            const float capY = s.fader.getBottom() - s.fader.h * dbToPos (st.monitorDb);
            g.setColour (dragging == s.id ? colours::accentLight : colours::textSoft);
            ui::drawRaised (g, { s.fader.x - 2, capY - 5, s.fader.w + 4, 10 }, 2, dragging == s.id ? colours::accentLight : ui::argb (0xffb9bdc3), ui::argb (0xff2a2c30));
            ui::drawRaised (g, s.mute, 3, on ? colours::accent : colours::button, colours::border);
            g.setColour (on ? colours::chrome : colours::muted);
            g.setFont (uiFont (9.5f, true));
            g.drawText (on ? "ON" : "OFF", s.mute, ui::Align::centred);
            g.setColour (colours::muted);
            g.setFont (ui::monoFont (9.5f));
            g.drawText (dbText (st.monitorDb), { s.box.x, s.box.getBottom() - 24, s.box.w, 11 }, ui::Align::centred);
            g.setColour (colours::faint);
            g.setFont (uiFont (9));
            g.drawText (anySolo ? "Solo" : "Listen", { s.box.x, s.box.getBottom() - 13, s.box.w, 10 }, ui::Align::centred);
            continue;
        }
        if (s.id == "master")
        {
            const auto& m = app.project().master;
            ui::drawRaised (g, s.box, 6, colours::mixStrip, colours::accent.withAlpha (0.45f));
            drawTitle (s, "Master", true);
            const float db = masterLevel > 0 ? 20 * std::log10 (masterLevel) : -100;
            const float frac = std::clamp ((db + 60) / 60, 0.f, 1.f);
            for (int b = 0; b < 2; ++b) drawMeter (g, { s.meter.x + b * 6, s.meter.y, 4, s.meter.h }, frac);
            g.setColour (colours::lane);
            g.fillRoundedRect ({ s.fader.getCentreX() - 1, s.fader.y, 2, s.fader.h }, 1);
            g.setColour (colours::faint);
            g.fillRect (s.fader.x - 1, s.fader.getBottom() - s.fader.h * dbToPos (0), 3, 1);
            const float capY = s.fader.getBottom() - s.fader.h * dbToPos (m.gainDb);
            ui::drawRaised (g, { s.fader.x - 2, capY - 5, s.fader.w + 4, 10 }, 2, dragging == s.id ? colours::accentLight : ui::argb (0xffb9bdc3), ui::argb (0xff2a2c30));
            const ui::Box mute { s.box.x + 5, s.mute.y, s.box.w - 10, s.mute.h };
            ui::drawRaised (g, mute, 3, m.mute ? colours::amber : colours::button, colours::border);
            g.setColour (m.mute ? colours::chrome : colours::muted);
            g.setFont (uiFont (9.5f, true));
            g.drawText ("M", mute, ui::Align::centred);
            g.setColour (colours::muted);
            g.setFont (ui::monoFont (9.5f));
            g.drawText (dbText (m.gainDb), { s.box.x, s.box.getBottom() - 24, s.box.w, 11 }, ui::Align::centred);
            g.setColour (colours::faint);
            g.setFont (uiFont (9));
            g.drawText ("Mix", { s.box.x, s.box.getBottom() - 13, s.box.w, 10 }, ui::Align::centred);
            continue;
        }
        const auto* a = app.project().findAudio (s.id);
        if (a == nullptr) continue;
        ui::drawRaised (g, s.box, 6, ui::argb (0xff393f45), colours::line);
        drawTitle (s, a->name, false);
        // the meter: one bar per channel, from the peak in dB (-60 .. 0)
        const float level = levels.count (s.id) > 0 ? levels.at (s.id) : 0.f;
        const float db = level > 0 ? 20 * std::log10 (level) : -100;
        const float frac = std::clamp ((db + 60) / 60, 0.f, 1.f);
        const int bars = a->channels == 2 ? 2 : 1;
        const float bw = bars == 2 ? 4 : 6;
        for (int b = 0; b < bars; ++b)
        {
            const ui::Box bar { s.meter.x + b * (bw + 2), s.meter.y, bw, s.meter.h };
            drawMeter (g, bar, frac);
        }
        // the fader: a track and a cap
        g.setColour (colours::lane);
        g.fillRoundedRect ({ s.fader.getCentreX() - 1, s.fader.y, 2, s.fader.h }, 1);   // (thin: not a meter)
        g.setColour (colours::faint);
        const float zeroY = s.fader.getBottom() - s.fader.h * dbToPos (0);
        g.fillRect (s.fader.x - 1, zeroY, 3, 1);
        const float capY = s.fader.getBottom() - s.fader.h * dbToPos (a->gainDb);
        g.setColour (dragging == s.id ? colours::accentLight : colours::textSoft);
        ui::drawRaised (g, { s.fader.x - 2, capY - 5, s.fader.w + 4, 10 }, 2, dragging == s.id ? colours::accentLight : ui::argb (0xffb9bdc3), ui::argb (0xff2a2c30));
        // mute, dB, track
        ui::drawRaised (g, s.mute, 3, a->mute ? colours::amber : colours::button, colours::border);
        g.setColour (a->mute ? colours::chrome : colours::muted);
        g.setFont (uiFont (9.5f, true));
        g.drawText ("M", s.mute, ui::Align::centred);
        ui::drawRaised (g, s.solo, 3, a->solo ? colours::accentLight : colours::button, colours::border);
        g.setColour (a->solo ? colours::chrome : colours::muted);
        g.drawText ("S", s.solo, ui::Align::centred);
        g.setColour (colours::muted);
        g.setFont (ui::monoFont (9.5f));
        g.drawText (dbText (a->gainDb), { s.box.x, s.box.getBottom() - 24, s.box.w, 11 }, ui::Align::centred);
        g.setColour (colours::faint);
        g.setFont (uiFont (9));
        g.drawText (app.project().settings.mixdown ? std::string ("Mix") : "Tr " + std::to_string (s.track),
                    { s.box.x, s.box.getBottom() - 13, s.box.w, 10 }, ui::Align::centred);
    }
    g.restore();
    // wider than the panel: the scrollbar
    if (overflow() > 0)
    {
        const auto t = scrollTrack();
        g.setColour (ui::argb (0xff111214));
        g.fillRoundedRect (t, t.h / 2);
        g.setColour (scrollGrab >= 0 ? colours::accentLight : colours::muted);
        g.fillRoundedRect (scrollThumb(), t.h / 2);
    }
}

void MixerPanel::mouseMove (const ui::Mouse& m)
{
    std::string hot;
    if (m.y() <= stripsBottom())
        for (const auto& s : strips())
            if (s.id != "monitor" && s.title.contains (m.position)) hot = s.id;
    if (hot != hoverTitle)
    {
        hoverTitle = hot;
        setMouseCursor (hot.empty() ? eacp::Graphics::MouseCursor::Default : eacp::Graphics::MouseCursor::PointingHand);
        repaint();
    }
}

void MixerPanel::mouseExit (const ui::Mouse&)
{
    if (hoverTitle.empty()) return;
    hoverTitle.clear();
    setMouseCursor (eacp::Graphics::MouseCursor::Default);
    repaint();
}

void MixerPanel::mouseDown (const ui::Mouse& m)
{
    if (overflow() > 0 && scrollTrack().expanded (0, 3).contains (m.position))
    {
        // the thumb: held where it was taken; the track: the thumb jumps there
        auto thumb = scrollThumb();
        if (! thumb.contains (m.position)) { scrollTo ((m.x() - thumb.w / 2 - scrollTrack().x) / std::max (1.f, scrollTrack().w - thumb.w) * overflow()); thumb = scrollThumb(); }
        scrollGrab = m.x() - thumb.x;
        repaint();
        return;
    }
    if (m.y() > stripsBottom()) return;
    for (const auto& s : strips())
    {
        bool ok = false;
        double& gain = gainOf (s.id, ok);
        if (! ok) continue;
        if (s.id != "monitor" && s.title.contains (m.position)) { app.openMixer (s.id); return; }
        if (s.mute.contains (m.position) || (s.id == "master" && ui::Box { s.box.x + 5, s.mute.y, s.box.w - 10, s.mute.h }.contains (m.position)))
        {
            if (s.id == "monitor")
            {
                auto& st = app.project().settings;
                st.monitorOn = ! st.monitorOn;
                if (st.monitorOn) app.message ("Monitoring the shot shown. Use headphones near microphones (or they feed back).");
            }
            else if (s.id == "master") app.project().master.mute = ! app.project().master.mute;
            else if (auto* a = app.project().findAudio (s.id)) a->mute = ! a->mute;
            app.changed (true);
            repaint();
            return;
        }
        if (s.id != "monitor" && s.id != "master" && s.solo.contains (m.position))
        {
            if (auto* a = app.project().findAudio (s.id)) a->solo = ! a->solo;
            app.changed (true);
            repaint();
            return;
        }
        if (s.fader.expanded (8, 6).contains (m.position))
        {
            dragging = s.id;
            dragStartY = m.y();
            const float capY = s.fader.getBottom() - s.fader.h * dbToPos (gain);
            if (std::abs (m.y() - capY) > 8)
            {
                // a click on the track: the cap jumps there
                gain = std::round (posToDb ((s.fader.getBottom() - m.y()) / s.fader.h) * 10) / 10;
                app.changed (false);
            }
            dragStartDb = gain;
            dragStartY = m.y();
            repaint();
            return;
        }
    }
}

void MixerPanel::mouseDrag (const ui::Mouse& m)
{
    if (scrollGrab >= 0)
    {
        const auto t = scrollTrack();
        const float thumbW = scrollThumb().w;
        scrollTo ((m.x() - scrollGrab - t.x) / std::max (1.f, t.w - thumbW) * overflow());
        return;
    }
    if (dragging.empty()) return;
    for (const auto& s : strips())
        if (s.id == dragging)
        {
            bool ok = false;
            double& gain = gainOf (s.id, ok);
            if (! ok) continue;
            const float fine = m.mods.isShiftDown() ? 0.25f : 1.0f;
            const float pos = dbToPos (dragStartDb) + (dragStartY - m.y()) / s.fader.h * fine;
            gain = std::round (posToDb (pos) * 10) / 10;
            app.changed (false);
            repaint();
        }
}

void MixerPanel::mouseUp (const ui::Mouse&)
{
    if (scrollGrab >= 0) { scrollGrab = -1; repaint(); return; }
    if (! dragging.empty()) app.changed (true);
    dragging.clear();
    repaint();
}

void MixerPanel::mouseDoubleClick (const ui::Mouse& m)
{
    for (const auto& s : strips())
        if (s.fader.expanded (8, 6).contains (m.position))
        {
            bool ok = false;
            double& gain = gainOf (s.id, ok);
            if (! ok) continue;
            gain = 0;
            app.changed (true);
            repaint();
        }
}
} // namespace wuvi
