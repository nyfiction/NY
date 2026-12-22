// The sequencer section at the bottom of Jung's window (1.1.0, on eacp):
//
//   PATTERNS   Groove menu, lowest pattern key (FROM KEY), SWING (0.15.0)
//   VARIATION  amount, keyed by, cycle, clear all
//   PRESSURE   aftertouch source, LEVEL 1 / LEVEL 2 (drums and bass), two live meters: DRUMS and BASS (0.36.0)
//   12 pads    1-4 verse, 5-8 chorus, 9-12 break: key name, pattern name, stored variation count; lit amber = playing
//              (teal: the bass line alone), a cream outline = waiting for its beat; "clear" under each

#pragma once

#include "Controls.h"

#include <array>

namespace jung::window
{
class SequencerPanel final : public kit::Component
{
public:
    static constexpr float panelHeight = 204.0f;

    explicit SequencerPanel (Context&);
    void refresh (bool slow);   // the window's timer (slow = also variation counts, ~5 Hz)
    void paint (Painter&) override;
    void resized() override;
    Box padBounds (int pattern) const;
    int getShownPattern() const { return playing; }   // tests: the lit pad, -1 = none
    kit::ComboBox& getGrooveBox() { return grooveBox; }

private:
    Box patternsArea() const, variationArea() const, pressureArea() const;
    Box meterBounds (int row) const;   // 0 drums, 1 bass
    void rebuildGrooveMenu();
    static constexpr int userItemBase = 1000;
    std::vector<std::string> userGrooveIds;
    int shownUserRevision = -1;

    Context& context;
    Caption grooveCaption { "GROOVE", kit::Align::left }, keyLowCaption { "FROM KEY", kit::Align::left };
    kit::ComboBox grooveBox;
    Stepper keyLow;
    Knob swing;
    Knob amount;
    Choice varMode, varCycle;
    kit::TextButton clearAll { "Clear all variations" };
    Choice pressureSource;
    Knob threshold, polyThreshold;
    std::array<kit::TextButton, numPatterns> clearButtons;
    std::vector<std::string> patternNames;
    std::array<int, numPatterns> counts {};
    int playing = -1, pending = -1, level = 0, bassLevel = 0;
    bool stopping = false, drums = true;
    float pressure = 0.0f, bassPressure = 0.0f, shownLevel1 = -1.0f, shownLevel2 = -1.0f;
};
} // namespace jung::window
