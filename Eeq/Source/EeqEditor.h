// Eeq's panel on eacp, after Ox's (the owner, 2026-12-16: Ox's look, shifted only slightly towards blue; Ox's EQ graph
// with its live spectrum before and after). Top row: FILTERS (HPF, LPF: off by default) | the graph (the response as
// it is now, dynamic cuts moving, over the spectrum; a handle per band, coloured by what Learn found it to be: drag =
// frequency and cut, wheel = Q, double-click = flat) | LEARN (source, sensitivity, the button, what it is finding).
// Bottom row: the twelve BANDS, eight showing, scrolling sideways (on, kind, frequency, cut, Q, threshold, Static / Dynamic, Listen, what it cuts now) |
// MAIN (Depth, Output, Attack, Release). Every control writes the plug-in's parameters with host gestures; a 30 Hz
// timer keeps the panel in step and applies a finished Learn.
#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace eeq
{
class EeqPlugin;

class EeqEditor final : public MakeASound::Editor
{
public:
    explicit EeqEditor (EeqPlugin& plugin);
    ~EeqEditor() override;

    eacp::Graphics::View& view() override;
    MakeASound::EditorSize initialSize() const override;
    void onAttached() override;
    void onRemoved() override;

    // ---- tests -------------------------------------------------------------------------------------------------
    void tick (float seconds = 1.0f / 30.0f);             // one pass of the timer
    void setHeardWait (double seconds);                   // (0.9.1) live readings wait this long (by hand: 0)
    float shownCutDb (int band) const;                    // what a band's bar shows that it does now
    double shownCurveDb (float hz) const;                 // the graph's live curve
    const std::vector<float>& shownSpectrumAfter() const;
    void pressLearn();                                    // as a click on LEARN
    void pressClear();                                    // as a click on CLEAR
    void pressLearnAll();
    void showBand (int band);                             // scrolls the BANDS row to band (0-based), as a handle drag does
    float bandsScrolled() const;                          // how far the BANDS row is scrolled (points)                                 // as a click on LEARN ALL / STOP ALL
    std::vector<std::string> creditsProblems();           // the credits window tried with real clicks: what went wrong
    void showCredits (bool show);
    std::string allLabel() const;
    std::string note() const;                             // LEARN's note now
    std::vector<std::string> allRows() const;             // LEARN ALL's list ("Kick (here): 6 s")
    std::string learnLabel() const;                       // the button's text now
    bool showsParameter (const std::string& path) const;  // a control for "Band 3/Cut"
    std::vector<unsigned char> snapshotPNG (float scale);
    std::pair<int, int> size() const;

    struct Page;

private:
    EeqPlugin& plugin;
    std::unique_ptr<Page> page;
    Page& ensurePage() const;
};
} // namespace eeq
