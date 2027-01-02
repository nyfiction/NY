// Mug Synth's panel on eacp (1.4.0, step 4 of the move off JUCE): 1096 x 628 since 1.7.0 (1438 before), its
// knobs, sliders, faders, switches, displays, preset browser, SAVE / SAVE AS, the "?" help and the MOD MATRIX, drawn
// with eacp's component tier (GPU). Every control reads and writes the plug-in's parameters (with host gestures,
// so automation records), and a 30 Hz timer keeps the panel in step with the host and the engine's displays.
//
// The test tool drives it through the methods marked "test tool" (it has no mouse).

#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace eacp::Graphics
{
class View;
}

namespace mug::ms
{
class MugSynthMS;

class MugEditorMS final : public MakeASound::Editor
{
public:
    explicit MugEditorMS (MugSynthMS& plugin);
    ~MugEditorMS() override;

    eacp::Graphics::View& view() override;
    MakeASound::EditorSize initialSize() const override;
    void onAttached() override;
    void onRemoved() override;

    // ---- test tool ----------------------------------------------------------------------------------------------
    void tick();                                       // one pass of the timer (displays, preset box, SAVE, ...)
    void tickHeardLater (int ticks);                     // as the timer does: show the reading of `ticks` ticks ago
    long waveSamplesShown() const;                     // sound the waveform display has taken in
    bool showsParameter (const std::string& paramId) const;
    void showHelp (bool shown);
    void showModMatrix (bool shown);
    int panelMetalWidth() const;   // test tool: the built-in background picture, in pixels (0: missing or not decoded; 1.5.0)
    int panelMetalHeight() const;
    void clickBendOctave();   // test tool: the matrix's OCTAVE button (1.4.16)
    float bendModeMargin() const;   // test tool: the narrowest space beside a SMOOTH / CHROMATIC / SCALE label (1.4.17)
    bool isHelpShown() const;
    void showAbout (bool shown);                       // the "i" button's About card
    bool isAboutShown() const;
    std::vector<std::array<float, 2>> aboutCentres() const;        // 1.6.9: the middle of the title, the card's name link, its "here" button
    void onLink (std::function<void (const std::string&)> open);   // ... and what opens a link (instead of the browser)
    bool morphKnobShown (int oscillator) const;   // 1.4.11: MORPH (not PW) in that oscillator's cell
    float wheelTargetOf (const std::string& paramId) const;   // 1.6.2: where the mod wheel takes that knob (0..1; -1 none)
    int pressureDotsOn (const std::string& paramId) const;    // 1.7.0: the dots (pressed keys) that control shows (-1: not a knob or slider)
    std::array<int, 6> mixerMeters() const;   // 1.7.0: lit steps (of 40) of OSC 1-3, NOISE, the output's L and R
    int waveDisplayPoints() const;        // 1.4.13: points in the header waveform's last trace
    float waveDisplayHeight() const;      // ... and how tall it is (0..1 of its screen)
    static int shapeBuildCount();                      // vector shapes built so far (idle ticks must build none)
    bool isModMatrixShown() const;

    // PRESET menu: open / close (as Escape would), its state, choosing an item (as a click would: item id =
    // factory preset index + 1, or userIdBase + i).
    static constexpr int userIdBase = 10000;
    bool openPresetMenu();
    bool isPresetMenuOpen() const;
    void closePresetMenu();
    void choose (int itemId);
    std::string presetBoxText() const;                // the preset bar's name (1.4.14; the PRESET box's text before)
    // 1.4.14: the preset browser (PresetViews): groupings 0 ROLE, 1 CHARACTER; tabs; the factory index of each row;
    // the tab marked as the current preset's category in a grouping; a click on a row; < >; a User preset's x.
    std::string presetBarCategory() const;
    void setBrowserAxis (int axis);
    int browserAxis() const;
    int browserTab() const;
    std::string browserTabLabel (int axis, int tab) const;
    int browserMarkedTab (int axis) const;
    std::vector<int> browserRows() const;
    void browserClickRow (int row);
    void stepPreset (int direction);
    void deleteUserPreset (const std::string& name);   // as MOVE TO TRASH does
    void askToDelete (const std::string& name);        // as a click on its x does: the question (1.8.3)
    bool isDeleteAsked() const;
    struct MenuEntry { std::string text; bool ticked = false; std::vector<std::pair<std::string, bool>> items; };   // items: (text, ticked)
    std::vector<MenuEntry> presetMenu() const;        // the menu as it opens now

    // SAVE / SAVE AS and its dialogs.
    std::string saveButtonText() const;
    bool isSaveEnabled() const;
    void savePressed();
    enum class Dialog { none, overwrite, name, replace, error };
    Dialog openDialog() const;
    std::string dialogNameText() const;                // the name field's text (name dialog)
    void overwriteChosen (int result);                 // 1 overwrite, 2 save as new, 0 cancel
    void nameChosen (int result, const std::string& name);   // 1 save, 0 cancel
    void replaceChosen (int result, const std::string& name);

    // The voice monitor's columns as it shows them: (note, state 0 free / 1 held / 2 release), in pitch order.
    std::vector<std::pair<int, int>> voiceMonitorColumns() const;

    // A picture of the panel (scale 2 = Retina), as PNG bytes; empty if it could not be drawn.
    std::vector<unsigned char> snapshotPNG (float scale);

    struct Page;

private:
    MugSynthMS& plugin;
    std::unique_ptr<Page> page;
    Page& ensurePage() const;
};

} // namespace mug::ms
