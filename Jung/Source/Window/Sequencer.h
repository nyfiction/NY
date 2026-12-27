// The sequencer section at the bottom of Jung's window (1.1.0, on eacp):
//
// Four sections on one grid (1.9.0): labels right above row1, controls in the rows row1 and row2, every section's content `pad` in
// from its edges, a label at its control's left edge.
//
//   PATTERNS   Groove menu, lowest pattern key (FROM KEY), SWING (0.15.0)
//   VARIATION  amount, keyed by, cycle, clear all
//   PRESSURE   aftertouch source, what it adds (Triplets, Velocity, Intensity: any together, 1.10.0), LEVEL 1 / LEVEL 2 (the
//              triplets' zones, drums and bass), two live meters: DRUMS and BASS (0.36.0), what they play in the title's line
//   MASTER VELOCITY + WHEELS   MASTER VELOCITY and which wheel moves it (1.9.0); the pitch wheel's range, the mod wheel
//              on / off and its meter (in the footer before 1.9.0)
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
    // A pattern's name as its pad shows it, one line (1.9.0): one too long loses its first part ("Verse 4 - ", "Edit - "),
    // which the headings over the pads say anyway.
    static std::string padName (const std::string& name, float width);
    static constexpr float padInset = 8.0f, smallestName = 0.7f;
    int getShownPattern() const { return playing; }   // tests: the lit pad, -1 = none
    kit::ComboBox& getGrooveBox() { return grooveBox; }
    // For the tests
    Knob& getMasterVelocity() { return masterVelocity; }
    ChoiceButtons& getMovedBy() { return movedBy; }
    kit::TextButton& getModWheelButton() { return modWheelButton; }
    Slider& getSwing() { return swing; }
    Slider& getAmount() { return amount; }
    Slider& getFills() { return fills; }
    kit::ComboBox& getKeyedBy() { return keyedBy; }
    kit::TextButton& getClearAll() { return clearAll; }
    Slider& getLevel (int i) { return i == 0 ? threshold : polyThreshold; }
    Choice& getPitchWheel() { return pitchWheelBox; }
    Box wheelMeter() const;
    ToggleButton& getAdds (int i) { return i == 0 ? addTriplets : i == 1 ? addVelocity : addIntensity; }
    Box meterBounds (int row) const;   // 0 drums, 1 bass
    std::string pressureText (int row) const;   // what the triplets make of it ("" = Triplets is off)
    int zoneMarks() const { return (shownAdds & 1) == 0 ? 0 : shownAdds == 1 ? 2 : 1; }   // on the meters: both zones, only the second, none

private:
    Box patternsArea() const, variationArea() const, pressureArea() const, wheelsArea() const;
    void rebuildGrooveMenu();
    static constexpr int userItemBase = 1000;
    std::vector<std::string> userGrooveIds;
    int shownUserRevision = -1;

    Context& context;
    Caption grooveCaption { "GROOVE", kit::Align::left }, keyLowCaption { "FROM KEY", kit::Align::left };
    kit::ComboBox grooveBox;
    Stepper keyLow;
    Slider swing;
    Slider amount;
    Slider fills;                                          // 1.10.0
    Caption keyedByCaption { "KEYED BY", kit::Align::left };
    kit::ComboBox keyedBy;                                 // varMode and varCycle in one menu (1.10.0)
    kit::TextButton clearAll { "Clear all" };
    Choice pressureSource;
    Caption addsCaption { "PRESSURE ADDS", kit::Align::left };
    ToggleButton addTriplets, addVelocity, addIntensity;   // 1.10.0
    int shownAdds = -1;
    Slider threshold, polyThreshold;
    Knob masterVelocity;
    Caption movedByCaption { "MOVED BY", kit::Align::left };
    ChoiceButtons movedBy;
    Choice pitchWheelBox;
    kit::TextButton modWheelButton;               // 0.46.0
    int shownWheelOn = -1, shownStyle = 0;
    float shownWheel = 0.0f;
    std::array<kit::TextButton, numPatterns> clearButtons;
    std::vector<std::string> patternNames;
    std::array<int, numPatterns> counts {};
    int playing = -1, pending = -1, level = 0, bassLevel = 0;
    bool stopping = false, drums = true;
    float pressure = 0.0f, bassPressure = 0.0f, shownLevel1 = -1.0f, shownLevel2 = -1.0f;
};
} // namespace jung::window
