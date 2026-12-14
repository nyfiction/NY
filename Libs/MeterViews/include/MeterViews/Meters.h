// LevelMeter: a vertical level bar (dBFS: green, then yellow near the top), the held peak as a line, a clip light,
// an optional scale. GainReductionMeter: a bar hanging down from 0 dB as a compressor or limiter turns the sound
// down, the deepest recent reduction as a line and a number. Both are fed by the app's timer (EffectsCore's
// PeakMeter keeps the ballistics).
#pragma once

#include "MeterViews/Theme.h"
#include <string>

namespace meterviews
{
class LevelMeter : public eacp::UI::Component
{
public:
    explicit LevelMeter (Theme theme = {});
    float topDb = 6.0f, bottomDb = -60.0f;
    bool showScale = true;   // numbers to the bar's left (needs ~18 px)
    std::string caption;     // under the bar ("IN")
    void setLevels (float levelDb, float heldDb, bool clipped);
    void paint (eacp::UI::Graphics& g) override;
private:
    Theme theme;
    float level = -120.0f, held = -120.0f;
    bool clip = false;
};

class GainReductionMeter : public eacp::UI::Component
{
public:
    explicit GainReductionMeter (Theme theme = {});
    float rangeDb = 24.0f;
    std::string caption;     // ("GR")
    void setReduction (float reductionDb, float heldDb, bool active);   // positive dB of reduction
    // (1.5.0) A second reading in its own colour, for a stage just before the one metered (Ox: Duck before the
    // limiter), shown while `shown` even when the first is inactive. sideBySide: the bar splits in two, the first left,
    // the second right, the second's held number replacing the caption in its colour; else stacked: the second from
    // 0 dB, the first continuing under it (they add up), the number their total.
    void setSecond (float reductionDb, float heldDb, bool shown);
    Colour secondColour = Colour::fromARGB (0xff7fb8c4);
    bool sideBySide = true;
    void paint (eacp::UI::Graphics& g) override;
private:
    Theme theme;
    float reduction = 0.0f, held = 0.0f, second = 0.0f, secondHeld = 0.0f;
    bool active = true, secondShown = false;
};
} // namespace meterviews
