#pragma once
// The right-hand panel: L / R level meters (peak bar, RMS, peak hold), the peak and short-term loudness readouts,
// and a spectrum of what is playing. 0.29.0 (the owner): an Output Device button under the readouts, centred.
// 0.45.0: on Wuv's UI kit; the spectrum's FFT is EffectsCore's (a Hann window of our own before it).
#include "Kit/Widgets.h"
#include <EffectsCore/Dsp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include "Audio/Player.h"

namespace wuv
{
class Meters : public ui::Component, private ui::Timer
{
public:
    explicit Meters (Player&);
    static constexpr int preferredHeight = 452, minimumHeight = 342;   // levels shrink first (0.17.0); +36 for the button (0.29.0)
    std::function<void()> onOutputDevice;   // the Output Device button
    void paint (ui::Painter&) override;
    void resized() override;
    void mouseDown (const ui::Mouse&) override;   // a click resets the peak hold, the Peak readout and the clip LEDs
    // for --snapshot --meters: these levels (peak, RMS, hold in dB per channel; a hold >= 0 lights the clip LED), held
    void showLevels (const float (&l)[3], const float (&r)[3]);
private:
    Player& player;
    float bar[2] { -100.0f, -100.0f }, rmsBar[2] { -100.0f, -100.0f }, hold[2] { -100.0f, -100.0f }, maxPeak = 0.0f;
    int holdTicks[2] {};
    bool clipped[2] {};                   // the clip LEDs (0.23.0): lit until a click
    ui::Box levelsSpan;
    ui::TextButton outputButton { "Output Device" };
    static constexpr int buttonGap = 10, buttonH = 26;
    float meterHeight() const { return std::clamp (std::floor (getHeight()) - 272, 90.0f, 180.0f); }   // 0.23.0: 90-180; the spectrum shrinks first
    bool frozen = false;      // L's left edge to R's right edge: the readouts line up with it
    float lufs = -100.0f;
    int channels = 2;
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder, bands = 28;
    fx::RealFFT fft { fftOrder };
    std::vector<float> window;   // Hann (symmetric), fftSize points
    std::array<float, bands> spectrum {};
    std::vector<float> scratch;
    void timerCallback() override;
};
} // namespace wuv
