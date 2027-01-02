// NOTES mode's section at the bottom of the window (1.11.0; NoteKeys.h), in the sequencer's place and on its grid:
//
//   SELECTED KEY   the key clicked last: which of the kit's sounds it plays, a tuning, "Hear it"
//   HI-HAT         what opens it (the mod wheel, a foot pedal, nothing), and whether G#1 is its pedal or Logic's shank
//   BASS           rests here (JungBass plays it by hand)
//   MASTER VELOCITY + WHEELS   as in GROOVE mode
//   the keys       E0 to D4 with their drums; a filled mark = the kit's own drum in its voice's colour, a hollow one = a
//                  stand-in, none = silent. A click plays the key and selects it; a key being played is lit.

#pragma once

#include "Controls.h"

#include <array>

namespace jung::window
{
// What a drum voice plays, in short ("Snare Bold", "Kick" for a synth voice)
std::string voiceSoundName (const Context&, int voice);

// Piano keys in a panel: 28 white ones across its width (1.11.0: also JungBass's).
struct PianoKeys
{
    int first, last;
    float width, top, bottom;
    static constexpr float blackH = 47.0f, blackW = 36.0f;
    static bool isBlack (int note);
    Box bounds (int note) const;
    int at (kit::Point) const;   // -1 = none
    // One key: its face, its name ("C1") and what it plays (two short lines); returns where a mark goes
    Box paint (Painter&, int note, bool lit, bool selected, Color litColour, std::string line1, std::string line2) const;
};

class NotesPanel final : public kit::Component
{
public:
    static constexpr float panelHeight = 212.0f;
    static constexpr int firstKey = 28, lastKey = 74;   // E0..D4

    explicit NotesPanel (Context&);
    void refresh();
    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const kit::Mouse&) override;
    void mouseMove (const kit::Mouse&) override;
    void mouseExit (const kit::Mouse&) override;

    void selectKey (int note);
    int getSelectedKey() const { return selectedKey; }
    PianoKeys keys() const { return { firstKey, lastKey, getWidth(), 125.0f, panelHeight }; }
    Box keyBounds (int note) const { return keys().bounds (note); }
    int keyAt (kit::Point p) const { return keys().at (p); }
    bool isLit (int note) const;
    // "C1", "F#1" (Logic's names)
    static std::string keyName (int note);
    static std::string keysOfVoice (const JungEngine&, int voice);   // "C1, B0" ("" = none)

    // For the tests
    kit::ComboBox& getPlays() { return plays; }
    kit::TextButton& getTuneButton (bool up) { return up ? tuneUp : tuneDown; }
    kit::TextButton& getHear() { return hear; }
    ChoiceButtons& getShank() { return shank; }
    Choice& getHat() { return hat; }
    Knob& getMasterVelocity() { return masterVelocity; }
    static int itemFor (int voice, int slice) { return 10 + voice * 100 + slice + 1; }

private:
    Box section (int i) const;
    Box wheelMeter() const;
    void fillPlays();
    void step (int by);

    Context& context;
    Caption keyCaption { "KEY", kit::Align::left }, playsCaption { "PLAYS", kit::Align::left }, tuneCaption { "TUNE", kit::Align::left };
    kit::ComboBox plays;
    kit::TextButton tuneDown { "-" }, tuneUp { "+" }, hear { "Hear it" };
    Choice hat;
    Caption shankCaption { "KEY G#1", kit::Align::left };
    ChoiceButtons shank;
    Knob masterVelocity;
    Caption movedByCaption { "MOVED BY", kit::Align::left };
    ChoiceButtons movedBy;
    Choice pitchWheelBox;

    int selectedKey = 37;
    std::array<notekeys::Key, 128> shownKeys {};
    std::array<std::string, (size_t) (firstSound + maxSounds)> shownNames;
    std::array<uint64_t, 2> shownHeld {};
    uint32_t shownCount = 0;
    int flashKey = -1, flashTicks = 0;
    float shownWheel = -1.0f;
    int shownHatBy = -1, shownFor = -1, shownTune = 1000;
};
} // namespace jung::window
