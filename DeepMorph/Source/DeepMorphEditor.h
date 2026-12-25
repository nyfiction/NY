// The panel on eacp (the owner chose mockup A, "the cycles on top", 2026-12-23), in the NY plug-ins' look on Worn Enamel.
// THE CYCLES: the last eight cycles coming in and going out, held still, every 2nd one marked; beside it LISTEN FOR, GATE
// and the length of the cycle found. Under it VOICE 1 | VOICE 2 (each with SHAPE, EVERY 2ND CYCLE, a level and an on key; one that isn't heard
// fades), BALANCE across under both, then FILTER | LFO | OUTPUT (MATCH sets Output so the loudness is
// the input's: pressed before 3 s were heard, it listens first). The first time the pointer rests on a control a balloon says
// what it does (Help.h; HELP: every time). A click on NY | DeepMorph opens the credits (Libs/CreditsCard). Every control writes the plug-in's parameters with host gestures; a 30 Hz timer
// keeps the panel in step; every key goes on to the music app.
#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace deepmorph
{
class DeepMorphPlugin;

class DeepMorphEditor final : public MakeASound::Editor
{
public:
    explicit DeepMorphEditor (DeepMorphPlugin& plugin);
    ~DeepMorphEditor() override;

    eacp::Graphics::View& view() override;
    MakeASound::EditorSize initialSize() const override;
    void onAttached() override;
    void onRemoved() override;

    // ---- tests -------------------------------------------------------------------------------------------------
    void tick (float seconds = 1.0f / 30.0f);             // one pass of the timer
    void pressMatch();                                    // as a click on MATCH
    std::string loudnessText() const;                     // the line beside MATCH
    std::string matchLabel() const;                       // what is on the MATCH button
    std::vector<float> keyPicture() const;   // (tests: the line on OCTAVE DOWN)
    std::string cycleText() const;                        // "7.14 ms FOUND"
    int cyclesShown() const;                              // how many whole cycles THE CYCLES shows, held still (0: none)
    int secondsMarked() const;                            // and how many of its lines start a 2nd one
    void clickAt (float x, float y);                      // a click on a key, by its place on the panel
    void moveKnob (const std::string& path, float up);    // drags a knob this far up
    std::array<float, 3> lfoReach (int which) const;      // round WIDTH 1, WIDTH 2, PHASE 2: from, to, now (from > to: none)
    void pressLfoSwitch (int which);                      // as a click on that key
    void doubleClickBalance();                            // two real presses on the fader's handle
    void pressVoice (int which);                          // as a click on the on key in its title
    float voiceLevel (int which) const;                   // its meter, 0..1
    bool keysEnabled (int which) const;                   // the voice's keys take clicks
    bool knobEnabled (const std::string& path) const;
    void hover (const std::string& control);              // the pointer rests on a control ("Shape/Width"; "" = on none)
    void holdBack (double seconds);                       // the live displays wait this long, as in a music app (HeardTime)
    std::vector<float> liveReadings() const;              // everything live as it is drawn now
    void pressHelp();                                     // as a click on HELP
    void openPresets (bool open);                         // as a click on the preset's name
    void chooseFactory (int index);                       // as a click on its line
    void chooseUser (const std::string& name);
    void stepPreset (int direction);                      // as < and >
    bool savePreset (const std::string& name);            // as SAVE, a name, Return
    void deletePreset (const std::string& name);          // as x, MOVE TO TRASH
    void openSave();                                      // as SAVE
    std::string presetTitle() const;                      // "Lead - Reed", " *" after it once changed
    static void useUserFolder (const std::string& folder, const std::string& trash);   // (never the user's own)
    std::vector<std::string> creditsProblems();           // the credits window tried with real clicks: what went wrong
    void showCredits (bool show);
    std::string creditsShown() const;                     // its scrolling text
    std::string balloonTitle() const;                     // the balloon showing ("" = none)
    bool balloonFits() const;                             // its text inside its edges (after a snapshot)
    bool showsParameter (const std::string& path) const;  // a control for "Shape/Width"
    static bool backgroundFits();                         // the picture behind it was read, and is this panel's size
    std::vector<unsigned char> snapshotPNG (float scale);

    struct Page;

private:
    DeepMorphPlugin& plugin;
    std::unique_ptr<Page> page;
    Page& ensurePage() const;
};
} // namespace deepmorph
