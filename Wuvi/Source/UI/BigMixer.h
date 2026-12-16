#pragma once
// The big mixer (the owner, 2026-12-15, from the mockup): a window of its own, opened by clicking a channel's name in
// the small mixer, with that channel chosen. One strip per audio source, then the Master; each strip, top to bottom
// as the sound goes: its name, Mono / Stereo, ... (a click on any free part of a strip chooses it; Shift- or Cmd-click
// adds or takes it away: several can be chosen, but the Master only alone - the owner, 2026-12-15),
// Mono / Stereo, three plug-in slots (Audio Unit effects; a click on one opens its window), the EQ's curve, the
// compressor and limiter, the pan, the fader with its meter, M and S. On the right, the first chosen channel in
// detail: the EQ's graph (its seven points dragged: frequency and gain; the wheel on a bell: its Q), the compressor
// (threshold, ratio, attack, release, make-up) and the limiter (ceiling); behind the EQ the sound's spectrum, and under
// the compressor its waveform; on the compressor's curve a dot at what it hears now, and its gain reduction beside
// it (the last 3 s), both after the channel (the owner, 2026-12-15).
//
// With several chosen, a control moved on any of them moves all of them by the same amount (dB added, frequencies
// and times multiplied); a switch sets them all; + Add plug-in adds the plug-in to each of them.
#include "App.h"
#include "PluginView.h"
#include "Kit/Window.h"
#include <EffectsCore/Analysis.h>
#include <functional>
#include <map>
#include <memory>
#include <optional>

namespace wuvi
{
class BigMixer : public ui::Component
{
public:
    explicit BigMixer (App&);
    ~BigMixer() override;
    // Chooses this channel alone (an audio source's id, or "master")
    void choose (const std::string& channelId);
    const std::vector<std::string>& chosen() const { return selection; }
    void meters();   // the window's timer
    void paint (ui::Painter&) override;
    void mouseDown (const ui::Mouse&) override;
    void mouseDrag (const ui::Mouse&) override;
    void mouseUp (const ui::Mouse&) override;
    void mouseDoubleClick (const ui::Mouse&) override;
    void mouseWheelMove (const ui::Mouse&) override;
    bool wantsWheel() const override { return true; }
    static constexpr float stripW = 188, detailW = 540;
    // a plug-in's own window (a click on its slot)
    void openPlugin (const std::string& slotId);
    void closePlugins();

private:
    // What a click can do: a box, and what happens on a press, a drag, a double click, the wheel
    struct Hit
    {
        ui::Box box;
        std::function<void (const ui::Mouse&)> down, drag, up;
        std::function<void()> twice;
        std::function<void (float)> wheel;
    };
    std::vector<Hit> hits;   // made while painting (what's shown is what can be clicked)
    int held = -1;           // the hit being dragged
    std::optional<Hit> heldHit;   // (a copy: the list is made again at every repaint)

    App& app;
    std::vector<std::string> selection;
    std::map<std::string, float> levels, reductions;
    float scrollX = 0;
    struct PluginWindow { std::unique_ptr<PluginView> view; std::unique_ptr<ui::Window> window; };
    std::map<std::string, PluginWindow> pluginWindows;

    // a channel: its strip, fader, mute, solo (null for the Master), channels (null for the Master: its mono switch)
    struct Ch
    {
        std::string id, name;
        bool master = false;
        ChannelStrip* strip = nullptr;
        double* gain = nullptr;
        bool* mute = nullptr;
        bool* solo = nullptr;
        AudioSource* source = nullptr;
    };
    std::vector<Ch> channels();
    std::optional<Ch> find (const std::string& id);
    std::vector<Ch> chosenChannels();
    bool isChosen (const std::string& id) const;

public:
    // a setting of the strip (public for the knobs' table)
    struct Param
    {
        double lo, hi, def;
        bool ratio;   // moves in ratios (frequencies, times, the ratio); else by adding
        std::function<double& (ChannelStrip&)> ref;
    };
private:
    // Channel `id`'s setting `p` to `v`; if `id` is chosen, every chosen channel moves by the same amount (dB added,
    // frequencies multiplied), each kept in range
    void move (const std::string& id, const Param& p, double v);
    void changed (bool structural);
    float dragAnchor = 0;   // (a drag's last position)

    void paintStrip (ui::Painter&, const Ch&, ui::Box, int track);
    void paintDetail (ui::Painter&, ui::Box);
    void knob (ui::Painter&, ui::Box, const std::string& label, const std::string& value, const Param&, const ChannelStrip&);
    void addPlugin (const ui::Mouse&);
    void pick (const std::string& id, bool add);   // a click on a strip (add: Shift / Cmd)
    // the shown channel's sound: its waveform (each column's lowest / highest) and spectrum
    std::vector<float> waveLow, waveHigh, samples;
    bool waveLive = false;
    std::string analysed;   // the channel they're of
    fx::SpectrumAnalyzer spectrum { 12, 200 };
    double lastAnalysis = 0;
    float compIn = -120;   // what the shown channel's compressor hears (dBFS)
    ui::Watch alive;
};

// The big mixer's window: made the first time, kept (hidden when closed)
class BigMixerWindow
{
public:
    explicit BigMixerWindow (App& app) : mixer (app) {}
    void open (const std::string& channelId);
    BigMixer& content() { return mixer; }
    bool isOpen() { return window != nullptr && window->isVisible(); }
private:
    BigMixer mixer;
    std::unique_ptr<ui::Window> window;
};
} // namespace wuvi
