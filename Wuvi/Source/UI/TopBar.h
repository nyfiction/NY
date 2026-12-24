#pragma once
// The top bar: the "NY | Wuvi" title and the general settings: format, frame rate (only rates every camera in the
// active shots supports), audio format, the recordings folder, and more (bit rate, sample rate) behind the gear.
// (The Record button, the time and the shot count are on the shot row below it: the owner, 2026-12-13.)
#include "App.h"
#include "Credits.h"

namespace wuvi
{
// The Record button (every active shot): a large rounded rectangle, red outline; while recording, filled red, "Stop"
class RecordButton : public ui::Component
{
public:
    std::function<void()> onClick;
    bool recording = false;
    void paint (ui::Painter&) override;
    void mouseUp (const ui::Mouse&) override { if (isEnabled() && onClick) onClick(); }
    void mouseEnter (const ui::Mouse&) override { over = true; repaint(); }
    void mouseExit (const ui::Mouse&) override { over = false; repaint(); }
private:
    bool over = false;
};

// The "?" that opens the Getting Started guide (the owner, 2026-12-22: tiny, out of the other controls' way)
class GuideKey : public ui::Component
{
public:
    void paint (ui::Painter&) override;
    void mouseUp (const ui::Mouse&) override;
    void mouseEnter (const ui::Mouse&) override { over = true; repaint(); }
    void mouseExit (const ui::Mouse&) override { over = false; repaint(); }
private:
    bool over = false;
};

class TopBar : public ui::Component
{
public:
    explicit TopBar (App&);
    void refresh();                  // from the project (formats, rates offered, folder)
    void setRates (const std::vector<int>& offered);
    void paint (ui::Painter&) override;
    void resized() override;
    static constexpr float height = 56;
    void pressTitle() { if (title.onClick) title.onClick(); }   // (checks)
private:
    App& app;
    ui::ComboBox format, rate, audio;
    ui::Label formatLabel { "Format" }, rateLabel { "Frame rate" }, audioLabel { "Audio" }, tracksLabel { "Tracks" };
    ui::TextButton separate { "Separate" }, mix { "Mix" };   // the files' sound: a track per source, or the mix
    ui::TextButton folder, gear;
    GuideKey guide;
    TitleKey title;                  // (NY | wuvi RECORDER: a click opens the credits)
    std::vector<int> offered;
    void chooseFolder();
    void showMore();
};
} // namespace wuvi
