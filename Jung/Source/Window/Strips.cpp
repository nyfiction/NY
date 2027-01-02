#include "Strips.h"
#include "../Engine/ParamIds.h"
#include "../Seq/Groove.h"
#include <algorithm>
#include <cmath>

namespace jung::window
{
namespace
{
    // The part of a sample ID after its folder ("factory:Pushy/Drum Kick Funky" -> "Drum Kick Funky").
    std::string sampleName (const std::string& id)
    {
        auto s = id;
        if (const auto slash = s.find_last_of ('/'); slash != std::string::npos) s = s.substr (slash + 1);
        if (const auto colon = s.find_last_of (':'); colon != std::string::npos) s = s.substr (colon + 1);
        return s;
    }

    void paintStripFrame (Painter& g, const Box& r, Color hue, bool selected)
    {
        if (selected)   // the plate itself is in the window's picture (Skin.h)
        {
            g.setColour (hue);
            g.drawRoundedRect (r.reduced (1.0f), 8.0f, 2.0f);
        }
        g.setColour (hue);
        g.fillRoundedRect (Box { r.x + 10.0f, r.y + 1.0f, r.w - 20.0f, 5.0f }, 2.0f);
    }

    void paintLightAndBadge (Painter& g, float width, Color hue, float light, bool warn)
    {
        const Box led { width - 22.0f, 13.0f, 11.0f, 11.0f };
        g.setColour (colours::control);
        g.fillEllipse (led);
        if (light > 0.0f)
        {
            g.setColour (hue.withAlpha (light));
            g.fillEllipse (led);
        }
        if (warn)
        {
            const Box badge { width - 42.0f, 11.0f, 16.0f, 16.0f };
            g.setColour (colours::warning);
            g.fillEllipse (badge);
            g.setColour (colours::white);
            g.setFont (font (12.0f, true));
            g.drawText ("!", badge, kit::Align::centred, false);
        }
    }

    float nextLight (uint32_t triggers, uint32_t& last, float light)
    {
        const float l = triggers != last ? 1.0f : light * 0.8f;
        last = triggers;
        return l < 0.03f ? 0.0f : l;
    }
}

//==============================================================================

VoiceStrip::VoiceStrip (Context& c, int v, std::function<void (int)> select)
    : context (c), voice (v), onSelect (std::move (select)),
      mode (c, voiceParamKey (v, id::mode), "MODE"),
      level (c, voiceParamKey (v, id::level), "LEVEL"),
      pan (c, voiceParamKey (v, id::pan), "PAN", true),
      output (c, voiceParamKey (v, id::output), "OUTPUT")
{
    for (auto* child : std::initializer_list<kit::Component*> { &mode, &level, &pan, &output })
        addAndMakeVisible (*child);
    lastTriggers = c.live.voiceTriggers[(size_t) v];
    onPressInside = [this] { if (onSelect) onSelect (voice); };   // touching any control selects the voice too
    refresh();
}

void VoiceStrip::setSelected (bool s)
{
    if (s != selected)
    {
        selected = s;
        repaint();
    }
}

void VoiceStrip::refresh()
{
    auto& engine = context.engine;
    std::string newName;
    bool newWarn = false;
    int newCount = 0;
    if ((int) std::lround (context.real (voiceParamKey (voice, id::mode))) == (int) VoiceMode::sample)
    {
        const auto sid = engine.getSamples().getSampleId (voice);
        const auto status = engine.getSamples().getStatus (voice);
        newName = sid.empty() ? "no sample" : sampleName (sid);
        if (const auto list = engine.getSounds(); ! list.empty())   // 1.12.0: what it holds, or a free voice
        {
            const auto own = engine.soundsOfVoice (voice);
            newCount = (int) own.size();
            if (newCount > 0)
                newName = soundsNameOf (list, voice);
            else if (sid.empty())
                newName = "Empty";
            for (const int k : own)
                newWarn = newWarn || engine.getSamples().getStatus (JungEngine::slotOfSound (k)) != SampleManager::Status::ok;
        }
        if (newName.rfind ("Drum ", 0) == 0)   // (0.47.0) the instrument goes without saying on a drum strip
            newName = newName.substr (5);
        newWarn = newWarn || status == SampleManager::Status::missing || status == SampleManager::Status::error;
    }
    else
    {
        const int m = Context::indexOf (voiceParamKey (voice, id::model));
        newName = Context::info (m).textFor (context.real (m));
    }

    if (const bool multi = engine.isMultiOutput(); multi != output.isVisible())
    {
        output.setVisible (multi);
        repaint();
    }

    const float newLight = nextLight (context.live.voiceTriggers[(size_t) voice], lastTriggers, light);
    if (newName != name || newWarn != warn || newCount != count || std::abs (newLight - light) > 0.02f)
    {
        name = newName;
        warn = newWarn;
        count = newCount;
        light = newLight;
        repaint();
    }
}

void VoiceStrip::paint (Painter& g)
{
    const auto hue = colours::voice (voice);
    paintStripFrame (g, getLocalBox(), hue, selected);
    g.setColour (hue);
    g.setFont (font (15.0f, true));
    g.drawText (std::to_string (voice + 1), Box { 10.0f, 9.0f, 20.0f, 20.0f }, kit::Align::left, false);
    if (count > 1 && ! warn)   // 1.12.0: how many sounds it holds
    {
        g.setFont (font (13.0f, true));
        g.drawText (std::to_string (count), Box { getWidth() - 46.0f, 9.0f, 18.0f, 20.0f }, kit::Align::right, false);
    }
    g.setColour (name == "Empty" ? colours::dimText : colours::text);
    g.setFont (font (13.0f));
    g.drawFittedText (name, Box { 28.0f, 9.0f, getWidth() - (count > 1 ? 74.0f : 62.0f), 20.0f }, kit::Align::left);
    paintLightAndBadge (g, getWidth(), hue, light, warn);

    if (! output.isVisible())   // stereo: no OUTPUT menu, just where the voice plays
    {
        const auto a = output.getBox();
        g.setColour (colours::dimText);
        g.setFont (font (12.0f));
        g.drawText ("OUTPUT", Box { a.x, a.y, a.w, 15.0f }, kit::Align::left, false);
        g.drawText ("Stereo (Main)", Box { a.x, a.y + 15.0f, a.w, 26.0f }, kit::Align::left, false);
    }
}

void VoiceStrip::mouseDown (const kit::Mouse& m)
{
    if (nameBox().contains (m.position))
        context.engine.previewVoice (voice);
}

void VoiceStrip::mouseMove (const kit::Mouse& m)
{
    setMouseCursor (nameBox().contains (m.position) ? eacp::Graphics::MouseCursor::PointingHand : eacp::Graphics::MouseCursor::Default);
}

void VoiceStrip::mouseExit (const kit::Mouse&) { setMouseCursor (eacp::Graphics::MouseCursor::Default); }

void VoiceStrip::resized()
{
    auto r = getLocalBox().reduced (10.0f, 0.0f);
    r.removeFromTop (32.0f);
    mode.setBounds (r.removeFromTop (43.0f));
    r.removeFromTop (4.0f);
    auto knobs = r.removeFromTop (Knob::height);
    level.setBounds (knobs.removeFromLeft (std::floor (knobs.w / 2.0f)));
    pan.setBounds (knobs);
    r.removeFromTop (4.0f);
    output.setBounds (r.removeFromTop (43.0f));
}

//==============================================================================

BassStrip::BassStrip (Context& c, std::function<void (int)> select)
    : context (c), onSelect (std::move (select)),
      mode (c, id::bass::mode, "MODE"),
      level (c, id::bass::level, "LEVEL"),
      pan (c, id::bass::pan, "PAN", true),
      keys (c, id::bass::keys, "Latch"),
      wheel (c, id::bass::pitchWheel, "PB")
{
    for (auto* child : std::initializer_list<kit::Component*> { &mode, &level, &pan, &keys, &wheel })
        addAndMakeVisible (*child);
    keys.button.setTooltip ("Bass keys (C1..B2): Latch keeps the last keys' root and scale after you let go; "
                            "Hold plays only while bass keys are held");
    wheel.button.setTooltip ("Pitch wheel on the bass: on = the wheel bends the bass and the drums; off = only the drums");
    wheel.button.setColours (colours::control, colours::accent, colours::text, colours::black);
    lastTriggers = c.live.bassTriggers;
    onPressInside = [this] { if (onSelect) onSelect (numVoices); };
    refresh();
}

std::string BassStrip::tonalityText (int code)
{
    if (code == -2)
        return "off";
    if (code < 0)
        return "no key";
    static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const std::string root = names[std::clamp (code / 16, 0, 11)];
    const int scale = code % 16;
    return scale == 15 ? root : root + " " + scaleName ((Scale) scale);
}

std::string bassSoundName (const Context& context)
{
    if ((int) std::lround (context.real (id::bass::mode)) == (int) VoiceMode::sample)
    {
        const auto sid = context.engine.getSamples().getSampleId (SampleManager::bassSlot);
        return sid.empty() ? "no sample" : sampleName (sid);
    }
    const int w = Context::indexOf (id::bass::wave);
    return "Synth " + Context::info (w).textFor (context.real (w));
}

void BassStrip::setSelected (bool s)
{
    if (s != selected)
    {
        selected = s;
        repaint();
    }
}

void BassStrip::refresh()
{
    auto& engine = context.engine;
    const auto newName = bassSoundName (context);
    bool newWarn = false;
    if ((int) std::lround (context.real (id::bass::mode)) == (int) VoiceMode::sample)
    {
        const auto status = engine.getSamples().getStatus (SampleManager::bassSlot);
        newWarn = status == SampleManager::Status::missing || status == SampleManager::Status::error;
    }

    const bool notes = engine.isNotesMode();   // 1.11.0: played note by note, no root and scale to keep
    if (keys.isVisible() == notes)
    {
        keys.setVisible (! notes);
        repaint();
    }
    auto newTonality = notes ? std::string()
                             : tonalityText (context.live.bassTonality);
    if (const int lv = notes ? 0 : context.live.bassPressureLevel; lv > 0 && newTonality != "no key" && newTonality != "off")
        newTonality += lv == 1 ? " +" : " ++";
    keys.button.setButtonText (keys.button.getToggleState() ? "Hold" : "Latch");

    const float newLight = nextLight (context.live.bassTriggers, lastTriggers, light);
    if (newName != name || newWarn != warn || newTonality != tonality || std::abs (newLight - light) > 0.02f)
    {
        name = newName;
        warn = newWarn;
        tonality = newTonality;
        light = newLight;
        repaint();
    }
}

void BassStrip::paint (Painter& g)
{
    paintStripFrame (g, getLocalBox(), colours::bass, selected);
    g.setColour (colours::bass);
    g.setFont (font (15.0f, true));
    g.drawText ("B", Box { 10.0f, 9.0f, 20.0f, 20.0f }, kit::Align::left, false);
    g.setColour (colours::text);
    g.setFont (font (13.0f));
    g.drawFittedText (name, Box { 28.0f, 9.0f, getWidth() - 62.0f, 20.0f }, kit::Align::left);
    paintLightAndBadge (g, getWidth(), colours::bass, light, warn);

    const auto k = keys.getBox();
    g.setColour (colours::dimText);
    g.setFont (font (12.0f));
    g.drawText ("KEYS", Box { k.x, k.y - 16.0f, k.w, 15.0f }, kit::Align::left, false);
    if (! keys.isVisible())
        g.drawText ("Off in NOTES", Box { k.x, k.y, 100.0f, k.h }, kit::Align::left, false);
    const float x = k.getRight() + 6.0f, w = getWidth() - 10.0f - x;
    g.drawText (context.engine.isMultiOutput() ? "Out 9" : "Main", Box { x, k.y - 16.0f, w, 15.0f }, kit::Align::right, false);
    const bool quiet = tonality == "no key" || tonality == "off";
    g.setColour (quiet ? colours::dimText : (! tonality.empty() && tonality.back() == '+') ? colours::accent : colours::text);
    g.setFont (font (12.0f, true));
    g.drawText (tonality, Box { x, k.y, w, k.h }, kit::Align::right);
}

void BassStrip::mouseDown (const kit::Mouse& m)
{
    if (nameBox().contains (m.position))
        context.engine.previewVoice (SampleManager::bassSlot);
}

void BassStrip::mouseMove (const kit::Mouse& m)
{
    setMouseCursor (nameBox().contains (m.position) ? eacp::Graphics::MouseCursor::PointingHand : eacp::Graphics::MouseCursor::Default);
}

void BassStrip::mouseExit (const kit::Mouse&) { setMouseCursor (eacp::Graphics::MouseCursor::Default); }

void BassStrip::resized()
{
    auto r = getLocalBox().reduced (10.0f, 0.0f);
    r.removeFromTop (32.0f);
    mode.setBounds (r.removeFromTop (43.0f));
    r.removeFromTop (4.0f);
    auto knobs = r.removeFromTop (Knob::height);
    const float knobW = std::floor ((knobs.w - 24.0f) / 2.0f);   // LEVEL | PB (24) | PAN
    level.setBounds (knobs.removeFromLeft (knobW));
    pan.setBounds (knobs.removeFromRight (knobW));
    wheel.setBounds (Box { knobs.x, knobs.y + std::floor ((Knob::height - 16.0f) / 2.0f) - 8.0f, knobs.w, 16.0f });
    r.removeFromTop (4.0f + 15.0f);
    keys.setBounds (Box { r.x, r.y, 52.0f, 24.0f });
}
} // namespace jung::window
