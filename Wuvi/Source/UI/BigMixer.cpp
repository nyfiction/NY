#include "BigMixer.h"
#include "Metal.h"
#include "Engine/AudioUnits.h"
#include "Engine/Channels.h"
#include <EffectsCore/Effect.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace wuvi
{
namespace
{
constexpr float pad = 16, gap = 10;
constexpr double minDb = -60, maxDb = 12;
constexpr int maxPlugins = 6;

std::string fmt (const char* f, double v)
{
    char b[48];
    std::snprintf (b, sizeof b, f, v);
    return b;
}
std::string hzText (double hz) { return hz >= 1000 ? fmt (hz >= 10000 ? "%.0fk" : "%.1fk", hz / 1000) : fmt ("%.0f", hz); }
std::string dbText (double db)
{
    if (db <= minDb + 0.01) return "-inf";
    if (std::abs (db) < 0.05) return "0.0";
    return fmt ("%+.1f", db);
}

// the fader's scale (as the small mixer's): 0 dB at three quarters up
float dbToPos (double db)
{
    db = std::clamp (db, minDb, maxDb);
    if (db >= 0) return (float) (0.75 + 0.25 * db / maxDb);
    return (float) (0.75 * std::pow ((db - minDb) / -minDb, 2.0));
}
double posToDb (float pos)
{
    pos = std::clamp (pos, 0.f, 1.f);
    if (pos >= 0.75f) return (pos - 0.75) / 0.25 * maxDb;
    return minDb + std::sqrt (pos / 0.75) * -minDb;
}

// The EQ graph's axes: 20 Hz - 20 kHz (log), -18..+18 dB
float hzToX (double hz, ui::Box b) { return b.x + b.w * (float) (std::log (hz / 20.0) / std::log (1000.0)); }
double xToHz (float x, ui::Box b) { return 20.0 * std::pow (1000.0, std::clamp ((x - b.x) / b.w, 0.f, 1.f)); }
float dbToY (double db, ui::Box b) { return b.getCentreY() - (float) (std::clamp (db, -18.0, 18.0) / 18.0) * (b.h / 2 - 6); }
double yToDb (float y, ui::Box b) { return std::clamp ((b.getCentreY() - y) / (b.h / 2 - 6) * 18.0, -18.0, 18.0); }

} // namespace

// (Param is private to BigMixer: made here)
#define PARAM(lo, hi, def, ratio, expr) BigMixer::Param { lo, hi, def, ratio, [] (ChannelStrip& c) -> double& { return expr; } }

BigMixer::BigMixer (App& a) : app (a)
{
    setTooltip ("Click a channel to choose it; Shift- or Cmd-click to choose several (the Master only alone): a control moved on one of them moves them all");
}

BigMixer::~BigMixer() { closePlugins(); }

// ------------------------------------------------------------------------------------------ channels
std::vector<BigMixer::Ch> BigMixer::channels()
{
    std::vector<Ch> out;
    for (auto& a : app.project().audio)
    {
        Ch c;
        c.id = a.id;
        c.name = a.name;
        c.strip = &a.strip;
        c.gain = &a.gainDb;
        c.mute = &a.mute;
        c.solo = &a.solo;
        c.source = &a;
        out.push_back (c);
    }
    auto& m = app.project().master;
    Ch c;
    c.id = "master";
    c.name = "Master";
    c.master = true;
    c.strip = &m.strip;
    c.gain = &m.gainDb;
    c.mute = &m.mute;
    out.push_back (c);
    return out;
}

std::optional<BigMixer::Ch> BigMixer::find (const std::string& id)
{
    for (auto& c : channels()) if (c.id == id) return c;
    return std::nullopt;
}

bool BigMixer::isChosen (const std::string& id) const { return std::find (selection.begin(), selection.end(), id) != selection.end(); }

std::vector<BigMixer::Ch> BigMixer::chosenChannels()
{
    std::vector<Ch> out;
    for (auto& c : channels()) if (isChosen (c.id)) out.push_back (c);
    return out;
}

void BigMixer::choose (const std::string& id)
{
    selection = { id };
    repaint();
}

// The Master only alone (the owner, 2026-12-15): choosing it unchooses the others, and choosing another with it
// takes it away
void BigMixer::pick (const std::string& id, bool add)
{
    if (! add || id == "master") selection = { id };
    else
    {
        std::erase (selection, std::string ("master"));
        if (isChosen (id)) { if (selection.size() > 1) std::erase (selection, id); }
        else selection.push_back (id);
        if (selection.empty()) selection = { id };
    }
    repaint();
}

void BigMixer::changed (bool structural)
{
    app.changed (structural);
    repaint();
}

void BigMixer::move (const std::string& id, const Param& p, double v)
{
    auto ch = find (id);
    if (! ch) return;
    v = std::clamp (v, p.lo, p.hi);
    const double old = p.ref (*ch->strip);
    for (auto& o : isChosen (id) ? chosenChannels() : std::vector<Ch> { *ch })
    {
        auto& x = p.ref (*o.strip);
        if (o.id == id) x = v;
        else if (p.ratio && old > 0) x = std::clamp (x * v / old, p.lo, p.hi);
        else x = std::clamp (x + (v - old), p.lo, p.hi);
    }
    changed (false);
}

// ------------------------------------------------------------------------------------------ meters
void BigMixer::meters()
{
    bool any = false;
    for (const auto& c : channels())
    {
        const float level = app.meterLevel (c.id);
        if (level != levels[c.id]) any = true;   // (any change: see MixerPanel::meters)
        levels[c.id] = level;
        const float r = app.engine().takeReductionDb (c.id);
        auto& shown = reductions[c.id];
        float next = std::min (r, shown * 0.85f);   // (falls back slowly)
        if (next > -0.05f) next = 0.0f;
        if (next != shown) any = true;
        shown = next;
    }
    // the shown channel's sound: the last 3 s, and the spectrum of its newest samples
    if (! selection.empty())
    {
        const auto& id = selection.front();
        if (id != analysed) { spectrum.reset(); analysed = id; compIn = -120; }
        const float heard = app.engine().compressorInputDb (id);
        if (std::abs (heard - compIn) > 0.1f) any = true;
        compIn = heard;
        double rate = 48000;
        const int columns = (int) detailW - 40;
        const bool live = app.engine().channelSamples (id, 3 * 48000, samples, rate);
        if (live || waveLive) any = true;
        waveLive = live;
        waveLow.assign ((size_t) columns, 0.f);
        waveHigh.assign ((size_t) columns, 0.f);
        if (live)
        {
            const size_t n = samples.size();
            for (size_t i = 0; i < n; ++i)
            {
                const auto c = (size_t) (i * (size_t) columns / n);
                waveLow[c] = std::min (waveLow[c], samples[i]);
                waveHigh[c] = std::max (waveHigh[c], samples[i]);
            }
            const int size = spectrum.fftSize();
            if ((int) n >= size)
            {
                const double now = ui::milliseconds() / 1000.0;
                spectrum.analyse (samples.data() + n - (size_t) size, rate, (float) std::clamp (now - lastAnalysis, 0.0, 0.5));
                lastAnalysis = now;
            }
        }
    }
    if (any) repaint();
}

// ------------------------------------------------------------------------------------------ painting
static void drawMeterBar (ui::Painter& g, ui::Box bar, float level)
{
    const float db = level > 0 ? 20 * std::log10 (level) : -100;
    const float frac = std::clamp ((db + 60) / 60, 0.f, 1.f);
    g.setColour (ui::argb (0xff111214));
    g.fillRect (bar);
    const int n = std::max (6, (int) (bar.h / 4));
    const float seg = bar.h / n;
    for (int i = 0; i < n; ++i)
    {
        const float p = (i + 0.5f) / n;
        const auto c = p > 0.9f ? colours::meterHigh : p > 0.7f ? colours::meterMid : colours::meterLow;
        g.setColour (p <= frac ? c : c.withAlpha (0.12f));
        g.fillRect (bar.x, bar.getBottom() - (i + 1) * seg + 0.5f, bar.w, std::max (1.f, seg - 1.f));
    }
}

// An ON / OFF pill
static void drawPill (ui::Painter& g, ui::Box b, bool on, const std::string& text = {})
{
    ui::drawRaised (g, b, b.h / 2, on ? colours::accent : ui::argb (0xff1a1d21), on ? colours::accent : colours::border);
    g.setColour (on ? colours::chrome : colours::muted);
    g.setFont (ui::monoFont (9.5f));
    g.drawText (text.empty() ? (on ? "ON" : "OFF") : text, b, ui::Align::centred);
}

static void drawKnobFace (ui::Painter& g, ui::Box b, double norm)
{
    const auto c = b.getCentre();
    const float r = std::min (b.w, b.h) / 2;
    g.setGradient ({ b.x, b.y }, ui::shade (colours::button, 1.2f), { b.x, b.getBottom() }, ui::shade (colours::button, 0.8f));
    g.fillEllipse ({ c.x - r, c.y - r, 2 * r, 2 * r });
    g.setColour (ui::argb (0xff1d2023));
    g.drawEllipse ({ c.x - r + 0.5f, c.y - r + 0.5f, 2 * r - 1, 2 * r - 1 }, 1);
    // the arc it has travelled, and its pointer
    const float a0 = (float) (-135 * M_PI / 180), a1 = (float) ((-135 + 270 * std::clamp (norm, 0.0, 1.0)) * M_PI / 180);
    ui::PathBuilder arc;
    for (int i = 0; i <= 20; ++i)
    {
        const float a = a0 + (a1 - a0) * i / 20.f;
        const ui::Point p { c.x + (r + 3) * std::sin (a), c.y - (r + 3) * std::cos (a) };
        if (i == 0) arc.moveTo (p); else arc.lineTo (p);
    }
    g.setColour (colours::accent);
    g.strokePath (arc, 2);
    g.setColour (colours::text);
    g.drawLine (c.x, c.y, c.x + (r - 3) * std::sin (a1), c.y - (r - 3) * std::cos (a1), 2.2f);
}

static double toNorm (const BigMixer::Param& p, double v)
{
    if (p.ratio) return std::log (std::max (v, p.lo) / p.lo) / std::log (p.hi / p.lo);
    return (v - p.lo) / (p.hi - p.lo);
}
static double fromNorm (const BigMixer::Param& p, double n)
{
    n = std::clamp (n, 0.0, 1.0);
    return p.ratio ? p.lo * std::pow (p.hi / p.lo, n) : p.lo + n * (p.hi - p.lo);
}

void BigMixer::paint (ui::Painter& g)
{
    hits.clear();
    metal::drawFrame (g, getLocalBox());
    if (selection.empty() || ! find (selection.front())) selection = { channels().front().id };
    auto list = channels();
    const float detailX = getWidth() - pad - detailW;
    const float areaW = detailX - gap - pad;
    const float contentW = (float) list.size() * (stripW + gap) + 12;
    scrollX = std::clamp (scrollX, 0.f, std::max (0.f, contentW - areaW));
    g.save();
    g.clipTo ({ pad, 0, areaW, getHeight() });
    float x = pad - scrollX;
    int track = 1;
    for (const auto& c : list)
    {
        if (c.master)
        {
            g.setColour (ui::argb (0xff1d2023));
            g.fillRoundedRect ({ x + 2, pad, 2, getHeight() - 2 * pad }, 1);
            x += 12;
        }
        paintStrip (g, c, { x, pad, stripW, getHeight() - 2 * pad }, c.master ? 0 : track++);
        x += stripW + gap;
    }
    g.restore();
    paintDetail (g, { detailX, pad, detailW, getHeight() - 2 * pad });
}

void BigMixer::paintStrip (ui::Painter& g, const Ch& c, ui::Box box, int track)
{
    const bool chosen = isChosen (c.id);
    const auto id = c.id;
    if (chosen)
    {
        g.setColour (colours::accent.withAlpha (0.25f));
        g.fillRoundedRect (box.expanded (3), 9);
    }
    // (the Master's metal greenish, as its strip was)
    metal::drawPlate (g, box, 6, chosen ? std::optional<ui::Color> (colours::accentLight) : std::nullopt,
                      c.master ? ui::Color { 0.72f, 0.98f, 0.92f, 1.f } : ui::Color::white());
    auto& strip = *c.strip;
    float y = box.y + 8;
    const float x = box.x + 8, w = box.w - 16;
    auto label = [&] (const std::string& text, float at)
    {
        g.setColour (colours::muted);
        g.setFont (uiFont (9.5f, true));
        g.drawText (text, { x, at, w, 12 });
    };

    // a click on any free part of the strip chooses it (the controls on it are hits of their own, on top)
    hits.push_back ({ box, [this, id] (const ui::Mouse& m) { pick (id, m.mods.isShiftDown() || m.mods.isCommandDown()); } });
    // ---- its name (not a button: the whole strip is)
    {
        const ui::Box head { x, y, w, 40 };
        g.setColour (chosen ? colours::accentLight : colours::text);
        g.setFont (uiFont (15, true));
        g.drawText (c.name, { head.x + 2, head.y, head.w - 60, head.h });
        g.setColour (chosen ? colours::accentLight : colours::muted);
        g.setFont (ui::monoFont (10));
        g.drawText (c.master ? std::string ("Mix") : "Tr " + std::to_string (track), { head.getRight() - 58, head.y, 56, head.h }, ui::Align::right);
        g.setColour (colours::line);
        g.fillRect (head.x, head.getBottom() - 1, head.w, 1);
        y += 48;
    }

    // ---- Mono / Stereo (the Master: its mono switch)
    {
        const bool stereo = c.master ? ! app.project().master.mono : c.source->channels == 2;
        const ui::Box seg { x, y, w, 24 };
        const ui::Box left { seg.x, seg.y, seg.w / 2, seg.h }, right { seg.x + seg.w / 2, seg.y, seg.w / 2, seg.h };
        ui::drawWell (g, seg, 6, ui::argb (0xff1a1d21), ui::argb (0xff111316));
        g.setColour (colours::accent);
        g.fillRoundedRect ((stereo ? right : left).reduced (2), 5);
        g.setFont (uiFont (11, true));
        g.setColour (stereo ? colours::muted : colours::chrome);
        g.drawText ("Mono", left, ui::Align::centred);
        g.setColour (stereo ? colours::chrome : colours::muted);
        g.drawText ("Stereo", right, ui::Align::centred);
        auto setStereo = [this, id] (bool two)
        {
            if (id == "master") { app.project().master.mono = ! two; changed (true); return; }
            if (app.recording()) { app.message ("Mono / Stereo can't change while recording (the file's tracks are set)"); return; }
            std::string refused;
            for (auto& ch : isChosen (id) ? chosenChannels() : std::vector<Ch> { *find (id) })
            {
                if (ch.master || ch.source == nullptr) continue;
                auto& a = *ch.source;
                if (two && a.kind == AudioKind::input && a.channels == 1)
                {
                    // a stereo pair: odd + even (1+2, 3+4), if the device has the second
                    const int first = a.firstChannel - a.firstChannel % 2;
                    int have = 0;
                    for (const auto& d : app.engine().audioInputs()) if (d.name == a.device) have = (int) d.channels.size();
                    if (have > 0 && first + 2 > have) { refused += (refused.empty() ? "" : ", ") + a.name; continue; }
                    a.firstChannel = first;
                }
                a.channels = two ? 2 : 1;
            }
            if (! refused.empty()) app.message (refused + ": the device has no second channel for stereo");
            changed (true);
        };
        hits.push_back ({ left, [setStereo] (const ui::Mouse&) { setStereo (false); } });
        hits.push_back ({ right, [setStereo] (const ui::Mouse&) { setStereo (true); } });
        y += 28;
        g.setColour (colours::muted);
        g.setFont (uiFont (10.5f));
        std::string input = c.master ? "The Mix track and listening" : c.source->deviceName.empty() ? c.source->name : c.source->deviceName;
        if (! c.master && c.source->kind == AudioKind::input)
            input += c.source->channels == 2 ? " · In " + std::to_string (c.source->firstChannel + 1) + "+" + std::to_string (c.source->firstChannel + 2)
                                             : " · In " + std::to_string (c.source->firstChannel + 1);
        g.drawText (input, { x, y, w, 14 });
        y += 22;
    }

    // ---- plug-ins
    {
        label ("PLUG-INS", y);
        y += 15;
        const int n = (int) strip.plugins.size();
        const int rows = std::min (maxPlugins, std::max (3, n + 1));
        for (int i = 0; i < rows; ++i)
        {
            const ui::Box slot { x, y, w, 24 };
            if (i < n)
            {
                const auto p = strip.plugins[(size_t) i];
                const bool loaded = app.engine().plugin (p.id) != nullptr;
                ui::drawWell (g, slot, 5, ui::argb (0xff1a1d21), ui::argb (0xff111316));
                const ui::Box power { slot.x + 6, slot.getCentreY() - 5, 10, 10 };
                g.setColour (! loaded ? colours::danger : p.on ? colours::power : colours::faint);
                g.fillEllipse (power);
                g.setColour (p.on ? colours::text : colours::faint);
                g.setFont (uiFont (11));
                g.drawText (p.name, { power.getRight() + 6, slot.y, slot.w - 44, slot.h });
                const ui::Box remove { slot.getRight() - 20, slot.y + 4, 16, 16 };
                g.setColour (colours::muted);
                const auto cc = remove.getCentre();
                g.drawLine (cc.x - 3.5f, cc.y - 3.5f, cc.x + 3.5f, cc.y + 3.5f, 1.3f);
                g.drawLine (cc.x + 3.5f, cc.y - 3.5f, cc.x - 3.5f, cc.y + 3.5f, 1.3f);
                const auto pid = p.id;
                hits.push_back ({ slot, [this, pid] (const ui::Mouse&) { openPlugin (pid); } });
                hits.push_back ({ power.expanded (4), [this, pid] (const ui::Mouse&)
                {
                    if (auto* s = app.project().findPlugin (pid)) s->on = ! s->on;
                    changed (true);
                } });
                hits.push_back ({ remove, [this, pid, id] (const ui::Mouse&)
                {
                    if (app.recording()) { app.message ("Plug-ins can't be taken away while recording"); return; }
                    pluginWindows.erase (pid);
                    if (auto ch = find (id)) std::erase_if (ch->strip->plugins, [&] (const PluginSlot& s) { return s.id == pid; });
                    changed (true);
                } });
            }
            else if (i == n)
            {
                g.setColour (colours::border);
                g.drawRoundedRect (slot.reduced (0.5f), 5, 1);
                g.setColour (colours::muted);
                g.setFont (uiFont (11));
                g.drawText ("+ Add plug-in", { slot.x + 8, slot.y, slot.w - 10, slot.h });
                hits.push_back ({ slot, [this, id] (const ui::Mouse& m)
                {
                    if (! isChosen (id)) pick (id, false);
                    addPlugin (m);
                } });
            }
            else
            {
                g.setColour (colours::line);
                g.drawRoundedRect (slot.reduced (0.5f), 5, 1);
            }
            y += 28;
        }
        y += 4;
    }

    // ---- EQ (its curve)
    {
        label ("EQ", y);
        const ui::Box pill { x + w - 36, y - 1, 36, 14 };
        drawPill (g, pill, strip.eqOn);
        hits.push_back ({ pill.expanded (3), [this, id, on = ! strip.eqOn] (const ui::Mouse&)
        {
            for (auto& ch : isChosen (id) ? chosenChannels() : std::vector<Ch> { *find (id) }) ch.strip->eqOn = on;
            changed (true);
        } });
        y += 16;
        const ui::Box well { x, y, w, 54 };
        ui::drawWell (g, well, 5, ui::argb (0xff1a1d21), ui::argb (0xff111316));
        g.setColour (colours::line);
        g.fillRect (well.x + 2, well.getCentreY(), well.w - 4, 1);
        ui::PathBuilder curve;
        for (int i = 0; i <= 60; ++i)
        {
            const double hz = 20.0 * std::pow (1000.0, i / 60.0);
            const float px = well.x + 2 + (well.w - 4) * i / 60.f;
            const float py = well.getCentreY() - (float) (std::clamp (eqResponseDb (strip, hz), -18.0, 18.0) / 18.0) * (well.h / 2 - 3);
            if (i == 0) curve.moveTo ({ px, py }); else curve.lineTo ({ px, py });
        }
        g.setColour (strip.eqOn ? colours::accentLight : colours::faint);
        g.strokePath (curve, 1.6f);
        y += 62;
    }

    // ---- compressor, limiter
    {
        label ("COMP", y);
        const ui::Box compPill { x + 38, y - 1, 36, 14 };
        drawPill (g, compPill, strip.compOn);
        g.setColour (colours::muted);
        g.setFont (uiFont (9.5f, true));
        g.drawText ("LIMIT", { x + 84, y, 40, 12 });
        const ui::Box limitPill { x + w - 36, y - 1, 36, 14 };
        drawPill (g, limitPill, strip.limitOn);
        hits.push_back ({ compPill.expanded (3), [this, id, on = ! strip.compOn] (const ui::Mouse&)
        {
            for (auto& ch : isChosen (id) ? chosenChannels() : std::vector<Ch> { *find (id) }) ch.strip->compOn = on;
            changed (true);
        } });
        hits.push_back ({ limitPill.expanded (3), [this, id, on = ! strip.limitOn] (const ui::Mouse&)
        {
            for (auto& ch : isChosen (id) ? chosenChannels() : std::vector<Ch> { *find (id) }) ch.strip->limitOn = on;
            changed (true);
        } });
        y += 16;
        const ui::Box well { x, y, w, 40 };
        ui::drawWell (g, well, 5, ui::argb (0xff1a1d21), ui::argb (0xff111316));
        g.setColour (colours::textSoft);
        g.setFont (ui::monoFont (10));
        g.drawText (strip.compOn ? fmt ("%.0f dB", strip.threshold) + fmt (" · %.1f:1", strip.ratio) : std::string ("Comp off"),
                    { well.x + 7, well.y + 4, well.w - 14, 14 });
        if (strip.limitOn) g.drawText ("Lim " + fmt ("%.1f", strip.ceilingDb), { well.x + 7, well.y + 4, well.w - 14, 14 }, ui::Align::right);
        const ui::Box bar { well.x + 7, well.y + 24, well.w - 14, 6 };
        g.setColour (ui::argb (0xff0f1114));
        g.fillRoundedRect (bar, 3);
        const float red = reductions.count (id) > 0 ? reductions.at (id) : 0.f;
        const float bw = bar.w * std::clamp (-red / 12.f, 0.f, 1.f);
        g.setColour (colours::amber);
        g.fillRoundedRect ({ bar.getRight() - bw, bar.y, bw, bar.h }, 3);
        y += 48;
    }

    // ---- pan
    {
        const ui::Box k { x + 2, y, 36, 36 };
        const auto pan = PARAM (-1.0, 1.0, 0.0, false, c.pan);
        knob (g, k, "", "", pan, strip);
        g.setColour (colours::muted);
        g.setFont (uiFont (9.5f, true));
        g.drawText ("PAN", { k.getRight() + 10, y + 2, 60, 12 });
        g.setColour (colours::text);
        g.setFont (ui::monoFont (12));
        g.drawText (std::abs (strip.pan) < 0.005 ? std::string ("C") : (strip.pan < 0 ? "L " : "R ") + fmt ("%.0f", std::abs (strip.pan) * 100),
                    { k.getRight() + 10, y + 16, 60, 16 });
        y += 44;
    }

    // ---- the fader and its meter
    const float bottomArea = 26 + 8 + 18;
    {
        const ui::Box area { x, y, w, box.getBottom() - 8 - bottomArea - y };
        const ui::Box meter { area.getCentreX() - 26, area.y + 4, 14, area.h - 8 };
        const bool stereo = c.master || c.source->channels == 2;
        const float level = levels.count (id) > 0 ? levels.at (id) : 0.f;
        if (stereo)
        {
            drawMeterBar (g, { meter.x, meter.y, 6, meter.h }, level);
            drawMeterBar (g, { meter.x + 8, meter.y, 6, meter.h }, level);
        }
        else drawMeterBar (g, meter, level);
        const ui::Box track { area.getCentreX() + 6, area.y + 10, 30, area.h - 20 };
        g.setColour (ui::argb (0xff0f1114));
        g.fillRoundedRect ({ track.getCentreX() - 2, track.y, 4, track.h }, 2);
        g.setColour (colours::faint);
        g.fillRect (track.x + 4, track.getBottom() - track.h * dbToPos (0), track.w - 8, 1);
        const float capY = track.getBottom() - track.h * dbToPos (*c.gain);
        ui::drawRaised (g, { track.x, capY - 10, track.w, 20 }, 3, ui::argb (0xffb9bdc3), ui::argb (0xff2a2c30));
        g.setColour (ui::argb (0xff2a2c30));
        g.fillRect (track.x + 6, capY - 0.5f, track.w - 12, 1.5f);
        // dragging the cap: the chosen faders move by the same amount
        hits.push_back ({ track.expanded (8, 12), [this, id, track] (const ui::Mouse& m)
        {
            auto ch = find (id);
            if (! ch) return;
            dragAnchor = m.y();
            const float capY = track.getBottom() - track.h * dbToPos (*ch->gain);
            if (std::abs (m.y() - capY) > 12)
            {
                const double target = std::round (posToDb ((track.getBottom() - m.y()) / track.h) * 10) / 10;
                const double delta = target - *ch->gain;
                for (auto& o : isChosen (id) ? chosenChannels() : std::vector<Ch> { *ch }) *o.gain = std::clamp (*o.gain + delta, minDb, maxDb);
                changed (false);
            }
        }, [this, id, track] (const ui::Mouse& m)
        {
            auto ch = find (id);
            if (! ch) return;
            const float fine = m.mods.isShiftDown() ? 0.25f : 1.0f;
            const double target = std::round (posToDb (dbToPos (*ch->gain) + (dragAnchor - m.y()) / track.h * fine) * 10) / 10;
            dragAnchor = m.y();
            const double delta = target - *ch->gain;
            for (auto& o : isChosen (id) ? chosenChannels() : std::vector<Ch> { *ch }) *o.gain = std::clamp (*o.gain + delta, minDb, maxDb);
            changed (false);
        } });
        hits.back().twice = [this, id]
        {
            auto ch = find (id);
            if (! ch) return;
            const double delta = -*ch->gain;
            for (auto& o : isChosen (id) ? chosenChannels() : std::vector<Ch> { *ch }) *o.gain = std::clamp (*o.gain + delta, minDb, maxDb);
            changed (true);
        };
        y = area.getBottom();
    }
    g.setColour (colours::text);
    g.setFont (ui::monoFont (12.5f));
    g.drawText (dbText (*c.gain) + " dB", { x, y, w, 18 }, ui::Align::centred);
    y += 22;
    // ---- M, S
    {
        const float bw = c.master ? w : (w - 6) / 2;
        const ui::Box mb { x, y, bw, 26 };
        ui::drawRaised (g, mb, 5, *c.mute ? colours::amber : colours::button, colours::border);
        g.setColour (*c.mute ? colours::chrome : colours::textSoft);
        g.setFont (uiFont (12, true));
        g.drawText ("M", mb, ui::Align::centred);
        hits.push_back ({ mb, [this, id, on = ! *c.mute] (const ui::Mouse&)
        {
            for (auto& o : isChosen (id) ? chosenChannels() : std::vector<Ch> { *find (id) }) *o.mute = on;
            changed (true);
        } });
        if (! c.master)
        {
            const ui::Box sb { x + bw + 6, y, bw, 26 };
            ui::drawRaised (g, sb, 5, *c.solo ? colours::accentLight : colours::button, colours::border);
            g.setColour (*c.solo ? colours::chrome : colours::textSoft);
            g.drawText ("S", sb, ui::Align::centred);
            hits.push_back ({ sb, [this, id, on = ! *c.solo] (const ui::Mouse&)
            {
                for (auto& o : isChosen (id) ? chosenChannels() : std::vector<Ch> { *find (id) }) if (o.solo != nullptr) *o.solo = on;
                changed (true);
            } });
        }
    }
}

// A knob for one of the strip's settings (drag up / down; Shift: finer; double-click: its default)
void BigMixer::knob (ui::Painter& g, ui::Box b, const std::string& name, const std::string& value, const Param& p, const ChannelStrip& shown)
{
    auto& s = const_cast<ChannelStrip&> (shown);
    drawKnobFace (g, b, toNorm (p, p.ref (s)));
    if (! name.empty())
    {
        g.setColour (colours::muted);
        g.setFont (uiFont (10));
        g.drawText (name, { b.getCentreX() - 40, b.getBottom() + 3, 80, 12 }, ui::Align::centred);
        g.setColour (colours::text);
        g.setFont (ui::monoFont (10.5f));
        g.drawText (value, { b.getCentreX() - 40, b.getBottom() + 16, 80, 13 }, ui::Align::centred);
    }
    // which channel this knob is on: the one whose strip it shows
    std::string id;
    for (auto& c : channels()) if (c.strip == &shown) id = c.id;
    hits.push_back ({ b.expanded (4), [this, p, id] (const ui::Mouse& m)
    {
        dragAnchor = m.y();
        (void) p;
        (void) id;
    }, [this, p, id] (const ui::Mouse& m)
    {
        auto ch = find (id);
        if (! ch) return;
        const double fine = m.mods.isShiftDown() ? 0.25 : 1.0;
        const double v = fromNorm (p, toNorm (p, p.ref (*ch->strip)) + (dragAnchor - m.y()) / 150.0 * fine);
        dragAnchor = m.y();
        move (id, p, v);
    } });
    hits.back().up = [this] (const ui::Mouse&) { changed (true); };
    hits.back().twice = [this, p, id] { move (id, p, p.def); changed (true); };
}

// ------------------------------------------------------------------------------------------ the detail panel
void BigMixer::paintDetail (ui::Painter& g, ui::Box box)
{
    drawPanelCard (g, box);
    auto shownCh = find (selection.front());
    if (! shownCh) return;
    const auto id = shownCh->id;
    auto& strip = *shownCh->strip;
    const float x = box.x + 16, w = box.w - 32;
    float y = box.y + 14;
    {
        std::string names;
        for (auto& c : chosenChannels()) names += (names.empty() ? "" : ", ") + c.name;
        g.setColour (colours::text);
        g.setFont (uiFont (17, true));
        g.drawText (names, { x, y, w, 22 });
        y += 24;
        g.setFont (uiFont (11.5f));
        if (selection.size() > 1)
        {
            g.setColour (colours::accentLight);
            g.drawText (std::to_string (selection.size()) + " channels: a control moved on one of them moves them all. Shown: " + shownCh->name,
                        { x, y, w, 16 });
        }
        else
        {
            g.setColour (colours::muted);
            g.drawText (shownCh->master ? "The Mix track and listening (never the separate tracks)"
                                        : "Click another channel to show it; Shift- or Cmd-click to choose several", { x, y, w, 16 });
        }
        y += 20;
        g.setColour (colours::faint);
        g.setFont (ui::monoFont (10.5f));
        g.drawText ("Plug-ins > EQ > Compressor > Limiter > Pan > Fader", { x, y, w, 14 });
        y += 26;
    }

    // ---- the EQ graph
    {
        drawHeading (g, "EQUALISER", { x, y, 140, 14 });
        const ui::Box pill { x + w - 40, y - 1, 40, 16 };
        drawPill (g, pill, strip.eqOn);
        hits.push_back ({ pill.expanded (3), [this, id, on = ! strip.eqOn] (const ui::Mouse&)
        {
            for (auto& ch : isChosen (id) ? chosenChannels() : std::vector<Ch> { *find (id) }) ch.strip->eqOn = on;
            changed (true);
        } });
        y += 22;
        const ui::Box graph { x, y, w, 200 };
        ui::drawWell (g, graph, 6, ui::argb (0xff1a1d21), ui::argb (0xff111316));
        for (double hz : { 100.0, 1000.0, 10000.0 })
        {
            g.setColour (ui::argb (0xff2c3035));
            g.fillRect (hzToX (hz, graph), graph.y + 2, 1, graph.h - 4);
            g.setColour (colours::faint);
            g.setFont (ui::monoFont (9));
            g.drawText (hzText (hz), { hzToX (hz, graph) + 3, graph.getBottom() - 14, 40, 12 });
        }
        for (double db : { -12.0, -6.0, 0.0, 6.0, 12.0 })
        {
            g.setColour (db == 0 ? colours::line : ui::argb (0xff24282c));
            g.fillRect (graph.x + 2, dbToY (db, graph), graph.w - 4, 1);
        }
        // the sound's spectrum, behind (-90 .. 0 dB from the bottom up)
        if (waveLive && analysed == id)
        {
            const auto& f = spectrum.frequencies();
            const auto& l = spectrum.levelsDb();
            ui::PathBuilder area;
            area.moveTo ({ graph.x + 1, graph.getBottom() - 1 });
            for (size_t i = 0; i < f.size() && i < l.size(); ++i)
            {
                const float py = graph.getBottom() - 1 - (graph.h - 4) * std::clamp ((l[i] + 90.f) / 90.f, 0.f, 1.f);
                area.lineTo ({ hzToX (f[i], graph), py });
            }
            area.lineTo ({ graph.getRight() - 1, graph.getBottom() - 1 });
            area.close();
            g.setColour (colours::accent.withAlpha (0.16f));
            g.fillPath (area);
        }
        ui::PathBuilder curve;
        for (int i = 0; i <= 160; ++i)
        {
            const float px = graph.x + graph.w * i / 160.f;
            const double hz = xToHz (px, graph);
            const auto py = dbToY (eqResponseDb (strip, hz), graph);
            if (i == 0) curve.moveTo ({ px, py }); else curve.lineTo ({ px, py });
        }
        g.setColour (strip.eqOn ? colours::accentLight : colours::faint);
        g.strokePath (curve, 2.2f);
        // the seven points: dragged sideways (frequency) and up / down (gain); the wheel on a bell or shelf: its Q
        struct Pt { const char* tag; Param hz; std::optional<Param> db, q; bool on; };
        const Param hpf = PARAM (16.0, 2000.0, 80.0, true, c.hpfHz), lpf = PARAM (500.0, 20000.0, 16000.0, true, c.lpfHz);
        const std::vector<Pt> pts {
            { "HP", hpf, std::nullopt, std::nullopt, strip.hpfOn },
            { "L", PARAM (20.0, 800.0, 100.0, true, c.low.hz), PARAM (-18.0, 18.0, 0.0, false, c.low.db), PARAM (0.3, 4.0, 0.71, true, c.low.q), true },
            { "1", PARAM (40.0, 4000.0, 250.0, true, c.bands[0].hz), PARAM (-18.0, 18.0, 0.0, false, c.bands[0].db), PARAM (0.3, 8.0, 1.0, true, c.bands[0].q), true },
            { "2", PARAM (40.0, 4000.0, 1000.0, true, c.bands[1].hz), PARAM (-18.0, 18.0, 0.0, false, c.bands[1].db), PARAM (0.3, 8.0, 1.0, true, c.bands[1].q), true },
            { "3", PARAM (400.0, 18000.0, 4000.0, true, c.bands[2].hz), PARAM (-18.0, 18.0, 0.0, false, c.bands[2].db), PARAM (0.3, 8.0, 1.0, true, c.bands[2].q), true },
            { "H", PARAM (1000.0, 20000.0, 8000.0, true, c.high.hz), PARAM (-18.0, 18.0, 0.0, false, c.high.db), PARAM (0.3, 4.0, 0.71, true, c.high.q), true },
            { "LP", lpf, std::nullopt, std::nullopt, strip.lpfOn } };
        for (const auto& pt : pts)
        {
            const double hz = pt.hz.ref (strip);
            const double db = pt.db ? pt.db->ref (strip) : 0.0;
            const ui::Point at { hzToX (hz, graph), pt.db ? dbToY (db, graph) : graph.getCentreY() };
            const ui::Box dot { at.x - 9, at.y - 9, 18, 18 };
            g.setColour (ui::argb (0xff282b30));
            g.fillEllipse (dot);
            g.setColour (pt.on && strip.eqOn ? colours::accentLight : colours::faint);
            g.drawEllipse (dot.reduced (1), 2);
            g.setFont (uiFont (8.5f, true));
            g.drawText (pt.tag, dot, ui::Align::centred);
            const auto hzP = pt.hz;
            const auto dbP = pt.db;
            const auto qP = pt.q;
            Hit h { dot.expanded (3), [this] (const ui::Mouse& m) { dragAnchor = m.y(); },
                    [this, id, hzP, dbP, graph] (const ui::Mouse& m)
                    {
                        move (id, hzP, xToHz (m.x(), graph));
                        if (dbP) move (id, *dbP, std::round (yToDb (m.y(), graph) * 10) / 10);
                    },
                    [this] (const ui::Mouse&) { changed (true); } };
            if (qP) h.wheel = [this, id, qP] (float dy)
            {
                auto ch = find (id);
                if (ch) move (id, *qP, qP->ref (*ch->strip) * std::pow (1.1, dy / 8.0));
            };
            h.twice = [this, id, hzP, dbP]
            {
                if (dbP) move (id, *dbP, 0.0);
                else move (id, hzP, hzP.def);
                changed (true);
            };
            hits.push_back (h);
        }
        y += 208;
        // the table: each point's numbers; the filters' cells switch them on / off
        const float cw = (w - 6 * 4) / 7;
        for (size_t i = 0; i < pts.size(); ++i)
        {
            const auto& pt = pts[i];
            const ui::Box cell { x + i * (cw + 4), y, cw, 50 };
            ui::drawWell (g, cell, 5, ui::argb (0xff1a1d21), ui::argb (0xff111316));
            static const char* names[] = { "High-pass", "Low", "Bell 1", "Bell 2", "Bell 3", "High", "Low-pass" };
            g.setColour (pt.on ? colours::text : colours::faint);
            g.setFont (uiFont (10, true));
            g.drawText (names[i], { cell.x, cell.y + 4, cell.w, 13 }, ui::Align::centred);
            g.setFont (ui::monoFont (10));
            g.setColour (pt.on ? colours::textSoft : colours::faint);
            g.drawText (pt.on ? hzText (pt.hz.ref (strip)) + " Hz" : std::string ("off"), { cell.x, cell.y + 18, cell.w, 13 }, ui::Align::centred);
            g.setColour (colours::muted);
            const std::string third = pt.db ? fmt ("%+.1f dB", pt.db->ref (strip)) + (pt.q ? fmt (" Q%.1f", pt.q->ref (strip)) : std::string())
                                            : (pt.on ? "12 dB/oct" : "click: on");
            g.setFont (ui::monoFont (pt.q ? 8.5f : 9.5f));
            g.drawText (third, { cell.x, cell.y + 33, cell.w, 12 }, ui::Align::centred);
            if (! pt.db)
            {
                const bool high = i == 0;
                hits.push_back ({ cell, [this, id, high, on = ! pt.on] (const ui::Mouse&)
                {
                    for (auto& ch : isChosen (id) ? chosenChannels() : std::vector<Ch> { *find (id) })
                    {
                        (high ? ch.strip->hpfOn : ch.strip->lpfOn) = on;
                        if (on) ch.strip->eqOn = true;
                    }
                    changed (true);
                } });
            }
        }
        y += 66;
    }

    // ---- compressor and limiter
    {
        drawHeading (g, "COMPRESSOR", { x, y, 140, 14 });
        const ui::Box pill { x + w - 166, y - 1, 40, 16 };
        drawPill (g, pill, strip.compOn);
        hits.push_back ({ pill.expanded (3), [this, id, on = ! strip.compOn] (const ui::Mouse&)
        {
            for (auto& ch : isChosen (id) ? chosenChannels() : std::vector<Ch> { *find (id) }) ch.strip->compOn = on;
            changed (true);
        } });
        drawHeading (g, "LIMITER", { x + w - 116, y, 80, 14 });
        const ui::Box lpill { x + w - 40, y - 1, 40, 16 };
        drawPill (g, lpill, strip.limitOn);
        hits.push_back ({ lpill.expanded (3), [this, id, on = ! strip.limitOn] (const ui::Mouse&)
        {
            for (auto& ch : isChosen (id) ? chosenChannels() : std::vector<Ch> { *find (id) }) ch.strip->limitOn = on;
            changed (true);
        } });
        y += 24;
        // the curve: output level for a steady input (-60..0 dB)
        const ui::Box tf { x, y, 150, 150 };
        ui::drawWell (g, tf, 6, ui::argb (0xff1a1d21), ui::argb (0xff111316));
        auto toX = [&] (double db) { return tf.x + 4 + (tf.w - 8) * (float) ((db + 60) / 60); };
        auto toY = [&] (double db) { return tf.getBottom() - 4 - (tf.h - 8) * (float) ((std::clamp (db, -60.0, 0.0) + 60) / 60); };
        g.setColour (colours::line);
        g.drawLine (toX (-60), toY (-60), toX (0), toY (0), 1);
        ui::PathBuilder tcurve;
        for (int i = 0; i <= 60; ++i)
        {
            const double in = -60.0 + i;
            const double out = (in <= strip.threshold ? in : strip.threshold + (in - strip.threshold) / strip.ratio) + strip.makeupDb;
            const ui::Point p { toX (in), toY (strip.limitOn ? std::min (out, strip.ceilingDb) : out) };
            if (i == 0) tcurve.moveTo (p); else tcurve.lineTo (p);
        }
        g.setColour (strip.compOn ? colours::accentLight : colours::faint);
        g.strokePath (tcurve, 2);
        // moving: what it hears now (a dot on the curve, a line up to it) and how much it turns down (a bar at the
        // right, from the top: 0..24 dB)
        if (strip.compOn && analysed == id)
        {
            const float red = reductions.count (id) > 0 ? reductions.at (id) : 0.f;
            const ui::Box bar { tf.getRight() - 10, tf.y + 4, 6, tf.h - 8 };
            g.setColour (ui::argb (0xff0f1114));
            g.fillRoundedRect (bar, 3);
            g.setColour (colours::amber);
            g.fillRoundedRect ({ bar.x, bar.y, bar.w, bar.h * std::clamp (-red / 24.f, 0.f, 1.f) }, 3);
            if (compIn > -60)
            {
                const double in = std::min (0.0, (double) compIn);
                const double out = (in <= strip.threshold ? in : strip.threshold + (in - strip.threshold) / strip.ratio) + strip.makeupDb;
                const ui::Point at { toX (in), toY (strip.limitOn ? std::min (out, strip.ceilingDb) : out) };
                g.setColour (colours::text.withAlpha (0.35f));
                g.fillRect (at.x - 0.5f, at.y, 1, tf.getBottom() - 4 - at.y);
                g.setColour (in > strip.threshold ? colours::amber : colours::text);
                g.fillEllipse ({ at.x - 5, at.y - 5, 10, 10 });
            }
        }
        // the knobs
        const float kx = tf.getRight() + 18, colW = 74;
        struct K { const char* name; Param p; std::string value; };
        const std::vector<K> knobs {
            { "Threshold", PARAM (-60.0, 0.0, -18.0, false, c.threshold), fmt ("%.1f dB", strip.threshold) },
            { "Ratio", PARAM (1.0, 20.0, 3.0, true, c.ratio), fmt ("%.1f:1", strip.ratio) },
            { "Attack", PARAM (0.05, 100.0, 10.0, true, c.attackMs), fmt (strip.attackMs < 1 ? "%.2f ms" : "%.1f ms", strip.attackMs) },
            { "Release", PARAM (20.0, 2000.0, 150.0, true, c.releaseMs), fmt ("%.0f ms", strip.releaseMs) },
            { "Make-up", PARAM (0.0, 24.0, 0.0, false, c.makeupDb), fmt ("+%.1f dB", strip.makeupDb) } };
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            const float cx = kx + (float) (i % 3) * colW, cy = y + (float) (i / 3) * 80;
            knob (g, { cx + colW / 2 - 17, cy, 34, 34 }, knobs[i].name, knobs[i].value, knobs[i].p, strip);
        }
        {
            const float cx = kx + 2 * colW, cy = y + 80;
            const float red = reductions.count (id) > 0 ? reductions.at (id) : 0.f;
            g.setColour (colours::muted);
            g.setFont (uiFont (10));
            g.drawText ("Reduction", { cx, cy + 6, colW, 12 }, ui::Align::centred);
            g.setColour (colours::amber);
            g.setFont (ui::monoFont (13));
            g.drawText (red < -0.05f ? fmt ("%.1f dB", red) : std::string ("0.0 dB"), { cx, cy + 22, colW, 16 }, ui::Align::centred);
        }
        // the limiter's ceiling, at the right
        const float lx = x + w - 74;
        knob (g, { lx + 20, y + 30, 34, 34 }, "Ceiling", fmt ("%.1f dB", strip.ceilingDb), PARAM (-12.0, 0.0, -1.0, false, c.ceilingDb), strip);
        y += 172;
    }

    // ---- its sound: the last 3 s (after its chain; the Master: what monitoring plays)
    {
        drawHeading (g, "SOUND", { x, y, 80, 14 });
        g.setColour (colours::faint);
        g.setFont (uiFont (10.5f));
        g.drawText (shownCh->master ? "the last 3 s, after the Master (with monitoring on; else the mix before it)"
                                    : "the last 3 s, after its channel", { x + 64, y, w - 64, 14 });
        y += 20;
        const ui::Box well { x, y, w, std::max (40.f, std::min (120.f, box.getBottom() - 14 - y)) };
        ui::drawWell (g, well, 6, ui::argb (0xff111214), colours::line);
        const float mid = well.getCentreY(), half = well.h / 2 - 3;
        g.setColour (colours::line);
        g.fillRect (well.x + 2, mid, well.w - 4, 1);
        if (waveLive && analysed == id && ! waveLow.empty())
        {
            const float colW = (well.w - 4) / (float) waveLow.size();
            g.setColour (colours::meterLow);
            for (size_t i = 0; i < waveLow.size(); ++i)
            {
                const float y0 = mid - std::clamp (waveHigh[i], -1.f, 1.f) * half, y1 = mid - std::clamp (waveLow[i], -1.f, 1.f) * half;
                g.fillRect (well.x + 2 + i * colW, y0, std::max (1.f, colW), std::max (1.f, y1 - y0));
            }
        }
        else
        {
            g.setColour (colours::faint);
            g.setFont (uiFont (11));
            g.drawText ("No sound", well, ui::Align::centred);
        }
    }
}

// ------------------------------------------------------------------------------------------ the mouse
void BigMixer::mouseDown (const ui::Mouse& m)
{
    held = -1;
    for (int i = (int) hits.size() - 1; i >= 0; --i)
        if (hits[(size_t) i].box.contains (m.position))
        {
            held = i;
            heldHit = hits[(size_t) i];
            if (heldHit->down) heldHit->down (m);
            return;
        }
    heldHit.reset();
}

void BigMixer::mouseDrag (const ui::Mouse& m)
{
    if (heldHit && heldHit->drag) heldHit->drag (m);
}

void BigMixer::mouseUp (const ui::Mouse& m)
{
    if (heldHit && heldHit->up) heldHit->up (m);
    else if (heldHit && heldHit->drag && m.mouseWasDragged()) changed (true);
    heldHit.reset();
    held = -1;
}

void BigMixer::mouseDoubleClick (const ui::Mouse& m)
{
    for (int i = (int) hits.size() - 1; i >= 0; --i)
        if (hits[(size_t) i].box.contains (m.position))
        {
            if (hits[(size_t) i].twice) hits[(size_t) i].twice();
            return;
        }
}

void BigMixer::mouseWheelMove (const ui::Mouse& m)
{
    for (int i = (int) hits.size() - 1; i >= 0; --i)
        if (hits[(size_t) i].box.contains (m.position) && hits[(size_t) i].wheel)
        {
            hits[(size_t) i].wheel (m.wheelY);
            return;
        }
    // the strips, sideways
    scrollX -= std::abs (m.wheelX) > std::abs (m.wheelY) ? m.wheelX : m.wheelY;
    repaint();
}

// ------------------------------------------------------------------------------------------ plug-ins
void BigMixer::addPlugin (const ui::Mouse& mouse)
{
    if (app.recording()) { app.message ("Plug-ins can't be added while recording"); return; }
    const auto& catalog = audioUnitCatalog();
    ui::PopupMenu m;
    std::string targets;
    for (auto& c : chosenChannels()) targets += (targets.empty() ? "" : ", ") + c.name;
    m.addSectionHeader ("Add to " + targets);
    std::map<std::string, ui::PopupMenu> byMaker;
    std::vector<std::string> makers;
    for (const auto& p : catalog.usable)
    {
        const auto maker = p.maker.empty() ? std::string ("Other") : p.maker;
        if (byMaker.count (maker) == 0) makers.push_back (maker);
        byMaker[maker].addItem (p.name, [this, p]
        {
            auto targets = chosenChannels();
            for (auto& c : targets)
            {
                if ((int) c.strip->plugins.size() >= maxPlugins) continue;
                PluginSlot s;
                s.id = app.project().newId ('p');
                s.identifier = p.identifier;
                s.name = p.fullName();
                c.strip->plugins.push_back (s);
            }
            changed (true);
        });
    }
    for (const auto& maker : makers) m.addSubMenu (maker, byMaker[maker]);
    if (catalog.usable.empty()) m.addItem ("No Audio Unit effects installed", [] {}, false);
    m.addSeparator();
    m.addItem ("Look for new plug-ins", [this] { audioUnitCatalog (true); app.message ("The list of plug-ins was read again"); });
    m.showAtMouse (*this, mouse);
}

void BigMixer::openPlugin (const std::string& slotId)
{
    auto* slot = app.project().findPlugin (slotId);
    if (slot == nullptr) return;
    auto* effect = app.engine().plugin (slotId);
    auto* hosted = effect != nullptr ? hostedPluginOf (*effect) : nullptr;
    if (hosted == nullptr)
    {
        const auto why = app.engine().problem (slotId);
        app.message (slot->name + " isn't loaded" + (why.empty() ? std::string() : ": " + why));
        return;
    }
    if (auto it = pluginWindows.find (slotId); it != pluginWindows.end())
    {
        it->second.window->setVisible (true);
        it->second.window->toFront();
        return;
    }
    PluginWindow pw;
    pw.view = std::make_unique<PluginView> (*hosted);
    ui::WindowSpec spec;
    spec.title = slot->name;
    spec.width = std::max (200.f, pw.view->getWidth());
    spec.height = std::max (80.f, pw.view->getHeight());
    spec.utility = true;
    pw.window = std::make_unique<ui::Window> (*pw.view, spec);
    // (gone after this click is handled: the window is still in its own callback)
    pw.window->onClose = [this, slotId] { ui::callAsync (ui::ifAlive (alive, [this, slotId] { pluginWindows.erase (slotId); })); };
    pw.view->onSizeChanged = [w = pw.window.get(), v = pw.view.get()] { w->setContentSize (v->getWidth(), v->getHeight()); };
    pw.window->setVisible (true);
    pw.window->toFront();
    pluginWindows[slotId] = std::move (pw);
}

void BigMixer::closePlugins() { pluginWindows.clear(); }

// ------------------------------------------------------------------------------------------ its window
void BigMixerWindow::open (const std::string& channelId)
{
    mixer.choose (channelId);
    if (window == nullptr)
    {
        ui::WindowSpec spec;
        spec.title = "Mixer \xC2\xB7 Whole project";
        spec.width = 1400;
        spec.height = 860;
        spec.minWidth = 960;
        spec.minHeight = 700;
        spec.resizable = true;
        mixer.setSize (spec.width, spec.height);
        window = std::make_unique<ui::Window> (mixer, spec);
        window->onClose = [this] { window->setVisible (false); mixer.closePlugins(); };
        window->centre();
    }
    window->setVisible (true);
    window->toFront();
}
} // namespace wuvi
