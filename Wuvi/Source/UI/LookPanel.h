#pragma once
// The camera look, the same for every shot (the owner, 2026-12-13 / 14; global since 2026-12-15), at the right of the bottom bar: LOOK and Match cameras with
// their switches at the left, Disco and Jazz (the colours moving to the shot's sound) at the right, and every look as a small live thumbnail (the shot's main camera - the largest shown - with
// that look; the sample scene when there's no camera), a click choosing it (and turning Look on); at the right, a
// column of knobs: brightness, contrast, hue, saturation (Look on or off; a double-click resets one). Cameras only: the
// displays, apps, windows and texts keep their colours.
#include "App.h"
#include "Engine/Engine.h"

namespace wuvi
{
class LookPanel : public ui::Component, private ui::Timer
{
public:
    explicit LookPanel (App&);
    void refresh();
    // A new picture of the shot's main camera (from the engine): the thumbnails are made again from it
    void setSource (const LookSource&);
    void forget() { source = {}; sourceShot.clear(); sampleThumbs(); }   // (another project: its shots have the same ids)
    // Match being worked out (from the engine, every tick): "Matching..." and a turning arc after its name
    void setMatching (bool on);
    void holdCurve() { showCurve(); curveUntil += 1e6; }   // (snapshots: the tone curve shown)
    void paint (ui::Painter&) override;
    void resized() override;
    void mouseUp (const ui::Mouse&) override;
    static constexpr float width = 440;
private:
    App& app;
    ui::SwitchButton onOff { "OFF" };
    ui::SwitchButton match { "OFF" };   // Match, under ON (two cameras shown, or more)
    ui::SwitchButton disco { "OFF" }, jazz { "OFF" };   // (with Look on; one at a time)
    ui::Knob brightness { "Brightness" }, contrast { "Contrast" }, hue { "Hue" }, saturation { "Saturation" };
    // the second column, smaller (the owner, 2026-12-21): the tone curve; while one turns (and a moment after) the
    // curve they make covers the looks
    ui::Knob highlights { "Highlights" }, midtones { "Midtones" }, shadows { "Shadows" }, blacks { "Blacks" };
    double curveUntil = 0;   // (seconds: shown until then, fading out over its last 0.4 s)
    void showCurve();
    void drawCurve (ui::Painter&, ui::Box, float alpha);
    void timerCallback() override;
    LookSource source;                           // (the last camera picture: the thumbnails are made again from it)
    void makeThumbs();
    float contentRight() const;                  // (where the knobs' column begins)
    std::vector<eacp::Graphics::Image> thumbs;   // one per look (look::presets() order)
    bool live = false;                           // (from a camera; else the sample scene)
    bool matching = false;
    int spin = 0;                                // (the arc's turn)
    std::string sourceShot;                      // (the shot the live thumbnails show)
    int cameraCount (bool shownOnly = false) const;
    bool canMatch() const { return cameraCount (true) >= 2; }   // (muted cameras don't count, the owner 2026-12-21)
    // the Look panel's settings: the project's, every shot the same (the owner, 2026-12-15)
    CameraLook& cl() const { return const_cast<App&> (app).project().settings.cameraLook; }
    bool hasCamera() const;
    ui::Box cell (int i) const;
    void sampleThumbs();
};

// One preset's sample picture (w x h)
eacp::Graphics::Image lookSample (const std::string& presetId, int w, int h);
} // namespace wuvi
