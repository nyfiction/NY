#include "BassNotesPanel.h"
#include "../Engine/ParamIds.h"
#include <cmath>

namespace jung::window
{
namespace
{
    // The sequencer's grid (Sequencer.cpp)
    constexpr float widths[] { 308, 216, 372, 312 }, gap = 8, pad = 10;
    constexpr float row1 = 43, row2 = 82, controlH = 26, sectionH = 121, meterH = 12;
}

BassNotesPanel::BassNotesPanel (Context& c)
    : context (c),
      overlap (c, id::jungbass::overlap, { "Slides to it", "Starts a new note" }, false),
      takes (c, id::jungbass::takes, { "Held takes", "Short takes" }, false),
      octave (c, id::jungbass::octave),
      pressVib (c, id::jungbass::pressVib, "Vibrato"),
      pressBright (c, id::jungbass::pressBright, "Brightness"),
      pressLoud (c, id::jungbass::pressLoud, "Loudness"),
      wheel (c, id::jungbass::wheel, "MOD WHEEL"),
      bend (c, id::jungbass::bend, "PITCH WHEEL")
{
    for (auto* k : std::initializer_list<kit::Component*> { &overlapCaption, &overlap, &octaveCaption, &octave, &takesCaption, &takes, &pressCaption,
                                                           &pressVib, &pressBright, &pressLoud, &wheel, &bend })
        addAndMakeVisible (*k);
    overlap.getButton (0).setTooltip ("The note goes on and slides to the new key (GLIDE sets how fast); letting that key go slides back");
    overlap.getButton (1).setTooltip ("Every key plucks a new note; letting it go plucks the one still held again");
    octave.setTooltip ("Every key plays this many octaves higher or lower. At 0, E1 is a bass's low E string, as in Logic's own basses");
    takes.getButton (0).setTooltip ("A recorded bass plays its takes made for held notes (with vibrato, where it has them)");
    takes.getButton (1).setTooltip ("A recorded bass plays its short, damped takes: they end by themselves");
    pressVib.button.setTooltip ("Aftertouch adds vibrato, as a finger on the string");
    pressBright.button.setTooltip ("Aftertouch opens the filter and lifts the high mids");
    pressLoud.button.setTooltip ("Aftertouch makes the note louder, up to 6 dB");
    wheel.box.setTooltip ("What the mod wheel adds; with aftertouch on the same thing the stronger of the two counts");
    bend.box.setTooltip ("Pitch wheel: how far it bends the bass, up and down");
    wheel.captionInset = bend.captionInset = 1.0f;
    refresh();
}

bool BassNotesPanel::isRecorded (int key) const
{
    const int pitch = key + id::jungbass::keyToPitch + 12 * shownOctave;
    return pitch >= 0 && pitch < 128 && recorded[(size_t) pitch];
}

bool BassNotesPanel::isLit (int note) const
{
    return (shownHeld[(size_t) (note >> 6)] >> (note & 63) & 1) != 0 || (note == flashKey && flashTicks > 0);
}

void BassNotesPanel::refresh()
{
    auto& e = context.engine;
    bool dirty = false;
    const bool synth = context.real (id::bass::mode) < 0.5f;
    const auto sample = e.getSamples().getSampleId (SampleManager::bassSlot);
    const int revision = e.getLibrary().getRevision();
    if (sample != shownSample || synth != shownSynth || revision != shownRevision)
    {
        shownSample = sample;
        shownSynth = synth;
        shownRevision = revision;
        recorded.fill (false);
        takesText = synth ? "A synth bass: no recordings" : "No recordings";
        if (! synth)
            if (const auto info = e.getLibrary().find (sample); info && ! info->roots.empty())
            {
                for (const int r : info->roots)
                    if (r >= 0 && r < 128)
                        recorded[(size_t) r] = true;
                const auto n = info->roots.size();
                takesText = std::to_string (n) + (n == 1 ? " take" : " takes") + " in this bass";
            }
        dirty = true;
    }
    if (const int o = (int) std::lround (context.real (id::jungbass::octave)); o != shownOctave)
    {
        shownOctave = o;
        dirty = true;
    }
    const Live& live = context.live;
    if (live.noteKeysHeld != shownHeld)
    {
        shownHeld = live.noteKeysHeld;
        dirty = true;
    }
    if (live.noteKeyCount != shownCount)   // a short tap is seen too
    {
        shownCount = live.noteKeyCount;
        flashKey = live.lastNoteKey;
        flashTicks = 4;
        dirty = true;
    }
    else if (flashTicks > 0 && --flashTicks == 0)
        dirty = true;
    if (std::abs (live.bassExpression - shownPressure) > 0.004f || std::abs (live.modWheel - shownWheel) > 0.004f)
    {
        shownPressure = live.bassExpression;
        shownWheel = live.modWheel;
        dirty = true;
    }
    if (dirty)
        repaint();
}

Box BassNotesPanel::section (int i) const
{
    float x = 0;
    for (int k = 0; k < i; ++k)
        x += widths[k] + gap;
    return { x, 0, i == 3 ? getWidth() - x : widths[i], sectionH };
}

Box BassNotesPanel::pressureMeter() const
{
    const auto a = section (2);
    return { a.x + pad + 120, row2 + (controlH - meterH) * 0.5f, a.w - 2 * pad - 120, meterH };
}

Box BassNotesPanel::wheelMeter() const
{
    const auto a = section (3);
    return { a.x + 200, row2 + (controlH - meterH) * 0.5f, a.w - 200 - pad, meterH };
}

void BassNotesPanel::mouseDown (const kit::Mouse& m)
{
    if (const int note = keys().at (m.position); note >= 0)
        context.engine.playNoteKey (note);
}

void BassNotesPanel::mouseMove (const kit::Mouse& m)
{
    setMouseCursor (keys().at (m.position) >= 0 ? eacp::Graphics::MouseCursor::PointingHand : eacp::Graphics::MouseCursor::Default);
}

void BassNotesPanel::mouseExit (const kit::Mouse&) { setMouseCursor (eacp::Graphics::MouseCursor::Default); }

void BassNotesPanel::paint (Painter& g)
{
    drawSectionTitle (g, section (0), "PLAYING", colours::bass);
    drawSectionTitle (g, section (1), "RECORDINGS", colours::bass);
    drawSectionTitle (g, section (2), "PRESSURE  -  aftertouch", colours::bass);
    drawSectionTitle (g, section (3), "WHEELS", colours::bass);

    auto label = [&] (int s, const std::string& t)
    {
        const auto a = section (s);
        g.setColour (colours::dimText);
        g.setFont (font (11.5f));
        g.drawText (t, Box { a.x + pad, row2, 190, controlH }, kit::Align::left, false);
    };
    label (1, takesText);
    label (2, "PRESSURE");
    label (3, "MOD WHEEL");
    auto meter = [&] (const Box& m, float value)
    {
        drawMeterBed (g, m);
        g.setColour (colours::accent);
        if (value > 0.004f)
            g.fillRoundedRect (Box { m.x + 1.0f, m.y + 1.0f, (m.w - 2.0f) * std::clamp (value, 0.0f, 1.0f), m.h - 2.0f }, 2.0f);
    };
    meter (pressureMeter(), shownPressure);
    meter (wheelMeter(), shownWheel);

    for (const bool black : { false, true })   // the white keys first, the black over them
        for (int n = firstKey; n <= lastKey; ++n)
        {
            if (PianoKeys::isBlack (n) != black)
                continue;
            const bool lit = isLit (n);
            const auto mark = keys().paint (g, n, lit, false, colours::bass, {}, {});
            if (shownSynth)
                continue;
            g.setColour (lit ? colours::black : colours::bass);
            if (isRecorded (n))
                g.fillRoundedRect (mark, 1.5f);
            else
                g.drawRoundedRect (mark.reduced (0.5f), 1.5f, 1.0f);
        }
}

void BassNotesPanel::resized()
{
    auto place = [] (kit::Component& c, Box box) { box.x -= 1.0f; box.w += 2.0f; c.setBounds (box); };   // (as in Sequencer.cpp)
    const float choiceY = row1 - 15.0f, choiceH = 15.0f + controlH;
    {
        const auto a = section (0);
        overlapCaption.setBounds (Box { a.x + pad, choiceY, a.w - 2 * pad, 15 });
        place (overlap, Box { a.x + pad, row1, a.w - 2 * pad, controlH });
        octaveCaption.setBounds (Box { a.x + pad, row2, 66, controlH });
        octave.setBounds (Box { a.x + pad + 72, row2, 112, controlH });
    }
    {
        const auto a = section (1);
        takesCaption.setBounds (Box { a.x + pad, choiceY, 150, 15 });
        place (takes, Box { a.x + pad, row1, a.w - 2 * pad, controlH });
    }
    {
        const auto a = section (2);
        pressCaption.setBounds (Box { a.x + pad, choiceY, 200, 15 });
        const float w = 112, step = 120;
        place (pressVib, Box { a.x + pad, row1, w, controlH });
        place (pressBright, Box { a.x + pad + step, row1, w, controlH });
        place (pressLoud, Box { a.x + pad + 2 * step, row1, w, controlH });
    }
    {
        const auto a = section (3);
        place (wheel, Box { a.x + pad, choiceY, 180, choiceH });
        place (bend, Box { wheelMeter().x + 1, choiceY, wheelMeter().w - 2, choiceH });
    }
}
} // namespace jung::window
