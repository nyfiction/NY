#pragma once
// The shot's audio mixer: one narrow strip per audio source (the owner: half the mockup's width), each with a meter,
// a fader (the level written to its track; double-click: 0 dB), mute, solo (monitoring only), and its track number;
// then the Monitor strip: on / off, its volume, its meter (the shot shown, to the output chosen under the ••• menu).
#include "App.h"
#include <map>

namespace wuvi
{
class MixerPanel : public ui::Component
{
public:
    explicit MixerPanel (App&);
    void refresh() { repaint(); }
    void meters();   // the latest peaks (the window's timer)
    void paint (ui::Painter&) override;
    void mouseDown (const ui::Mouse&) override;
    void mouseDrag (const ui::Mouse&) override;
    void mouseUp (const ui::Mouse&) override;
    void mouseDoubleClick (const ui::Mouse&) override;
private:
    // (the monitor's strip has the id "monitor": its fader is the monitoring volume, its button turns it on)
    struct Strip { std::string id; ui::Box box, fader, mute, solo, meter; int track; };
    std::vector<Strip> strips() const;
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
