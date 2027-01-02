// The top row of Jung's window (1.1.0, on eacp): one strip per drum voice and the bass's strip.
//
// VoiceStrip: colour, number and sound name, an activity light, a red badge when its sample is missing, MODE, LEVEL,
// PAN and (Multi-Output) OUTPUT; the stereo setting plays every voice on Main. A press anywhere on it selects the voice.
// BassStrip (0.29.0): the same for the bass, with PB (the pitch wheel bends the bass too, 0.33.0), the KEYS switch
// (Latch / Hold) and what the bass keys set ("E minor").

#pragma once

#include "Controls.h"

namespace jung::window
{
class VoiceStrip final : public kit::Component
{
public:
    static constexpr float stripHeight = 196.0f;

    VoiceStrip (Context&, int voice, std::function<void (int)> onSelect);
    void setSelected (bool);
    void refresh();   // the window's timer: name, light, warning
    float getLight() const { return light; }   // tests
    void paint (Painter&) override;
    void mouseDown (const kit::Mouse&) override;   // 1.7.6: a click on the name plays the voice
    void mouseMove (const kit::Mouse&) override;
    void mouseExit (const kit::Mouse&) override;
    Box nameBox() const { return { 8.0f, 7.0f, getWidth() - 16.0f, 24.0f }; }
    void resized() override;

    std::string getSoundName() const { return name; }
    bool hasWarning() const { return warn; }
    bool isShowingOutput() const { return output.isVisible(); }

private:
    Context& context;
    const int voice;
    std::function<void (int)> onSelect;
    Choice mode;
    Knob level, pan;
    Choice output;
    bool selected = false, warn = false;
    std::string name;
    int count = 0;   // sounds it holds (1.12.0)
    float light = 0.0f;
    uint32_t lastTriggers = 0;
};

class BassStrip final : public kit::Component
{
public:
    BassStrip (Context&, std::function<void (int)> onSelect);
    void setSelected (bool);
    void refresh();
    float getLight() const { return light; }   // tests
    void paint (Painter&) override;
    void mouseDown (const kit::Mouse&) override;   // 1.7.6: a click on the name plays the voice
    void mouseMove (const kit::Mouse&) override;
    void mouseExit (const kit::Mouse&) override;
    Box nameBox() const { return { 8.0f, 7.0f, getWidth() - 16.0f, 24.0f }; }
    void resized() override;

    std::string getSoundName() const { return name; }
    std::string getTonalityText() const { return tonality; }
    bool hasWarning() const { return warn; }
    kit::TextButton& getKeysButton() { return keys.button; }
    kit::TextButton& getPitchWheelButton() { return wheel.button; }

    // "E minor", "C" (the pattern's scale), "no key" (silent) or "off" (stopped in Latch), from bassTonality.
    static std::string tonalityText (int code);

private:
    Context& context;
    std::function<void (int)> onSelect;
    Choice mode;
    Knob level, pan;
    ToggleButton keys, wheel;
    bool selected = false, warn = false;
    std::string name, tonality;
    float light = 0.0f;
    uint32_t lastTriggers = 0;
};
} // namespace jung::window
