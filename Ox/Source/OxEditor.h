// Ox's panel on eacp, in Mug Synth's look (steel plates and sides, amber captions, knurled knobs): the sections in
// signal order, top row INPUT | FILTERS | EQ (a graph with the live spectrum before and after, and a handle per band to
// drag), bottom row GATE | COMPRESSOR (its curve with the live level, and gain reduction over time) | DRIVE | LIMITER |
// OUTPUT, with level and gain-reduction meters. Every control reads and writes the plug-in's parameters with host
// gestures (automation records them); a 30 Hz timer keeps the panel in step. Displays: MeterViews; analysis:
// EffectsCore.
#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace eacp::Graphics
{
class View;
}

namespace ox::plugin
{
class OxPlugin;

class OxEditor final : public MakeASound::Editor
{
public:
    explicit OxEditor (OxPlugin& plugin);
    ~OxEditor() override;

    eacp::Graphics::View& view() override;
    MakeASound::EditorSize initialSize() const override;
    void onAttached() override;
    void onRemoved() override;

    // ---- tests -------------------------------------------------------------------------------------------------
    void tick (float seconds = 1.0f / 30.0f);          // one pass of the timer
    bool showsParameter (const std::string& path) const;   // a control for "Compressor/Threshold"
    std::vector<unsigned char> snapshotPNG (float scale); // a picture of the panel (PNG)
    void editQuickInFull();                                // "Edit in full", confirmed
    void touchQuickFader (int fader, bool held);           // Quick's GATE / COMP / GAIN fader (0-2) held or let go
    std::pair<int, int> size() const;                      // the panel now (the VOICE column shown or not)
    void choosePreset (int factoryIndex);                  // as a click in the browser
    std::string presetLabel() const;                       // the bar's text ("VOCAL Clean Lead *")
    void openPresetBrowser (int tab);                      // (for its picture)
    void openPolarityDialog (int reference = -1);          // (0.15.0) auto polarity's dialog, a reference chosen (tests)
    void clickPolarityDialog (bool startOrApply);          // its START / APPLY or CANCEL (tests)
    void clickPolarityReference (int slot);                // a click on a row's REF (tests)
    std::array<float, 4> dragPolarityDialog (float dx, float dy);   // drags its title (tests): the box after, x y w h,
                                                                    // and the panel's size
    void clickPolarityHalf (int side);                     // a click on the Ø key's L (1) or R (2) half (tests)
    bool sidesHintShown();                                 // the EQ display's L + R hint is up (tests)
    void clickSidesHint();                                 // its FIXES IT key (tests)
    bool saveUserPreset (const std::string& name, const std::string& folder);   // as SAVE, into a folder
    void useUserPresetFolder (const std::string& folder);
    bool tubeNoticeShown() const;   // (0.17.0) TUBE's first-time latency notice
    void closeTubeNotice();  // user presets from this folder (tests' pictures)
    std::vector<std::string> creditsProblems();   // (2026-12-24) the credits window tried with real clicks: what went wrong
    void showCredits (bool show);                 // (for its picture)

    struct Page;

private:
    OxPlugin& plugin;
    std::unique_ptr<Page> page;
    Page& ensurePage() const;
};
} // namespace ox::plugin
