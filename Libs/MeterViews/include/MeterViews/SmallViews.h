// Small live displays (1.1.0): SaturationView (a saturation curve with where the sound is on it, and the harmonics it
// adds), LoudnessView (short-term loudness and true peak) and CorrelationView (how alike left and right are). Fed by
// the app's timer, e.g. from EffectsCore's DriveView / harmonicsOf, LoudnessMeter and CorrelationMeter.
#pragma once

#include "MeterViews/Theme.h"
#include <functional>
#include <string>
#include <vector>

namespace meterviews
{
class SaturationView : public eacp::UI::Component
{
public:
    explicit SaturationView (Theme theme = {});
    std::function<float (float input)> curve;     // output for an input, both -1..1 (full scale)
    void curveChanged();
    // the input's level now (linear, 0..1), and the 2nd / 3rd harmonics added (dB under the fundamental);
    // active = false: drawn dim (bypassed)
    void setLive (float inputPeak, float secondDb, float thirdDb, bool active);
    float floorDb = -80.0f, topDb = -10.0f;       // the harmonic bars' range
    void paint (eacp::UI::Graphics& g) override;
    void resized() override { curveChanged(); }
private:
    Theme theme;
    eacp::UI::PathShape line { *this };
    float level = 0.0f, second = -120.0f, third = -120.0f;
    bool live = false;
    eacp::UI::Rect curveArea() const;
};

class LoudnessView : public eacp::UI::Component
{
public:
    explicit LoudnessView (Theme theme = {});
    void setValues (float shortTermLufs, float truePeakDb, bool active);   // <= -70 LUFS shows "-inf"
    // 1.4.0: the output's loudness against the input's (LU), shown in place of "LUFS (3 s)" as "LUFS  +3.1 vs in";
    // shown = false (or either side silent) brings the plain caption back
    void setDelta (float lu, bool shown);
    void paint (eacp::UI::Graphics& g) override;
private:
    Theme theme;
    float lufs = -120.0f, peak = -120.0f, delta = 0.0f;
    bool live = true, deltaShown = false;
};

// GateView (1.3.0): a gate's or expander's last few seconds: the level its detector hears (a line), its threshold
// (dashed), shaded where it turned the sound down, and an OPEN / CLOSED light. Fed by the app's timer (push() once a
// tick: e.g. EffectsCore's DynamicsView detectorDb and the gain reduction).
class GateView : public eacp::UI::Component
{
public:
    explicit GateView (Theme theme = {});
    float topDb = 0.0f, bottomDb = -80.0f;   // the level axis
    int historyLength = 120;                  // samples kept (4 s at 30 per second)
    void push (float levelDb, bool closed);   // the newest sample
    void setThreshold (float db, bool active);   // active = false: the gate is off (drawn dim, no light)
    void clearHistory();
    void paint (eacp::UI::Graphics& g) override;
    void resized() override { rebuild(); }
private:
    Theme theme;
    eacp::UI::PathShape levelLine { *this };
    std::vector<float> levels;
    std::vector<bool> shut;
    int newest = 0;
    float threshold = -60.0f;
    bool live = false;
    eacp::UI::Rect plot() const;
    void rebuild();
};

class CorrelationView : public eacp::UI::Component
{
public:
    explicit CorrelationView (Theme theme = {});
    std::string caption = "PHASE";
    void setValue (float correlation, bool stereo);   // -1..+1; not stereo: drawn dim at +1
    void paint (eacp::UI::Graphics& g) override;
private:
    Theme theme;
    float value = 1.0f;
    bool stereo = false;
};
} // namespace meterviews
