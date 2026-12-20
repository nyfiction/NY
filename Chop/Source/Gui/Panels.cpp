#include "Panels.h"
#include "Platform.h"
#include "../Text.h"
#include <algorithm>
#include <cmath>

namespace sc::gui
{
namespace
{
    std::string percentText (float v) { return std::to_string ((int) std::lround (v * 100.0f)) + " %"; }
    std::string signedText (int t) { return t == 0 ? std::string ("0") : (t > 0 ? std::string ("+") : std::string (look::minus())) + std::to_string (std::abs (t)); }
}

// --- Effects ---
EffectsPanel::EffectsPanel (Player& p) : player (p)
{
    const char* tips[knobCount] {
        "Reverb: a plate-like room made for guitar (20 ms pre-delay, about 2 s, its lows and highs cut so it stays clear). "
        "How much of it you hear.",
        "Drive: from warm overdrive to distortion. The level is kept about the same: it adds grit, not loudness.",
        "Chorus: a slow, wide stereo chorus; deeper and more of it as you turn it up.",
        "Delay: ping-pong echoes (375 ms, left then right), darker each time; more echoes and louder as you turn it up.",
        "Tone: Drive's treble (works with Drive on). Left darker and smoother, right brighter; the middle is Drive's own sound." };
    for (int e = 0; e < knobCount; ++e)
    {
        auto& k = knobs[(size_t) e];
        const auto id = idOf (e);
        k.setHandlesMouseEvents (true);
        k.bipolar = e == tone;
        k.setTip (tips[e]);
        k.onDragStart = [this, id] { player.beginEdit (id); };
        k.onDragEnd = [this, id] { player.endEdit (id); };
        k.onChange = [this, id] (float v) { player.setNormal (id, v); repaint(); };
        k.onReset = [this, id, e]
        {
            player.beginEdit (id);
            player.setNormal (id, e == tone ? 0.5f : 0.0f);
            player.endEdit (id);
        };
        add (k);
    }
    tick();
}

void EffectsPanel::tick()
{
    bool changed = false;
    for (int e = 0; e < knobCount; ++e)
    {
        const float v = player.param (idOf (e));
        knobs[(size_t) e].setValue (player.normal (idOf (e)));
        if (v != shown[(size_t) e])
        {
            shown[(size_t) e] = v;
            changed = true;
        }
    }
    const bool driveOn = player.param (params::fxDrive) > 0.0f;
    if (knobs[(size_t) tone].active() != driveOn)
    {
        knobs[(size_t) tone].setActive (driveOn);
        changed = true;
    }
    if (changed)
        repaint();
}

void EffectsPanel::draw (Canvas& g)
{
    for (int e = 0; e < knobCount; ++e)   // the knobs as the parameters are now (also for a snapshot: no timer between)
        knobs[(size_t) e].setValue (player.normal (idOf (e)));
    knobs[(size_t) tone].setActive (player.param (params::fxDrive) > 0.0f);
    look::module (g, area(), metal::place::effects);
    look::title (g, "Effects", { 12, 6, 120, 18 });
    const char* names[knobCount] { "REVERB", "DRIVE", "CHORUS", "DELAY", "TONE" };
    for (int e = 0; e < knobCount; ++e)
    {
        const float v = player.param (idOf (e));
        bool on = v > 0.0f;
        std::string text = on ? percentText (v) : std::string ("off");
        if (e == tone)
        {
            on = player.param (params::fxDrive) > 0.0f;
            text = signedText ((int) std::lround (v * 100.0f) - 50);
        }
        g.colour (on ? look::accent : look::dimText);
        g.text (names[e], nameAreas[(size_t) e], Type::strong (10.0f), Align::centre);
        g.text (text, valueAreas[(size_t) e], Type::mono (10.0f), Align::centre);
    }
}

void EffectsPanel::resized()
{
    static constexpr int order[knobCount] { Effects::drive, tone, Effects::chorus, Effects::delay, Effects::reverb };
    auto r = area().inset (6, 6);
    r.cutTop (20);
    const float w = std::floor (r.w / (float) knobCount);
    for (int i = 0; i < knobCount; ++i)
    {
        const int e = order[i];
        auto col = i == knobCount - 1 ? r : r.cutLeft (w);
        nameAreas[(size_t) e] = col.cutTop (14);
        valueAreas[(size_t) e] = col.cutBottom (14);
        const float size = std::floor (std::min (col.w - 4, col.h - 2));
        knobs[(size_t) e].place (col.centred (size, size));
    }
}

// --- Volume ---
VolumePanel::VolumePanel (Player& p) : player (p)
{
    limiterButton.fillOn = look::accent;
    limiterButton.textOn = look::onAccent;
    limiterButton.setTip ("Brickwall limiter at the Volume's level: the output never goes above it "
                          "(at -2 dB: 2 dB quieter, and nothing above -2 dBFS)");
    limiterButton.onClick = [this] { player.setParam (params::limiter, player.param (params::limiter) >= 0.5f ? 0.0f : 1.0f); tick(); };
    add (limiterButton);
    slider.setHandlesMouseEvents (true);
    slider.setTip ("Output volume (every instrument and the note preview); the top is 0 dB: it never makes anything louder");
    slider.onDragStart = [this] { player.beginEdit (params::volume); };
    slider.onDragEnd = [this] { player.endEdit (params::volume); };
    slider.onChange = [this] (float v) { player.setNormal (params::volume, v); tick(); };
    slider.onReset = [this]
    {
        player.beginEdit (params::volume);
        player.setParam (params::volume, 0.0f);
        player.endEdit (params::volume);
    };
    add (slider);
    tick();
}

void VolumePanel::tick()
{
    limiterButton.setOn (player.param (params::limiter) >= 0.5f);
    slider.setValue (player.normal (params::volume));
    const float db = player.param (params::volume);
    const auto text = db <= -60.0f ? std::string ("off") : text::fixed (db, 1) + " dB";
    if (text != valueText)
    {
        valueText = text;
        repaint();
    }
    const float gain = heard.push ({ player.engine().takeLimiterReduction() }, player.heardWait).gain;
    if (gain < 0.999f)
    {
        reduction = std::min (gain, reductionHold > 0 ? reduction : 1.0f);
        reductionHold = 15;   // shown for half a second
        repaint();
    }
    else if (reductionHold > 0 && --reductionHold == 0)
    {
        reduction = 1.0f;
        repaint();
    }
}

void VolumePanel::draw (Canvas& g)
{
    limiterButton.setOn (player.param (params::limiter) >= 0.5f);
    slider.setValue (player.normal (params::volume));
    const auto r = area();
    look::smallModule (g, r, metal::place::volume);
    g.colour (look::text);
    g.text ("VOLUME", { 8.0f, 6.0f, r.w - 12.0f, 16.0f }, Type::strong (11.0f));
    if (limiterButton.on && reduction < 0.999f)   // the limiter working: a red bar under its button (6 dB = full width)
    {
        const auto b = limiterButton.placed();
        const float db = -20.0f * std::log10 (std::max (1.0e-3f, reduction));
        g.colour (look::record);
        g.fillRound ({ b.x, b.bottom() + 3.0f, b.w * std::min (1.0f, db / 6.0f), 3.0f }, 1.5f);
    }
    const auto s = slider.placed();
    for (const float db : { 0.0f, -6.0f, -12.0f, -24.0f })   // the scale: 0 at the top, marks at -6, -12, -24
    {
        const float pos = params::info (params::volume).toNormal (db);
        const float y = s.bottom() - 8.0f - pos * (s.h - 16.0f);
        g.colour (look::dimText);
        g.text (std::to_string ((int) db), { s.right() - 4.0f, y - 6.0f, 26.0f, 12.0f }, Type::mono (9.0f));
    }
    g.colour (look::softText);
    g.text (valueText, area().inset (8).bottomPart (14), Type::mono (10.5f), Align::centre);
}

void VolumePanel::resized()
{
    auto r = area().inset (8);
    r.cutTop (22);
    limiterButton.place (r.cutTop (24));
    r.cutTop (10);
    r.cutBottom (14);
    slider.place (r.centred (30, r.h).at (r.cx() - 15 - 10, r.y));
}

// --- Envelope ---
namespace
{
    constexpr Rgb envelopeAmber = Rgb::hex (0xffe8a33a);
    const char* const letters[] { "A", "D", "S", "R" };
    const char* const envelopeNames[] { "Attack", "Decay", "Sustain", "Release" };
    const params::Id envelopeIds[] { params::envAttack, params::envDecay, params::envSustain, params::envRelease };
}

EnvelopePanel::EnvelopePanel (Player& p) : player (p)
{
    onBox.textColour = look::text;
    onBox.setTip ("Envelope on: a key skips its take's natural attack (it starts where the sound has settled) and this "
                  "envelope shapes it: Attack, Decay to the Sustain level, Release after the key. Works with Loop.");
    onBox.onToggle = [this] (bool on) { player.setParam (params::envOn, on ? 1.0f : 0.0f); };
    add (onBox);
    std::vector<MenuItem> kits;
    for (int k = 0; k < envelopeKitCount; ++k)
        kits.push_back ({ k + 1, envelopeKits[k].name });
    kits.push_back ({ envelopeKitCount + 1, "Custom" });
    kitBox.setItems (kits);
    kitBox.setTip ("Ready-made envelopes: picking one sets the four sliders (moving a slider makes it Custom)");
    kitBox.onPick = [this] (int id)
    {
        if (id >= 1 && id <= envelopeKitCount)
            player.engine().applyEnvelopeKit (id - 1);
        tick();
    };
    kitBox.setHandlesMouseEvents (true);
    add (kitBox);
    for (int i = 0; i < 4; ++i)
    {
        auto& s = sliders[(size_t) i];
        const auto id = envelopeIds[i];
        s.setHandlesMouseEvents (true);
        s.trackColour = envelopeAmber.fade (0.8f);
        s.capColour = look::text;
        s.setTip (envelopeNames[i]);
        s.onDragStart = [this, id] { player.beginEdit (id); };
        s.onDragEnd = [this, id] { player.endEdit (id); };
        s.onChange = [this, id] (float v) { player.setNormal (id, v); player.engine().envelopeEdited(); tick(); };
        add (s);
    }
    tick();
}

bool EnvelopePanel::usable() const
{
    const auto c = player.instrumentChoice();
    return player.loop() && (c == Player::generalInstrument || c == Player::chordInstrument);   // General / Chords with Loop
}

std::string EnvelopePanel::valueText (int which) const
{
    if (which == 2)
        return std::to_string ((int) std::lround (100.0f * player.param (params::envSustain))) + "%";
    const float s = player.param (envelopeIds[which]);
    return s < 1.0f ? std::to_string ((int) std::lround (s * 1000.0f)) + "ms" : text::fixed (s, 2) + "s";
}

void EnvelopePanel::tick()
{
    kitBox.select ((int) std::lround (player.param (params::envKit)) + 1);
    const bool u = usable();
    onBox.setActive (u);
    kitBox.setActive (u);
    onBox.setOn (player.param (params::envOn) >= 0.5f);
    for (int i = 0; i < 4; ++i)
    {
        sliders[(size_t) i].setActive (u);
        sliders[(size_t) i].setValue (player.normal (envelopeIds[i]));
    }
    const auto live = heard.push ({ player.engine().envelopeLevel(), player.engine().envelopeStage() }, player.heardWait);
    const float a = player.param (params::envAttack), d = player.param (params::envDecay), s = player.param (params::envSustain),
                r = player.param (params::envRelease), level = live.level;
    const int stage = live.stage;
    auto moved = [] (float x, float y) { return std::abs (x - y) > 1.0e-6f; };
    if (moved (a, shownA) || moved (d, shownD) || moved (s, shownS) || moved (r, shownR) || stage != shownStage
        || std::abs (level - shownLevel) > 0.005f || onBox.on != shownOn || u != shownUsable)
    {
        shownA = a; shownD = d; shownS = s; shownR = r; shownStage = stage; shownLevel = level;
        shownOn = onBox.on;
        shownUsable = u;
        repaint();
    }
}

Box EnvelopePanel::curveArea() const
{
    auto r = area().inset (8.0f);
    r.cutTop (26.0f);
    r.cutLeft (4 * 30.0f + 8.0f);
    return r.toBottom (r.bottom() - 2.0f);
}

void EnvelopePanel::draw (Canvas& g)
{
    {   // the controls as the parameters are now (also for a snapshot)
        const bool u = usable();
        kitBox.select ((int) std::lround (player.param (params::envKit)) + 1);
        onBox.setOn (player.param (params::envOn) >= 0.5f);
        onBox.setActive (u);
        kitBox.setActive (u);
        for (int i = 0; i < 4; ++i)
        {
            sliders[(size_t) i].setActive (u);
            sliders[(size_t) i].setValue (player.normal (envelopeIds[i]));
        }
        shownOn = onBox.on;
        shownA = player.param (params::envAttack);
        shownD = player.param (params::envDecay);
        shownS = player.param (params::envSustain);
        shownR = player.param (params::envRelease);
    }
    look::smallModule (g, area(), metal::place::envelope);
    g.colour (look::text);
    g.text ("ENVELOPE", { 10.0f, 6.0f, 80.0f, 16.0f }, Type::strong (11.0f));
    for (int i = 0; i < 4; ++i)
    {
        const auto b = sliders[(size_t) i].placed();
        g.colour (look::dimText);
        g.text (letters[i], { b.x, b.y - 13.0f, b.w, 12.0f }, Type::strong (10.0f), Align::centre);
        g.text (valueText (i), valueAreas[(size_t) i], Type::plain (10.0f), Align::centre);
    }
    // the curve (as Mug Synth's): log time scale, a fixed sustain plateau
    const auto box = curveArea();
    g.colour (Rgb::hex (0xff0e0e0d));
    g.fillRound (box, 3.0f);
    g.colour (look::panelLine);
    g.outlineRound (box.inset (0.5f), 3.0f, 1.0f);
    const auto zone = box.inset (4.0f, 6.0f);
    auto seg = [] (float seconds) { return std::log1p (seconds / 0.005f) / std::log1p (10.0f / 0.005f); };
    const float a = seg (shownA), d = seg (shownD), rel = seg (shownR), hold = 0.35f;
    const float scale = zone.w / (a + d + hold + rel);
    const float s = std::clamp (shownS, 0.0f, 1.0f);
    const float x0 = zone.x, bottom = zone.bottom(), top = zone.y;
    const float xA = x0 + a * scale, xD = xA + d * scale, xS = xD + hold * scale, xR = xS + rel * scale;
    const float yS = bottom - s * zone.h;
    const bool on = shownOn && usable();
    const auto accent = on ? envelopeAmber : look::dimText;
    {
        Shape fill;
        fill.moveTo (x0, bottom).lineTo (xA, top).lineTo (xD, yS).lineTo (xS, yS).lineTo (xR, bottom).close();
        g.colour (accent.withAlpha (0.12f));
        g.fill (fill);
        Shape shape;
        shape.moveTo (x0, bottom).lineTo (xA, top).lineTo (xD, yS).lineTo (xS, yS).lineTo (xR, bottom);
        g.colour (accent.withAlpha (0.85f));
        g.stroke (shape, 1.4f, true);
    }
    if (on && shownStage >= 0)   // the newest sounding key: a dot at its stage and level
    {
        const float level = std::clamp (shownLevel, 0.0f, 1.0f);
        float x = x0;
        switch (shownStage)
        {
            case 0: x = x0 + (xA - x0) * level; break;
            case 1: x = xA + (xD - xA) * (s < 1.0f ? std::clamp ((1.0f - level) / (1.0f - s), 0.0f, 1.0f) : 1.0f); break;
            case 2: x = 0.5f * (xD + xS); break;
            default: x = xS + (xR - xS) * (s > 0.0f ? std::clamp (1.0f - level / s, 0.0f, 1.0f) : 1.0f); break;
        }
        const float y = bottom - level * zone.h;
        g.colour (accent.withAlpha (0.3f));
        g.fillEllipse ({ x - 5.5f, y - 5.5f, 11.0f, 11.0f });
        g.colour (Rgb { 1, 1, 1, 1 });
        g.fillEllipse ({ x - 2.5f, y - 2.5f, 5.0f, 5.0f });
    }
    if (! usable())   // why it is greyed (inside the curve's box)
    {
        g.colour (look::dimText);
        g.text (player.loop() ? "General / Chords only" : "works with Loop", curveArea().inset (4.0f).top (16.0f), Type::plain (10.0f), Align::centre);
    }
}

void EnvelopePanel::resized()
{
    auto r = area().inset (8);
    auto header = r.cutTop (20);
    kitBox.place (header.cutRight (84));
    header.cutRight (4);
    onBox.place (header.cutRight (46));
    r.cutTop (6);
    auto left = r.cutLeft (4 * 30);
    for (int i = 0; i < 4; ++i)
    {
        auto col = left.cutLeft (30);
        valueAreas[(size_t) i] = col.cutBottom (14);
        col.cutTop (12);   // the letter
        sliders[(size_t) i].place (col);
    }
}

// --- Keys & Aftertouch ---
PressureMonitor::Live PressureMonitor::read() const
{
    Live l;
    l.count = player.e().keyViews (l.keys.data(), (int) l.keys.size());
    std::sort (l.keys.begin(), l.keys.begin() + l.count, [] (const auto& a, const auto& b) { return a.key < b.key; });   // lowest left
    return l;
}

void PressureMonitor::tick()
{
    const auto& [now, n] = heard.push (read(), player.heardWait);
    const int columns = player.instrumentChoice() == Player::generalInstrument && player.polyphonic() ? Player::polyphonicVoices : 1;
    const int shownNow = player.instrumentChoice() == Player::bassInstrument ? -2 : player.kind();
    bool changed = n != count || columns != shownColumns || shownNow != shownKind;
    shownColumns = columns;
    shownKind = shownNow;
    for (int i = 0; i < n && ! changed; ++i)
        changed = now[(size_t) i].key != keys[(size_t) i].key || std::abs (now[(size_t) i].pressure - keys[(size_t) i].pressure) > 0.003f
               || now[(size_t) i].held != keys[(size_t) i].held || now[(size_t) i].tag != keys[(size_t) i].tag
               || std::abs (now[(size_t) i].vibratoCents - keys[(size_t) i].vibratoCents) > 0.5f;
    if (changed)
    {
        keys = now;
        count = n;
        repaint();
    }
}

void PressureMonitor::draw (Canvas& g)
{
    if (player.heardWait <= 0.0)   // as it is now (also for a snapshot, with no timer between)
    {
        const auto l = read();
        keys = l.keys;
        count = l.count;
    }
    const auto r = area();
    look::smallModule (g, r, metal::place::keys);
    const Box head { 10.0f, 4.0f, r.w - 20.0f, 22.0f };
    g.colour (look::text);
    g.text ("KEYS & AFTERTOUCH", head, Type::strong (11.0f));
    const auto instrument = player.instrumentChoice();
    const bool dynamic = player.kind() == Player::dynamicPlay;
    g.colour (look::dimText);
    g.text (instrument == Player::bassInstrument ? "Bass: played vibrato"
            : instrument == Player::chordInstrument ? "Chords: played vibrato"
            : instrument == Player::drumInstrument ? "no aftertouch in Drums"
            : dynamic ? "Dynamic" : "no aftertouch in this Play", head, Type::plain (10.0f), Align::right);

    const int columns = instrument == Player::generalInstrument && player.polyphonic() ? Player::polyphonicVoices : 1;
    const float left = 30.0f, right = r.w - 8.0f;
    const float barTop = 44.0f, barBottom = r.h - 22.0f, barH = barBottom - barTop;
    const float colW = (right - left) / (float) columns;
    const float barW = columns == 1 ? std::min (90.0f, colW * 0.4f) : std::min (18.0f, colW * 0.55f);   // 0.32.0: one key: wide
    for (const auto& [level, label] : { std::pair<float, const char*> { 0.10f, "10" }, std::pair<float, const char*> { 0.60f, "60" } })
    {
        const float y = barBottom - barH * level;
        g.colour (look::dimText.withAlpha (0.5f));
        g.dashedLine (left - 2.0f, y, right, y, 1.0f, 3.0f, 3.0f);
        g.colour (look::dimText);
        g.text (label, { 4.0f, y - 6.0f, 22.0f, 12.0f }, Type::plain (9.0f), Align::right);
    }
    for (int c = 0; c < columns; ++c)
    {
        const float x = left + colW * (float) c + 0.5f * (colW - barW);
        g.colour (look::meterTrack);
        g.fillRound ({ x, barTop, barW, barH }, 3.0f);
        if (c >= count)
            continue;
        const auto& k = keys[(size_t) c];
        const float p = std::clamp (k.pressure, 0.0f, 1.0f);
        if (p > 0.002f)
        {
            g.colour (k.held ? look::meterAmber : look::meterReleased);
            g.fillRound ({ x, barBottom - barH * p, barW, barH * p }, 3.0f);
        }
        g.colour (k.held ? look::text : look::dimText);
        g.text (noteName (k.key).text(), { left + colW * (float) c, barBottom + 3.0f, colW, 14.0f }, Type::strong (10.0f), Align::centre);
        std::string take = "?";
        Rgb colour = look::dimText;
        if (k.tag >= 0 && k.tag < (int) std::size (allKinds))
        {
            const std::string kind (allKinds[k.tag]);
            take = kind == "long" ? "L" : kind == "vibrato" ? "V" : look::upper (kind.substr (0, 1));
            colour = kind == "long" ? look::labelColour (Label::plain) : kind == "vibrato" ? look::labelColour (Label::vibrato) : look::dimText;
        }
        if (k.vibratoCents > 1.0f)
            take += "~";
        g.colour (k.held ? colour : colour.withAlpha (0.5f));
        g.text (take, { left + colW * (float) c, barTop - 16.0f, colW, 14.0f }, Type::plain (10.0f), Align::centre);
    }
}

// --- the mini keyboard ---
void MiniKeyboard::setLowestC (int key)
{
    lowest = std::clamp (key - ((key % 12) + 12) % 12, 0, 127 - 36);
    repaint();
}

void MiniKeyboard::tick()
{
    Live now;
    for (int k = 0; k < 128; ++k)
        now.down[(size_t) k] = player.e().keyDown (k);
    const auto& keysNow = heard.push (now, player.heardWait).down;
    bool changed = false;
    for (int i = 0; i < 36; ++i)
    {
        const bool down = keysNow[(size_t) (lowest + i)];
        changed = changed || down != shown[(size_t) i];
        shown[(size_t) i] = down;
    }
    if (changed)
        repaint();
}

int MiniKeyboard::keyAt (float x, float y) const
{
    auto r = area();
    r.cutBottom (12.0f);
    const auto keys = r.inset (2.0f);
    if (keys.w <= 0 || x < keys.x || x >= keys.right() || y < keys.y || y >= keys.bottom())
        return -1;
    const float whiteW = keys.w / 21.0f;
    static const int whiteSteps[] { 0, 2, 4, 5, 7, 9, 11 };
    static const int blackSteps[] { 1, 3, 6, 8, 10 };
    static const int blackAfter[] { 0, 1, 3, 4, 5 };
    if (y < keys.y + keys.h * 0.58f)   // the black keys first: they lie over the white ones
        for (int o = 0; o < 3; ++o)
            for (int b = 0; b < 5; ++b)
            {
                const float bx = keys.x + (float) (o * 7 + blackAfter[b] + 1) * whiteW - whiteW * 0.32f;
                if (x >= bx && x < bx + whiteW * 0.64f)
                    return lowest + o * 12 + blackSteps[b];
            }
    const int w = std::clamp ((int) ((x - keys.x) / whiteW), 0, 20);
    return lowest + (w / 7) * 12 + whiteSteps[w % 7];
}

void MiniKeyboard::mouseDown (const MouseEvent& e)
{
    release();
    clicked = keyAt (e.position.x, e.position.y);
    if (clicked >= 0 && onKey)
        onKey (clicked, true);
}

void MiniKeyboard::mouseDrag (const MouseEvent& e)
{
    const int k = keyAt (e.position.x, e.position.y);
    if (k == clicked || k < 0)
        return;
    release();
    clicked = k;
    if (onKey)
        onKey (clicked, true);
}

void MiniKeyboard::mouseUp (const MouseEvent&) { release(); }

void MiniKeyboard::release()
{
    if (clicked >= 0 && onKey)
        onKey (clicked, false);
    clicked = -1;
}

void MiniKeyboard::draw (Canvas& g)
{
    auto r = area();
    const auto labels = r.cutBottom (12.0f);
    g.colour (Rgb::hex (0xff0e0f10));
    g.fillRound (r, 5.0f);
    g.colour (look::panelLine);
    g.outlineRound (r.inset (0.5f), 5.0f, 1.0f);
    const auto keys = r.inset (2.0f);
    const float whiteW = keys.w / 21.0f;
    static const int whiteSteps[] { 0, 2, 4, 5, 7, 9, 11 };
    static const int blackSteps[] { 1, 3, 6, 8, 10 };
    static const int blackAfter[] { 0, 1, 3, 4, 5 };   // the white key each black one follows
    for (int o = 0; o < 3; ++o)
        for (int w = 0; w < 7; ++w)
        {
            const int i = o * 12 + whiteSteps[w];
            g.colour (shown[(size_t) i] ? look::accent : Rgb::hex (0xffd9d5cc));
            g.fillRound ({ keys.x + (float) (o * 7 + w) * whiteW + 0.5f, keys.y, whiteW - 1.0f, keys.h }, 1.5f);
        }
    for (int o = 0; o < 3; ++o)
        for (int b = 0; b < 5; ++b)
        {
            const int i = o * 12 + blackSteps[b];
            const float x = keys.x + (float) (o * 7 + blackAfter[b] + 1) * whiteW - whiteW * 0.32f;
            g.colour (shown[(size_t) i] ? look::accent : look::panel);
            g.fillRound ({ x, keys.y, whiteW * 0.64f, keys.h * 0.58f }, 1.5f);
        }
    g.colour (look::dimText);
    for (int o = 0; o < 3; ++o)
        g.text (noteName (lowest + 12 * o).text(), { keys.x + (float) (o * 7) * whiteW, labels.y, 7 * whiteW, 12.0f }, Type::mono (9.0f));
}

// --- the shift bars ---
void ShiftBar::draw (Canvas& g)
{
    const auto all = area();
    const int n = std::max (1, (int) entries.size());
    const float gap = 3.0f, rowH = std::min (16.0f, (all.h - gap * (float) (n - 1)) / (float) n);
    const bool named = std::any_of (entries.begin(), entries.end(), [] (const Entry& e) { return ! e.name.empty(); });
    for (int i = 0; i < n; ++i)
    {
        Box row { all.x, all.y + (float) i * (rowH + gap), all.w, rowH };
        const Entry* e = i < (int) entries.size() ? &entries[(size_t) i] : nullptr;
        if (named)
        {
            const auto nameBox = row.cutLeft (30.0f);
            if (e != nullptr)
            {
                g.colour (e->held ? look::text : look::dimText);
                g.text (e->name, nameBox, Type::mono (std::min (11.0f, rowH - 1.0f)));
            }
        }
        drawBar (g, row, e);
    }
}

void ShiftBar::drawBar (Canvas& g, Box r, const Entry* e)
{
    r = r.inset (0.5f, 0.5f);
    g.colour (look::meterTrack);
    g.fillRound (r, 3.0f);
    const float mid = r.cx(), half = r.w * 0.5f;
    const float tickH = std::min (3.0f, r.h * 0.3f);
    g.colour (look::dimText.withAlpha (0.22f));   // a fifth each way: the scale is an octave to each end
    for (float side : { -1.0f, 1.0f })
        g.fill ({ mid + side * half * 7.0f / 12.0f - 0.5f, r.bottom() - tickH, 1.0f, tickH });
    const Rgb fillColour = e != nullptr && ! e->held ? look::meterReleased : look::meterAmber;
    const int s = e != nullptr ? e->shift : 0;
    const float len = half * (float) std::min (1.0, std::abs (s) / 12.0);
    if (e != nullptr && s != 0)
    {
        const Box fill = s > 0 ? Box { mid, r.y, len, r.h } : Box { mid - len, r.y, len, r.h };
        g.colour (std::abs (s) > 12 ? fillColour.lighter (0.25f) : fillColour);
        g.fillRound (fill, 3.0f);
    }
    g.colour (look::text.withAlpha (0.75f));   // the centre line: the sample's own pitch
    g.fill ({ mid - 0.75f, r.y - 1.0f, 1.5f, r.h + 2.0f });
    if (e == nullptr || r.h < 7.0f)   // (ten bars in a small space: the fills alone)
        return;
    const std::string label = signedText (s);
    const float size = std::min (10.5f, r.h - 1.0f);
    const Type t { size, true, "Menlo" };
    const float w = 4.0f + 0.68f * size * (float) (s == 0 ? 1 : std::to_string (std::abs (s)).size() + 1);
    const bool inside = s != 0 && len >= w + 4.0f;
    Box box;
    if (s == 0)
        box = { mid + 4.0f, r.y, w, r.h };
    else if (s > 0)
        box = inside ? Box { mid + len - w - 2.0f, r.y, w, r.h } : Box { mid + len + 3.0f, r.y, w, r.h };
    else
        box = inside ? Box { mid - len + 2.0f, r.y, w, r.h } : Box { mid - len - w - 3.0f, r.y, w, r.h };
    g.colour (inside ? look::onAccent : (s == 0 ? look::dimText : fillColour));
    const bool rightAligned = s != 0 && (s > 0) == inside;
    g.text (label, box, t, rightAligned ? Align::right : Align::left);
}

// --- the empty window ---
EmptyState::EmptyState()
{
    recordButton.fillOff = look::accent;
    recordButton.textOff = look::onAccent;
    recordButton.setTip ("Record your instrument or voice (Cmd-R)");
    recordButton.onClick = [this] { if (onRecord) onRecord(); };
    recordButton.decorate = [] (Canvas& g, Box r)   // the record dot, as on the top bar's
    {
        g.colour (look::record);
        g.fillEllipse ({ 20.0f, r.cy() - 6.0f, 12.0f, 12.0f });
    };
    add (recordButton);
    openButton.setTip ("Choose a recording (WAV, AIFF, FLAC) (Cmd-O)");
    openButton.onClick = [this] { if (onOpen) onOpen(); };
    add (openButton);
    instruments.setTip ("What you are bringing in: General (any instrument or voice), Bass, Drums (one hit per key) or "
                        "Chords. Chop also guesses it from the recording and asks if its guess differs from your choice.");
    instruments.onPick = [this] (int i) { if (onInstrument) onInstrument (i); };
    add (instruments);
    links[0].name = "Nir Yaniv's audio plug-ins";
    links[0].site = "niryaniv.com";
    links[0].url = "https://niryaniv.com/audio-plugins/";
    links[1].name = "Chop for the Mac (app and Audio Unit)";
    links[1].site = "free download on GitHub";
    links[1].url = "https://github.com/nyfiction/chop-releases/releases";
    for (auto& l : links)
    {
        l.setTip (l.url);
        add (l);
        l.show (false);
    }
}

void EmptyState::Link::draw (Canvas& g)
{
    const auto b = area();
    const auto nameType = Type::plain (13.0f), siteType = Type::plain (12.0f);
    const std::string dot = "  \u00b7  ";
    const float wName = Canvas::width (name, nameType), wDot = Canvas::width (dot, siteType), wSite = Canvas::width (site, siteType);
    float x = b.cx() - (wName + wDot + wSite) * 0.5f;
    g.colour (look::accent);
    g.text (name, { x, b.y, wName + 2.0f, b.h }, nameType);
    if (isHovering())
        g.fill ({ x, b.cy() + 8.0f, wName, 1.0f });
    x += wName;
    g.colour (look::dimText);
    g.text (dot + site, { x, b.y, wDot + wSite + 2.0f, b.h }, siteType);
}

void EmptyState::Link::mouseUp (const MouseEvent& e)
{
    if (area().contains (e.position.x, e.position.y) && platform().openLink)
        platform().openLink (url);
}

void EmptyState::frame (Canvas& g, Box b, const std::string& title)
{
    g.colour (look::background);
    g.fillRound (b, 8.0f);
    g.colour (look::controlLine);
    g.outlineRound (b.inset (0.5f), 8.0f, 1.0f);
    if (title.empty())
        return;
    const auto t = look::upper (title);
    const float tw = Canvas::width (t, look::titleType()), y = b.y + 17.0f;
    g.colour (look::controlLine);   // the title sits on a rule, as the module titles do
    g.fill ({ b.x + 20.0f, y, b.cx() - tw * 0.5f - 12.0f - (b.x + 20.0f), 1.0f });
    g.fill ({ b.cx() + tw * 0.5f + 12.0f, y, b.right() - 20.0f - (b.cx() + tw * 0.5f + 12.0f), 1.0f });
    g.colour (look::dimText);
    g.text (t, { b.cx() - tw * 0.5f - 2.0f, y - 8.0f, tw + 4.0f, 16.0f }, look::titleType(), Align::centre);
}

void EmptyState::setHighlighted (bool h)
{
    if (h != highlighted)
    {
        highlighted = h;
        repaint();
    }
}

void EmptyState::draw (Canvas& g)
{
    const auto box = area();
    metal::window (g, box);
    look::module (g, box, metal::place::empty);
    const auto zone = box.inset (28.0f);   // a dashed drop zone, amber while a file is over it
    {
        Shape outline;
        outline.roundedBox (zone, 14.0f);
        g.colour (highlighted ? look::accent : look::dimText.withAlpha (0.55f));
        g.strokeDashed (outline, 1.5f, 8.0f, 7.0f);
    }
    if (highlighted)
    {
        g.colour (look::accent.withAlpha (0.06f));
        g.fillRound (zone, 14.0f);
    }
    const float cy = centreY;
    g.colour (highlighted ? look::accent : look::text);
    g.text ("Drag audio file here", { zone.x, cy - 92.0f, zone.w, 50.0f }, Type::strong (40.0f), Align::centre);
    g.colour (look::dimText);
    g.text ("or record your own", { zone.x, cy - 36.0f, zone.w, 28.0f }, Type::plain (20.0f), Align::centre);
    g.text ("WAV, AIFF or FLAC: an instrument or a voice, one note after another", { zone.x, cy + 72.0f, zone.w, 20.0f },
            Type::plain (12.0f), Align::centre);
    g.text ("INSTRUMENT", { box.cx() - 180.0f, cy + 128.0f, 360.0f, 16.0f }, look::titleType(), Align::centre);
    if (playingBox.w > 0)
    {
        frame (g, playingBox, "Playing");
        g.colour (look::dimText);
        g.wrapped ("Play from a MIDI keyboard (aftertouch, the pitch wheel and the sustain pedal work), click the small "
                   "keyboard, or type: A W S E D F T G Y H U J K O L P ; ' are the notes, Z / X the octave, C / V the "
                   "velocity, Shift an octave up. The ? beside the small keyboard shows the map.",
                   playingBox.inset (22.0f, 0.0f).fromTop (playingBox.y + 32.0f), Type::plain (12.0f), Align::centre, 1.15f);
        frame (g, moreBox, {});   // (the owner: no title on the links' frame)
    }
}

void EmptyState::resized()
{
    const auto zone = area().inset (28.0f);
    // 2.19.1, the web page: PLAYING and the links side by side at the drop zone's foot, the rest moved up to make room;
    // only where they fit (the content, as seen, spans centreY - 80 .. centreY + 180: its middle is 50 below centreY)
    constexpr float frameH = 124.0f, gap = 24.0f;
    const float frameW = std::min (480.0f, (zone.w - 3.0f * gap) * 0.5f);
    const float framesTop = zone.bottom() - gap - frameH;
    const float upper = std::floor ((zone.y + framesTop - 16.0f) * 0.5f) - 50.0f;
    const bool frames = platform().openLink && frameW >= 360.0f && upper - 86.0f >= zone.y + 12.0f;
    centreY = frames ? upper : std::floor (area().cy()) - 50.0f;   // 2.21.0 (the owner): centred in the section
    playingBox = moreBox = {};
    if (frames)
    {
        playingBox = { std::floor (zone.cx() - gap * 0.5f - frameW), framesTop, frameW, frameH };
        moreBox = { std::floor (zone.cx() + gap * 0.5f), framesTop, frameW, frameH };
        links[0].place ({ moreBox.x + 16.0f, std::floor (moreBox.cy()) - 31.0f, moreBox.w - 32.0f, 26.0f });
        links[1].place ({ moreBox.x + 16.0f, std::floor (moreBox.cy()) + 5.0f, moreBox.w - 32.0f, 26.0f });
    }
    for (auto& l : links)
        l.show (frames);
    const float cx = std::floor (area().cx()), cy = centreY;
    recordButton.place ({ cx - 150, cy + 10, 160, 44 });
    openButton.place ({ cx + 20, cy + 10, 130, 44 });
    instruments.place ({ cx - 180, cy + 148, 360, 32 });
}

// --- the progress overlay ---
void ProgressOverlay::setProgress (float p, const std::string& stageText)
{
    p = std::clamp (p, 0.0f, 1.0f);
    if (std::abs (p - progress) > 0.002f || stageText != stage)
    {
        progress = p;
        stage = stageText;
        repaint();
    }
}

void ProgressOverlay::draw (Canvas& g)
{
    const auto b = area();
    g.fillAll (Rgb { 0, 0, 0, 0.55f }, b);
    const float w = std::max (320.0f, b.w * 0.56f);
    const auto panelBox = b.centred (w, 128.0f);
    metal::shadow (g, panelBox, 9.0f);
    look::module (g, panelBox, metal::place::progress);
    auto r = panelBox.inset (24.0f, 20.0f);
    g.colour (look::text);
    g.text (titleText, r.cutTop (22.0f), Type::strong (15.0f));
    r.cutTop (6.0f);
    g.colour (look::dimText);
    auto line = r.cutTop (18.0f);
    g.text (std::to_string ((int) std::lround (progress * 100.0f)) + " %", line.cutRight (60.0f), Type::plain (12.0f), Align::right);
    g.text (stage, line, Type::plain (12.0f));
    r.cutTop (10.0f);
    const auto bar = r.cutTop (12.0f);
    g.colour (look::meterTrack);
    g.fillRound (bar, 4.0f);
    if (progress > 0.0f)
    {
        g.colour (look::meterAmber);
        g.fillRound (bar.sized (std::max (8.0f, bar.w * progress), bar.h), 4.0f);
    }
}
// --- AskCard ---
namespace
{
    constexpr float cardMargin = 24, buttonWidth = 118, buttonHeight = 30, titleHeight = 24;
    Type messageType() { return Type::plain (13.0f); }
}

AskCard::AskCard (std::string t, std::string m, const std::vector<std::string>& names, int def)
    : titleText (std::move (t)), message (std::move (m)), defaultIndex (def)
{
    setHandlesMouseEvents (true);
    for (int i = 0; i < (int) names.size(); ++i)
    {
        auto b = std::make_unique<Button> (names[(size_t) i]);
        if (i == defaultIndex)
        {
            b->fillOff = look::accent;
            b->textOff = look::onAccent;
        }
        b->onClick = [this, i] { if (onAnswer) onAnswer (i); };
        add (*b);
        buttons.push_back (std::move (b));
    }
}

float AskCard::height() const
{
    const auto n = Canvas::lines (message, width - 2 * cardMargin, messageType()).size();
    return cardMargin + titleHeight + 10 + (float) n * Canvas::lineHeight (messageType()) + 22 + buttonHeight + cardMargin;
}

void AskCard::resized()
{
    float right = getWidth() - cardMargin;
    for (int i = 0; i < (int) buttons.size(); ++i)   // the default rightmost, the rest leftwards
    {
        const int k = i == 0 ? defaultIndex : (i <= defaultIndex ? i - 1 : i);
        buttons[(size_t) k]->place ({ right - buttonWidth, getHeight() - cardMargin - buttonHeight, buttonWidth, buttonHeight });
        right -= buttonWidth + 10;
    }
}

void AskCard::draw (Canvas& g)
{
    const auto r = area();
    metal::plate (g, r, 12.0f, metal::place::card);
    auto inner = r.inset (cardMargin);
    g.colour (look::text);
    g.text (titleText, inner.cutTop (titleHeight), Type::strong (17.0f));
    inner.cutTop (10);
    g.colour (look::softText);
    g.wrapped (message, inner.toBottom (r.h - cardMargin - buttonHeight - 12), messageType());
}

bool AskCard::key (const KeyEvent& k)
{
    if (k.keyCode == KeyCode::Return && onAnswer)
    {
        onAnswer (defaultIndex);
        return true;
    }
    if (k.keyCode == KeyCode::Escape && onAnswer && ! buttons.empty())
    {
        onAnswer ((int) buttons.size() - 1 == defaultIndex ? defaultIndex : (int) buttons.size() - 1);
        return true;
    }
    return false;
}
} // namespace sc::gui
