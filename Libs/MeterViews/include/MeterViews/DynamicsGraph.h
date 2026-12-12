// DynamicsGraph: a compressor's, gate's or limiter's static curve (output level against input level, the 1:1 line
// faint behind it) with a dot where the sound is now, and to its right the gain reduction over the last few seconds,
// hanging down from the top, newest on the right.
//
// The app supplies the curve as a function (dB out for dB in) and calls curveChanged() when settings move; it calls
// setLive() and pushReduction() from its timer.
#pragma once

#include "MeterViews/Theme.h"
#include <functional>
#include <string>
#include <vector>

namespace meterviews
{
class DynamicsGraph : public eacp::UI::Component
{
public:
    explicit DynamicsGraph (Theme theme = {});

    std::function<float (float inputDb)> curveDb;
    float lowDb = -60.0f;                // the curve's range: lowDb .. 0 dB on both axes
    float reductionRangeDb = 24.0f;      // the history's depth
    float minHistoryWidth = 0.0f;        // 1.2: keep the history at least this wide (a narrow graph: the curve no longer square)
    int historyLength = 150;             // samples kept (5 s at 30 per second)
    std::string title;                   // drawn small in the curve's corner ("COMP")

    void curveChanged();
    void setThreshold (float db, bool shown = true);
    // where the sound is (the detector's level and what comes out); active = false: drawn dim (bypassed)
    void setLive (float inputDb, float outputDb, bool active);
    void pushReduction (float reductionDb);   // positive dB of reduction, the newest sample
    void clearHistory();

    void paint (eacp::UI::Graphics& g) override;
    void resized() override;

    eacp::UI::Rect curveArea() const;
    eacp::UI::Rect historyArea() const;

private:
    Theme theme;
    eacp::UI::PathShape curveLine { *this }, unityLine { *this }, historyFill { *this };
    std::vector<float> history;
    int newest = 0;
    float threshold = 0.0f, liveIn = -120.0f, liveOut = -120.0f;
    bool thresholdShown = false, live = false;
    void rebuildHistory();
};
} // namespace meterviews
