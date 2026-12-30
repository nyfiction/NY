// JungBass's section at the bottom of its window (1.11.0), on the sequencer's grid:
//
//   PLAYING      a key pressed while another is held slides there or starts a new note; OCTAVE
//   RECORDINGS   the takes for held notes or the short ones; how many this bass has
//   PRESSURE     what aftertouch adds: vibrato, brightness, loudness, any together
//   WHEELS       what the mod wheel does; the pitch wheel's range
//   the keys     C0 to B3, each at its own pitch: a filled mark = a note that was recorded, a hollow one = tuned from the
//                nearest recording. A click plays it.

#pragma once

#include "NotesPanel.h"

namespace jung::window
{
class BassNotesPanel final : public kit::Component
{
public:
    static constexpr float panelHeight = NotesPanel::panelHeight;
    static constexpr int firstKey = 36, lastKey = 83;   // C1..B4

    explicit BassNotesPanel (Context&);
    void refresh();
    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const kit::Mouse&) override;
    void mouseMove (const kit::Mouse&) override;
    void mouseExit (const kit::Mouse&) override;

    PianoKeys keys() const { return { firstKey, lastKey, getWidth(), 125.0f, panelHeight }; }
    bool isLit (int note) const;
    // Does the bass's sample hold a recording of the note this key plays?
    bool isRecorded (int key) const;
    const std::string& getTakesText() const { return takesText; }

    // For the tests
    ChoiceButtons& getOverlap() { return overlap; }
    ChoiceButtons& getTakes() { return takes; }
    Stepper& getOctave() { return octave; }
    ToggleButton& getPressure (int i) { return i == 0 ? pressVib : i == 1 ? pressBright : pressLoud; }
    Choice& getWheel() { return wheel; }
    Choice& getBend() { return bend; }

private:
    Box section (int i) const;
    Box pressureMeter() const;
    Box wheelMeter() const;

    Context& context;
    Caption overlapCaption { "A KEY PRESSED WHILE ANOTHER IS HELD", kit::Align::left }, octaveCaption { "OCTAVE", kit::Align::left },
            takesCaption { "NOTES PLAY", kit::Align::left }, pressCaption { "PRESSURE ADDS", kit::Align::left };
    ChoiceButtons overlap, takes;
    Stepper octave;
    ToggleButton pressVib, pressBright, pressLoud;
    Choice wheel, bend;

    std::array<bool, 128> recorded {};   // by pitch
    std::string shownSample, takesText;
    int shownRevision = -1, shownOctave = 99;
    bool shownSynth = false;
    std::array<uint64_t, 2> shownHeld {};
    uint32_t shownCount = 0;
    int flashKey = -1, flashTicks = 0;
    float shownPressure = -1.0f, shownWheel = -1.0f;
};
} // namespace jung::window
