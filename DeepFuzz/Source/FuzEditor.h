// DeepFuzz's panel on eacp (the owner chose mockup B, three lanes, 2026-12-19: docs/mockups), in Deep's look. It reads as the sound
// goes: STRING (what comes in between a meter for the gate and one for the leveler, its note, the notes moving by; Input, Leveler, Gate, Release) -> three lanes, CLEAN, SYNTH and FUZZ, each with its live waveform, its
// knobs and its level -> OUTPUT (the sum, the meters, Output, MATCH: Output set so the loudness is the input's). The screens
// show three periods of the note, held still by the string's own fundamental. The first time the pointer rests on a control a balloon says what it
// does (Help.h; HELP: every time). Every control writes the plug-in's parameters with host gestures; a 30 Hz timer keeps the
// panel in step; every key goes on to the music app.
#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <memory>
#include <string>
#include <array>
#include <utility>
#include <vector>

namespace fuz
{
class FuzPlugin;

class FuzEditor final : public MakeASound::Editor
{
public:
    explicit FuzEditor (FuzPlugin& plugin);
    ~FuzEditor() override;

    eacp::Graphics::View& view() override;
    MakeASound::EditorSize initialSize() const override;
    void onAttached() override;
    void onRemoved() override;

    // ---- tests -------------------------------------------------------------------------------------------------
    void tick (float seconds = 1.0f / 30.0f);             // one pass of the timer
    void holdBack (double seconds);                       // the live displays wait this long (with a timer: worked out, HeardTime)
    void pressMatch();                                    // as a click on MATCH
    std::string noteName() const;                         // what STRING says ("C2"; "" = no note)
    std::string loudnessText() const;                     // the line over MATCH
    std::string matchLabel() const;                       // what is on the MATCH button
    float waveHeight (int layer) const;                   // how tall a layer's wave stands on its screen, 0..1
    float waveLevel (int layer) const;                    // and its level, dB
    float laneMeter (int lane) const;                     // the meter beside a lane's fader (0 CLEAN, 1 SYNTH, 2 FUZZ), dB; -100: nothing
    bool hasBackground() const;                           // the metal picture is there, and the window's size
    std::pair<float, float> screenPlace (const std::string& which) const;   // a screen's top and height: string, clean, synth, mix, notes
    std::vector<std::array<double, 5>> rollNotes() const; // the notes on the roll: MIDI note, length (s; -1: still sounding), start (s since the panel opened), 1 = the second of two, how far it was pulled (semitones)
    float gateLevel() const;                              // the GATE meter: the string's level (dB),
    bool gateOpen() const;                                // lit
    float levelerDb() const;                              // the LEV meter
    void hover (const std::string& control);              // the pointer rests on a control ("Fuzz/Tone"; "" = on none)
    void pressHelp();                                     // as a click on HELP
    void openPresets (bool open);                         // as a click on the preset's name
    void chooseFactory (int index);                       // as a click on its line
    void chooseUser (const std::string& name);
    void stepPreset (int direction);                      // as < and >
    bool savePreset (const std::string& name);            // as SAVE, a name, Return
    void deletePreset (const std::string& name);          // as x, MOVE TO TRASH
    void openSave();                                      // as SAVE
    std::string presetTitle() const;                      // "CLASSIC: Grit", " *" after it once changed
    static void useUserFolder (const std::string& folder, const std::string& trash);   // (never the user's own)
    std::string balloonTitle() const;                     // the balloon showing ("" = none)
    bool balloonFits() const;                             // its text inside its edges (after a snapshot)
    bool showsParameter (const std::string& path) const;  // a control for "Fuzz/Tone"
    std::vector<unsigned char> snapshotPNG (float scale);
    std::vector<std::string> creditsProblems();           // the credits window tried with real clicks: what went wrong ("" none)
    void showCredits (bool show);

    struct Page;

private:
    FuzPlugin& plugin;
    std::unique_ptr<Page> page;
    Page& ensurePage() const;
};
} // namespace fuz
