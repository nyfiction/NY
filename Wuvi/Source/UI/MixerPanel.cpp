#include "MixerPanel.h"
#include <cmath>
#include <cstdio>

namespace wuvi
{
namespace
{
constexpr float stripW = 56, gap = 6, top = 38;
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

std::vector<MixerPanel::Strip> MixerPanel::strips() const
{
    std::vector<Strip> out;
    auto* shot = const_cast<App&> (app).currentShot();
    if (shot == nullptr) return out;
    float x = 12;
    int track = 1;
    for (const auto& a : shot->audio)
    {
        Strip s;
        s.id = a.id;
        s.track = track++;
        s.box = { x, top, stripW, getHeight() - top - 12 };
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
    m.box = { x + 8, top, stripW + 8, getHeight() - top - 12 };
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
    if (auto* shot = app.currentShot())
        if (auto* a = shot->findAudio (id)) return a->gainDb;
    ok = false;
    return none;
}

void MixerPanel::meters()
{
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    bool any = false;
    {
        const float peak = app.engine().takeMonitorPeak();
        const float next = std::max (peak, monitorLevel * 0.82f);
        if (std::abs (next - monitorLevel) > 0.002f) any = true;
        monitorLevel = next < 0.001f ? 0.0f : next;
    }
    for (const auto& a : shot->audio)
    {
        const float peak = app.engine().takePeak (a);
        auto& l = levels[a.id];
        const float next = std::max (peak, l * 0.82f);   // falls about 25 dB a second
        if (std::abs (next - l) > 0.002f) any = true;
        l = next < 0.001f ? 0.0f : next;
    }
    if (any) repaint();
}

void MixerPanel::paint (ui::Painter& g)
{
    g.setColour (colours::panel);
    g.fillRoundedRect (getLocalBox(), 8);
    g.setColour (colours::line);
    g.drawRoundedRect (getLocalBox().reduced (0.5f), 8, 1.0f);
    drawHeading (g, "AUDIO MIXER", { 14, 13, 120, 14 });
    g.setColour (colours::faint);
    g.setFont (uiFont (11));
    g.drawText (app.project().settings.mixdown ? "Mixed into one stereo track in the file (faders, mutes)"
                                               : "Each source is its own track in the file", { 108, 12, getWidth() - 120, 16 });
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    const auto list = strips();
    if (list.size() == 1)
    {
        g.setColour (colours::faint);
        g.setFont (uiFont (12));
        g.drawText ("No audio sources: + Audio adds one", { list[0].box.getRight() + 16, top + 6, 300, 20 });
    }
    const bool anySolo = std::any_of (shot->audio.begin(), shot->audio.end(), [] (const AudioSource& a) { return a.solo; });
    for (const auto& s : list)
    {
        if (s.id == "monitor")
        {
            const auto& st = app.project().settings;
            const bool on = st.monitorOn;
            const auto problem = app.engine().monitorProblem();
            g.setColour (on ? colours::mixStrip : colours::field);
            g.fillRoundedRect (s.box, 6);
            g.setColour (on ? colours::accent.withAlpha (0.6f) : colours::line);
            g.drawRoundedRect (s.box.reduced (0.5f), 6, 1.0f);
            g.setColour (problem.empty() ? colours::text : colours::danger);
            g.setFont (uiFont (10, true));
            g.drawText ("Monitor", { s.box.x + 3, s.box.y + 5, s.box.w - 6, 13 }, ui::Align::centred);
            const float db = monitorLevel > 0 ? 20 * std::log10 (monitorLevel) : -100;
            const float frac = std::clamp ((db + 60) / 60, 0.f, 1.f);
            g.setColour (colours::lane);
            g.fillRect (s.meter);
            g.setColour (db > -1 ? colours::danger : (db > -9 ? colours::amber : colours::accent));
            g.fillRect (s.meter.x, s.meter.getBottom() - s.meter.h * frac, s.meter.w, s.meter.h * frac);
            g.setColour (colours::lane);
            g.fillRoundedRect ({ s.fader.getCentreX() - 1, s.fader.y, 2, s.fader.h }, 1);   // (thin: not a meter)
            const float capY = s.fader.getBottom() - s.fader.h * dbToPos (st.monitorDb);
            g.setColour (dragging == s.id ? colours::accentLight : colours::textSoft);
            g.fillRoundedRect ({ s.fader.x - 1, capY - 4, s.fader.w + 2, 8 }, 2);
            g.setColour (on ? colours::accent : colours::button);
            g.fillRoundedRect (s.mute, 3);
            g.setColour (colours::border);
            g.drawRoundedRect (s.mute.reduced (0.5f), 3, 1);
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
        const auto* a = shot->findAudio (s.id);
        if (a == nullptr) continue;
        g.setColour (colours::field);
        g.fillRoundedRect (s.box, 6);
        g.setColour (colours::line);
        g.drawRoundedRect (s.box.reduced (0.5f), 6, 1.0f);
        g.setColour (colours::text);
        g.setFont (uiFont (10, true));
        g.drawText (a->name, { s.box.x + 3, s.box.y + 5, s.box.w - 6, 13 }, ui::Align::centred);
        // the meter: one bar per channel, from the peak in dB (-60 .. 0)
        const float level = levels.count (s.id) > 0 ? levels.at (s.id) : 0.f;
        const float db = level > 0 ? 20 * std::log10 (level) : -100;
        const float frac = std::clamp ((db + 60) / 60, 0.f, 1.f);
        const int bars = a->channels == 2 ? 2 : 1;
        const float bw = bars == 2 ? 4 : 6;
        for (int b = 0; b < bars; ++b)
        {
            const ui::Box bar { s.meter.x + b * (bw + 2), s.meter.y, bw, s.meter.h };
            g.setColour (colours::lane);
            g.fillRect (bar);
            const float h = bar.h * frac;
            g.setColour (db > -1 ? colours::danger : (db > -9 ? colours::amber : colours::accent));
            g.fillRect (bar.x, bar.getBottom() - h, bar.w, h);
        }
        // the fader: a track and a cap
        g.setColour (colours::lane);
        g.fillRoundedRect ({ s.fader.getCentreX() - 1, s.fader.y, 2, s.fader.h }, 1);   // (thin: not a meter)
        g.setColour (colours::faint);
        const float zeroY = s.fader.getBottom() - s.fader.h * dbToPos (0);
        g.fillRect (s.fader.x - 1, zeroY, 3, 1);
        const float capY = s.fader.getBottom() - s.fader.h * dbToPos (a->gainDb);
        g.setColour (dragging == s.id ? colours::accentLight : colours::textSoft);
        g.fillRoundedRect ({ s.fader.x - 1, capY - 4, s.fader.w + 2, 8 }, 2);
        // mute, dB, track
        g.setColour (a->mute ? colours::amber : colours::button);
        g.fillRoundedRect (s.mute, 3);
        g.setColour (colours::border);
        g.drawRoundedRect (s.mute.reduced (0.5f), 3, 1);
        g.setColour (a->mute ? colours::chrome : colours::muted);
        g.setFont (uiFont (9.5f, true));
        g.drawText ("M", s.mute, ui::Align::centred);
        g.setColour (a->solo ? colours::accentLight : colours::button);
        g.fillRoundedRect (s.solo, 3);
        g.setColour (colours::border);
        g.drawRoundedRect (s.solo.reduced (0.5f), 3, 1);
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
}

void MixerPanel::mouseDown (const ui::Mouse& m)
{
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
    for (const auto& s : strips())
    {
        bool ok = false;
        double& gain = gainOf (s.id, ok);
        if (! ok) continue;
        if (s.mute.contains (m.position))
        {
            if (s.id == "monitor")
            {
                auto& st = app.project().settings;
                st.monitorOn = ! st.monitorOn;
                if (st.monitorOn) app.message ("Monitoring the shot shown. Use headphones near microphones (or they feed back).");
            }
            else if (auto* a = shot->findAudio (s.id)) a->mute = ! a->mute;
            app.changed (true);
            repaint();
            return;
        }
        if (s.id != "monitor" && s.solo.contains (m.position))
        {
            if (auto* a = shot->findAudio (s.id)) a->solo = ! a->solo;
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
    auto* shot = app.currentShot();
    if (shot == nullptr || dragging.empty()) return;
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
    if (! dragging.empty()) app.changed (true);
    dragging.clear();
    repaint();
}

void MixerPanel::mouseDoubleClick (const ui::Mouse& m)
{
    auto* shot = app.currentShot();
    if (shot == nullptr) return;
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
