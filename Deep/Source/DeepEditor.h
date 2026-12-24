// Deep's panel on eacp (the owner chose mockup A, 2026-12-18: docs/mockups), in Eeq's and Ox's look. THE NOTE: the note
// being sung and its twelve partials, before (a white line) and after (a bar), and the even fall of a plucked string
// Smooth aims at (dashed). SPECTRUM beside it: the sound before and after, live, and over it what BASS
// and TONE do as two graphs; a knob in hand lights its part, and the sound swells and sinks by it (KnobEffect.h). Under them BASS (Sub, Boom, Harmonics, Smooth; Octave and where it starts) | TONE (Tone: the
// mids against the bass; Low cut, Mud, Highs) | LEVEL (Even, Output, meters, MATCH: Output set so the loudness is the
// input's: pressed before 3 s were heard, it listens first). The first time the pointer rests on a control a balloon
// says what it does (Help.h; HELP: every time). Every control writes the plug-in's parameters with host gestures; a 30 Hz timer keeps the panel in step;
// every key goes on to the music app.
#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <memory>
#include <string>
#include <vector>

namespace deep
{
class DeepPlugin;

class DeepEditor final : public MakeASound::Editor
{
public:
    explicit DeepEditor (DeepPlugin& plugin);
    ~DeepEditor() override;

    eacp::Graphics::View& view() override;
    MakeASound::EditorSize initialSize() const override;
    void onAttached() override;
    void onRemoved() override;

    // ---- tests -------------------------------------------------------------------------------------------------
    void tick (float seconds = 1.0f / 30.0f);             // one pass of the timer
    void pressMatch();                                    // as a click on MATCH
    std::string noteName() const;                         // what THE NOTE says ("C2"; "" = no note)
    std::string loudnessText() const;                     // the line over MATCH
    std::string matchLabel() const;                       // what is on the MATCH button
    void hover (const std::string& control);              // the pointer rests on a control ("Bass/Sub"; "" = on none)
    void turnKnob (const std::string& path, float plain); // as a drag: pressed, moved there, still held
    void letGo (const std::string& path);                 // the button released
    float knobChange (float hz) const;                    // what SPECTRUM shows the knob in hand does there (dB),
    float sectionChange (int section, float hz) const;    // and all of BASS (0) or TONE (1)
    int litSection() const;                               // whose knob is in hand: 0 BASS, 1 TONE, -1 LEVEL's or none
    void holdBack (double seconds);                       // the live displays wait this long, as in a music app (HeardTime)
    std::vector<float> liveReadings() const;              // everything live as it is drawn now
    float litStrength() const;                            // how far SPECTRUM shows it: 1 while held, fading to 0 after
    void pressHelp();                                     // as a click on HELP
    void openPresets (bool open);                         // as a click on the preset's name
    void chooseFactory (int index);                       // as a click on its line
    void chooseUser (const std::string& name);
    void stepPreset (int direction);                      // as < and >
    bool savePreset (const std::string& name);            // as SAVE, a name, Return
    void deletePreset (const std::string& name);          // as x, MOVE TO TRASH
    void openSave();                                      // as SAVE
    std::string presetTitle() const;                      // "Deep - Round", " *" after it once changed
    static void useUserFolder (const std::string& folder, const std::string& trash);   // (never the user's own)
    std::string balloonTitle() const;                     // the balloon showing ("" = none)
    bool balloonFits() const;                             // its text inside its edges (after a snapshot)
    bool showsParameter (const std::string& path) const;  // a control for "Bass/Sub"
    static bool backgroundFits();                         // the picture behind it was read, and is this panel's size
    std::vector<std::string> creditsProblems();           // the credits window tried with real clicks: what went wrong
    void showCredits (bool show);
    std::vector<unsigned char> snapshotPNG (float scale);

    struct Page;

private:
    DeepPlugin& plugin;
    std::unique_ptr<Page> page;
    Page& ensurePage() const;
};
} // namespace deep
