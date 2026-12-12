#pragma once
// 1.0.2 (the owner): progress while a long render runs (applying a chain or an effect): what it is doing, which step,
// a bar, the time so far. It reads a RenderProgress the render fills in on its own thread.
// 1.0.5 (the owner: "the dialog appeared briefly, then disappeared, and the app froze"): no longer a separate window,
// which could end up behind the main window (a click on its title bar, another app and back) while the main window
// ignored input - it looked frozen. Now a card inside the main window over a dimmed view, as the About card and the
// web version: it can't go behind anything, and it takes the clicks. Shown after `showAfterMs` (a quick effect
// doesn't flash it); it can't be closed - it goes when the work ends.
#include "Theme.h"
#include "Core/Progress.h"
#include <functional>
#include <memory>

namespace wuv
{
class ProgressWindow final : public ui::Component, private ui::Timer
{
public:
    static constexpr int showAfterMs = 250;
    static constexpr float cardW = 440, cardH = 128;
    ProgressWindow();
    ~ProgressWindow() override;
    void start (std::string title, std::shared_ptr<RenderProgress>);   // (the parent keeps it as big as itself)
    void finish();
    // 1.0.6: go once `ready` says so (the new waveform drawn), checked each frame; at most `waitMs` later
    void finishWhen (std::function<bool()> ready, std::function<void()> gone);
    static constexpr int waitMs = 5000;
    void paint (ui::Painter&) override;
    void mouseDown (const ui::Mouse&) override {}   // (the clicks stop here while the work runs)
    // the card, drawn in `card` (also for --snapshot --progress)
    static void drawCard (ui::Painter&, const ui::Box& card, const std::string& title, int step, int steps, const std::string& stepName, double seconds);

private:
    void timerCallback() override;
    std::string title;
    std::shared_ptr<RenderProgress> progress;
    double started = 0.0;
    bool shown = false;
    std::function<bool()> ready;
    std::function<void()> gone;
    double waitingSince = 0.0;
};
} // namespace wuv
