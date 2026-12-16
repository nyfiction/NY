#pragma once
// The shot's audio mixer: one narrow strip per audio source (the owner: half the mockup's width), each with a meter,
// a fader (the level written to its track; double-click: 0 dB), mute, solo (monitoring only), and its track number;
// then the Monitor strip: on / off, its volume, its meter (the shot shown, to the output chosen under the ••• menu);
// then the mix's waveform, moving (the owner, 2026-12-15: the last 3 s of the shot's mix, as the file's Mix track),
// filling the rest. Wider than the panel: a scrollbar at the bottom (drag it, or the wheel / trackpad).
// Since 0.3.0 (the owner, 2026-12-15): the project's sound (the same in every shot), a Master strip before Monitor
// (the Mix track and monitoring; its fader, mute and meter), and each channel's name is a button: a click opens the
// big mixer with that channel chosen.
#include "App.h"
#include <map>

namespace wuvi
{
class MixerPanel : public ui::Component
{
public:
    explicit MixerPanel (App&);
    void refresh() { repaint(); }
    float level (const std::string& channelId) const
    {
        if (channelId == "master") return masterLevel;
        const auto it = levels.find (channelId);
        return it != levels.end() ? it->second : 0.f;
    }
    void meters();   // the latest peaks (the window's timer)
    void paint (ui::Painter&) override;
    void mouseDown (const ui::Mouse&) override;
    void mouseDrag (const ui::Mouse&) override;
    void mouseUp (const ui::Mouse&) override;
    void mouseDoubleClick (const ui::Mouse&) override;
    void mouseMove (const ui::Mouse&) override;
    void mouseExit (const ui::Mouse&) override;
    void mouseWheelMove (const ui::Mouse&) override;
    bool wantsWheel() const override { return overflow() > 0; }
private:
    // (the monitor's strip has the id "monitor": its fader is the monitoring volume, its button turns it on)
    // ("master": the Master)
    struct Strip { std::string id; ui::Box box, title, fader, mute, solo, meter; int track; };
    std::string hoverTitle;   // the channel whose name is pointed at
    float masterLevel = 0;
    std::vector<Strip> strips() const;
    // the strips' and the wave's total width, unscrolled; past the panel's width: how much (the scrollbar shows)
    float contentWidth() const;
    float overflow() const { return std::max (0.f, contentWidth() - getWidth()); }
    float stripsBottom() const;          // (above the scrollbar when it shows)
    ui::Box waveBox() const;             // the waveform (scrolled)
    ui::Box scrollTrack() const, scrollThumb() const;
    void scrollTo (float x);
    float scrollX = 0, scrollGrab = -1;  // (scrollGrab: where the thumb was held, while dragging it)
    std::vector<float> waveLow, waveHigh;
    bool waveLive = false;
    static float dbToPos (double db);   // 0..1 along the fader
    static double posToDb (float pos);
    App& app;
    std::map<std::string, float> levels;   // the meters (0..1, falling)
    std::string dragging;
    float monitorLevel = 0;
    double& gainOf (const std::string& id, bool& ok);
    double dragStartDb = 0;
    float dragStartY = 0;
};
} // namespace wuvi
