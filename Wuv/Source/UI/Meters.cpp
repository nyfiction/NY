#include "Meters.h"
#include "Core/Chain.h"
#include "Theme.h"
#include "Core/Loudness.h"
#include "Core/Text.h"
#include <algorithm>
#include <cmath>

namespace wuv
{
namespace
{
constexpr float floorDb = -60.0f;
float dbToFrac (float db) { return std::clamp ((db - floorDb) / -floorDb, 0.0f, 1.0f); }

// A symmetric Hann window of n points, scaled so that its average is 1
std::vector<float> normalisedHann (int n)
{
    std::vector<float> w ((size_t) n);
    double sum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * fx::pi * i / (n - 1)));
        sum += w[(size_t) i];
    }
    const float scale = sum > 0.0 ? (float) (n / sum) : 1.0f;
    for (auto& v : w) v *= scale;
    return w;
}
}

Meters::Meters (Player& p) : player (p)
{
    addAndMakeVisible (outputButton);
    outputButton.setTooltip ("Where Wuv plays the sound: the output device and its channels");
    outputButton.onClick = [this] { if (onOutputDevice) onOutputDevice(); };
    for (int c = 0; c < 2; ++c)
    {
        auto& b = soloButtons[c];
        addChildComponent (b);
        b.setColours (colours::button, colours::cream, {}, colours::creamText);   // a switch: dark, cream when on
        b.setFont (uiFont (9.0f, true));
        b.setTooltip (c == 0 ? "Solo the left channel: hear it alone, in both ears (click again for both)"
                             : "Solo the right channel: hear it alone, in both ears (click again for both)");
        b.onClick = [this, c] { setSolo (player.soloChannel() == c ? -1 : c); };
    }
    scratch.resize ((size_t) fftSize * 2);
    window = normalisedHann (fftSize);
    spectrum.fill (-90.0f);
    for (auto& c : channelSpectrum) c.fill (-90.0f);
    startTimerHz (30);
}

void Meters::setSolo (int channel)
{
    player.setSolo (channel);
    soloFor = player.document();
    for (int c = 0; c < 2; ++c) soloButtons[c].setToggleState (channel == c);
}

void Meters::timerCallback()
{
    {   // the Solo keys: only for a stereo file; another tab turns the solo off
        auto* d = player.document();
        const bool stereo = d != nullptr && d->numChannels() >= 2;
        if (d != soloFor && player.soloChannel() >= 0) setSolo (-1);
        for (auto& b : soloButtons) if (b.isVisible() != stereo) b.setVisible (stereo);
    }
    if (frozen) return;
    const auto m = player.takeMeter();
    channels = m.channels;
    for (int c = 0; c < 2; ++c)
    {
        const float db = toDb (m.peak[c]);
        const float rdb = toDb (m.rms[c]);
        bar[c] = std::max (std::isfinite (db) ? db : -100.0f, bar[c] - 1.5f);          // ~45 dB/s fall
        rmsBar[c] = std::max (std::isfinite (rdb) ? rdb : -100.0f, rmsBar[c] - 1.0f);
        if (db >= hold[c]) { hold[c] = db; holdTicks[c] = 45; }
        else if (--holdTicks[c] <= 0) hold[c] = std::max (-100.0f, hold[c] - 1.0f);
        maxPeak = std::max (maxPeak, m.peak[c]);
        if (m.peak[c] >= 0.999f) clipped[c] = true;   // the clip LED stays lit until a click
    }
    lufs = m.shortTermLufs;
    measureSpectrum (-1, spectrum);
    // (2026-12-17) a recording treated as two microphones: each side's spectrum too
    if (auto shapes = eqShapesNow ? eqShapesNow() : nullptr; shapes != nullptr && shapes->twoSides)
        for (int c = 0; c < 2; ++c) measureSpectrum (c, channelSpectrum[(size_t) c]);
    repaint();
}

// the spectrum of the last fftSize samples (the mix, or one channel): windowed, then each bin's magnitude (the forward
// FFT, unscaled), the loudest bin in each band, falling 2 dB a tick
void Meters::measureSpectrum (int channel, std::array<float, bands>& into)
{
    std::fill (scratch.begin(), scratch.end(), 0.0f);
    player.copyRecent (scratch.data(), fftSize, channel);
    for (int i = 0; i < fftSize; ++i) scratch[(size_t) i] *= window[(size_t) i];
    fft.forward (scratch.data());
    for (int k = 0; k <= fftSize / 2; ++k)   // (bin k's magnitude into place k: k < 2k, so nothing unread is overwritten)
        scratch[(size_t) k] = std::hypot (scratch[(size_t) (2 * k)], scratch[(size_t) (2 * k + 1)]);
    const double rate = player.deviceRate();
    const double lo = 40.0, hi = std::min (20000.0, rate * 0.5);
    for (int b = 0; b < bands; ++b)
    {
        const double f0 = lo * std::pow (hi / lo, (double) b / bands), f1 = lo * std::pow (hi / lo, (double) (b + 1) / bands);
        const int i0 = std::clamp ((int) (f0 / rate * fftSize), 1, fftSize / 2 - 1);
        const int i1 = std::clamp ((int) (f1 / rate * fftSize) + 1, i0 + 1, fftSize / 2);
        float mx = 0.0f;
        for (int i = i0; i < i1; ++i) mx = std::max (mx, scratch[(size_t) i]);
        const float db = toDb (mx / (float) (fftSize / 4));   // a full-scale sine reads ~0 dB
        const float v = std::isfinite (db) ? db : -100.0f;
        into[(size_t) b] = v > into[(size_t) b] ? v : into[(size_t) b] - 2.0f;
    }
}

void Meters::showLevels (const float (&l)[3], const float (&r)[3])
{
    frozen = true;
    channels = 2;
    for (int c = 0; c < 2; ++c)
    {
        const auto& v = c == 0 ? l : r;
        bar[c] = v[0]; rmsBar[c] = v[1]; hold[c] = v[2];
        clipped[c] = v[2] >= 0.0f;
        maxPeak = std::max (maxPeak, std::pow (10.0f, std::min (v[0], v[2]) / 20.0f));
    }
    lufs = -14.6f;
    repaint();
}

void Meters::resized()
{
    // the same steps as paint: caption 16 + 8, the meters, 10, the readouts 46, then the button, centred
    auto r = getLocalBox().reduced (12);
    r.removeFromTop (16 + 8 + meterHeight() + 10 + 46 + buttonGap);
    const float w = 2 * 46 + 34 + 2 * 6;   // as wide as the readouts above it
    outputButton.setBounds (r.getX() + std::floor ((r.getWidth() - w) / 2), r.getY(), w, buttonH);
    // the Solo keys: beside the meters (2026-12-17, the owner: under them they shortened the meters), left of L and right
    // of R, their bottoms level with the meters' (the L / R labels over them, level with the meters' tops)
    auto all = getLocalBox().reduced (12);
    const float groupX = all.getX() + std::floor ((all.getWidth() - w) / 2);
    const float y = all.getY() + 16 + 8 + meterHeight() - soloH;   // (their bottoms level with the meters')
    for (int c = 0; c < 2; ++c)
        soloButtons[c].setBounds (c == 0 ? groupX - soloW - 6 : groupX + w + 6, y, soloW, soloH);
}

void Meters::mouseDown (const ui::Mouse&) { maxPeak = 0.0f; hold[0] = hold[1] = -100.0f; clipped[0] = clipped[1] = false; repaint(); }

void Meters::paint (ui::Painter& g)
{
    // 1.3.0: one steel plate behind this and the Notes under it (its lower edge is drawn there)
    ui::paintPlate (g, getLocalBox().withHeight (getHeight() + 20), 0.0f, { 610, getY() });
    auto r = getLocalBox().reduced (12);
    auto caption = [&] (ui::Box area, const std::string& t)
    {
        g.setColour (colours::muted);
        g.setFont (uiFont (11.0f, true));
        std::string upper = t;
        std::transform (upper.begin(), upper.end(), upper.begin(), [] (unsigned char ch) { return (char) std::toupper (ch); });
        g.drawText (upper, area, ui::Align::left);
    };
    caption (r.removeFromTop (16), "Levels");
    r.removeFromTop (8);
    // the levels give way to the transport section above and the notes below (0.17.0): 60-180 px
    const float meterH = meterHeight();   // 0.23.0: 90-180 (every mark fits at ~170); the spectrum shrinks first
    // 0.23.0 (the owner, design 3 of the mockup): two 46 px meters with the scale centred between them, a flat clip LED
    // over each meter (an empty frame until that channel clips; a click on the levels clears it), the readouts below
    // spanning exactly from L's left edge to R's right edge
    auto meters = r.removeFromTop (meterH);
    constexpr float meterW = 46, scaleW = 34, gapW = 6, ledH = 7, inset = 3;
    const float groupX = meters.getX() + std::floor ((meters.getWidth() - (2 * meterW + scaleW + 2 * gapW)) / 2);
    levelsSpan = { groupX, 0, 2 * meterW + scaleW + 2 * gapW, 0 };
    // (2026-12-17, the owner) no row under the meters: L / R beside them at their tops, the Solo keys beside them at
    // their bottoms (resized), so the meters run the full height
    auto leds = meters.removeFromTop (ledH);
    meters.removeFromTop (5);
    // the meter's colour follows the level: deep teal, teal to -12, amber from -9, red from -2 (one gradient fixed to
    // the scale; `alpha` fades all of it)
    const auto frameH = meters.getHeight();
    auto innerOf = [&] (ui::Box frame) { return frame.reduced (inset); };
    const auto sampleInner = innerOf (ui::Box (0.0f, meters.getY(), meterW, frameH));
    auto levelColours = [&] (float alpha)
    {
        auto a = [alpha] (ui::Color c) { return ui::withMultipliedAlpha (c, alpha); };
        // 1.1.0 (the owner's new look): LEDs, dim cream at the bottom to bright cream (1.1.1; amber in 1.1.0), red from -2
        auto grad = eacp::UI::Gradient::linear ({ 0.0f, sampleInner.getBottom() }, a (colours::ledLow),
                                                { 0.0f, sampleInner.getY() }, a (colours::ledRed));
        grad.addStop (dbToFrac (-24.0f), a (colours::ledMid));
        grad.addStop (dbToFrac (-4.0f), a (colours::ledHigh));
        grad.addStop (dbToFrac (-2.0f), a (colours::ledRed));
        return grad;
    };
    const float marks[] = { 0.0f, -6.0f, -12.0f, -18.0f, -24.0f, -36.0f, -48.0f };
    for (int c = 0; c < 2; ++c)
    {
        const float x = groupX + (float) c * (meterW + scaleW + 2 * gapW);
        const auto frame = ui::Box (x, meters.getY(), meterW, frameH);
        const auto inner = innerOf (frame);
        const bool live = true;   // 0.23.1 (the owner): a mono file plays on both L and R, and both meters show it
        // the clip LED: exactly as wide as the meter inside the frame
        const auto led = ui::Box (inner.getX(), leds.getY(), inner.getWidth(), ledH);
        // 1.1.0: a red LED, dark until that channel clips
        g.setColour (live && clipped[c] ? colours::ledRed : colours::ledRed.withAlpha (0.2f));
        g.fillRoundedRect (led, 1.5f);
        g.setColour (colours::field);
        g.fillRoundedRect (frame, 5.0f);
        g.setColour (colours::border);
        g.drawRoundedRect (frame.reduced (0.5f), 5.0f, 1.0f);
        g.setColour (colours::white.withAlpha (0.05f));   // faint grid at the scale's marks
        for (float db : marks)
            g.fillRect (frame.getX() + 1.0f, inner.getBottom() - inner.getHeight() * dbToFrac (db), frame.getWidth() - 2.0f, 1.0f);
        if (live)
        {
            g.save();
            g.raw().reduceClipRegion (inner, eacp::UI::CornerRadii::all (3.0f));
            auto upTo = [&] (float db) { return inner.withTop (inner.getBottom() - inner.getHeight() * dbToFrac (db)); };
            g.raw().setGradient (levelColours (0.1f));   // the unlit LEDs
            g.fillRect (inner);
            g.raw().setGradient (levelColours (0.6f));
            g.fillRect (upTo (bar[c]));                 // up to the peak: lighter
            g.raw().setGradient (levelColours (1.0f));
            g.fillRect (upTo (rmsBar[c]));              // up to the average (RMS): solid
            const auto peakArea = upTo (bar[c]);        // a soft sheen across the bar
            auto sheen = eacp::UI::Gradient::linear ({ inner.getX(), 0.0f }, colours::white.withAlpha (0.16f),
                                                     { inner.getRight(), 0.0f }, colours::black.withAlpha (0.18f));
            sheen.addStop (0.45f, colours::white.withAlpha (0.0f));
            g.raw().setGradient (sheen);
            g.fillRect (peakArea);
            g.raw().clearGradient();
            g.setColour (colours::field);   // the gaps between LED segments (every 4 pt, from the bottom)
            for (float y = inner.getBottom() - 4.0f; y > inner.getY(); y -= 4.0f)
                g.fillRect (inner.getX(), y, inner.getWidth(), 1.5f);
            if (hold[c] > floorDb)
            {
                g.setColour (ui::argb (0xfff4f6f8));
                g.fillRect (inner.getX(), inner.getBottom() - inner.getHeight() * dbToFrac (hold[c]) - 1.0f, inner.getWidth(), 2.0f);
            }
            g.restore();
        }
        g.setColour (colours::muted);
        g.setFont (uiFont (11.0f, true));
        const float labelX = c == 0 ? groupX - soloW - 6 : groupX + levelsSpan.getWidth() + 6;   // over the Solo key
        g.drawText (c == 0 ? "L" : "R", ui::Box (labelX, frame.getY(), soloW, 14), ui::Align::centred);
    }
    // the scale, between the meters: ticks on both sides, numbers right-aligned in their column (0, -06, -12 ...)
    {
        const float sx = groupX + meterW + gapW;
        const auto inner = innerOf (ui::Box (0.0f, meters.getY(), meterW, frameH));
        g.setFont (monoFont (10.0f));
        float lastY = -100.0f;
        for (float db : marks)
        {
            const float y = inner.getBottom() - inner.getHeight() * dbToFrac (db);
            if (y - lastY < 11.0f) continue;   // short meters: only the marks whose numbers fit
            lastY = y;
            g.setColour (colours::muted);
            g.fillRect (sx, y - 0.5f, 4.0f, 1.0f);
            g.fillRect (sx + scaleW - 4.0f, y - 0.5f, 4.0f, 1.0f);
            const int v = (int) -db;
            const auto t = v == 0 ? std::string ("0") : std::string ("\xe2\x88\x92") + text::padLeft (std::to_string (v), '0', 2);
            g.setColour (db == 0.0f || db == -12.0f ? ui::argb (0xffc9ced5) : colours::muted);
            g.drawText (t, ui::Box (sx + 5.0f, y - 6.0f, scaleW - 11.0f, 12.0f), ui::Align::right);
        }
    }
    r.removeFromTop (10);
    // readouts
    auto readouts = r.removeFromTop (46).withX (levelsSpan.getX()).withWidth (levelsSpan.getWidth());
    auto box = [&] (ui::Box b, const std::string& title, const std::string& value)
    {
        g.setColour (colours::field);
        g.fillRoundedRect (b, 6.0f);
        g.setColour (colours::border);
        g.drawRoundedRect (b.reduced (0.5f), 6.0f, 1.0f);
        auto in = b.reduced (6, 5);
        g.setColour (colours::muted);
        g.setFont (uiFont (10.5f));
        if (const float wide = g.textWidth (title); wide > in.getWidth() && wide > 0)   // a narrow box: a smaller caption, never cut
            g.setFont (uiFont (std::max (8.0f, 10.5f * in.getWidth() / wide)));
        g.drawText (title, in.removeFromTop (14), ui::Align::left, false);
        g.setColour (colours::text);
        g.setFont (monoFont (12.0f));
        g.drawText (value, in, ui::Align::left);
    };
    const float peakDb = toDb (maxPeak);
    box (readouts.removeFromLeft (std::floor (readouts.getWidth() / 2) - 3), "Peak", std::isfinite (peakDb) ? text::fixed (peakDb, 1) : "-inf");
    readouts.removeFromLeft (6);
    box (readouts, "Short LUFS", lufs > -70.0f ? text::fixed (lufs, 1) : "-inf");
    r.removeFromTop (buttonGap + buttonH);   // the Output Device button (a child component; see resized)
    r.removeFromTop (14);
    // spectrum: one box, or (2026-12-17, the owner) for a recording treated as two microphones one per side; the last
    // chain's EQ drawn over it - before the compressor a bright solid line, after it a dim dashed one (lightness and
    // dashes, not hue: the owner is hue-blind), +-12 dB around the middle; the key on the caption's line
    const auto shapes = eqShapesNow ? eqShapesNow() : nullptr;
    const bool withEq = shapes != nullptr && ! shapes->empty();
    const bool dual = withEq && shapes->twoSides;
    const ui::Color preColour = colours::ledHigh, postColour = ui::argb (0xff9a917f);
    {
        auto cap = r.removeFromTop (16);
        caption (cap, "Spectrum");
        if (withEq)
        {
            g.setFont (uiFont (9.0f));
            const float ky = cap.getCentreY(), kx = cap.getRight() - 112;
            g.setColour (preColour);
            g.fillRect (kx, ky - 0.9f, 10, 1.8f);
            g.setColour (ui::withMultipliedAlpha (colours::text, 0.8f));
            g.drawText ("before comp", ui::Box (kx + 13, ky - 6, 56, 12), ui::Align::left);
            g.setColour (postColour);
            g.drawDashedLine (kx + 70, ky, kx + 82, ky, 4, 3, 1.6f);
            g.setColour (ui::withMultipliedAlpha (colours::text, 0.8f));
            g.drawText ("after", ui::Box (kx + 85, ky - 6, 28, 12), ui::Align::left);
        }
    }
    r.removeFromTop (8);
    auto freqLabels = r.removeFromBottom (14);
    auto area = r.withHeight (std::min (r.getHeight(), 100.0f));
    const double lo = 40.0, hi = 20000.0;
    auto drawBox = [&] (ui::Box spec, const std::array<float, bands>& data, int side, const char* label)
    {
        g.setColour (colours::field);
        g.fillRoundedRect (spec, 6.0f);
        g.setColour (colours::border);
        g.drawRoundedRect (spec.reduced (0.5f), 6.0f, 1.0f);
        auto bars = spec.reduced (6);
        const float bw = bars.getWidth() / bands;
        for (int b = 0; b < bands; ++b)
        {
            const float frac = std::clamp ((data[(size_t) b] + 90.0f) / 90.0f, 0.0f, 1.0f);
            if (frac <= 0.0f) continue;
            g.setColour (colours::accent.withAlpha (0.45f + 0.5f * frac));
            g.fillRect (bars.getX() + (float) b * bw + std::min (1.0f, bw * 0.2f), bars.getBottom() - bars.getHeight() * frac,
                        bw - 2 * std::min (1.0f, bw * 0.2f), bars.getHeight() * frac);
        }
        if (withEq)
        {
            constexpr int points = 64;
            const float mid = bars.getCentreY(), half = bars.getHeight() / 2 - 2;
            g.setColour (ui::withMultipliedAlpha (colours::muted, 0.25f));
            g.fillRect (bars.getX(), mid - 0.5f, bars.getWidth(), 1.0f);   // 0 dB: a faint plain line (dashes are "after")
            for (bool post : { false, true })
            {
                // (the owner) "after" is always drawn - flat when nothing came after the compressor - and 4 pt lower, so
                // the two never hide each other
                const auto db = shapes->curve (side, post, points, lo, hi);
                const float shift = post ? 4.0f : 0.0f;
                ui::PathBuilder p;
                for (int i = 0; i < points; ++i)
                {
                    const float x = bars.getX() + bars.getWidth() * (float) i / (points - 1);
                    const float y = std::min (bars.getBottom(), mid + shift - std::clamp (db[(size_t) i] / 12.0f, -1.0f, 1.0f) * half);
                    if (i == 0) p.moveTo ({ x, y }); else p.lineTo ({ x, y });
                }
                if (post) { g.setColour (postColour); g.strokeDashed (p, 1.6f, 4, 3); }
                else { g.setColour (preColour); g.strokePath (p, 1.8f); }
            }
        }
        if (label != nullptr)
        {
            g.setColour (colours::muted);
            g.setFont (uiFont (10.0f, true));
            g.drawText (label, ui::Box (spec.getX() + 6, spec.getY() + 3, 14, 12), ui::Align::left);
        }
        g.setColour (colours::muted);
        g.setFont (monoFont (10.0f));
        const float ly = spec.getBottom() + 4;
        for (auto [f, t] : { std::pair { 100.0, "100" }, std::pair { 1000.0, "1k" }, std::pair { 10000.0, "10k" } })
        {
            const float x = bars.getX() + bars.getWidth() * (float) (std::log (f / lo) / std::log (hi / lo));
            g.drawText (t, ui::Box (x - 20.0f, ly, 40.0f, 12.0f), ui::Align::centred);
        }
    };
    (void) freqLabels;
    if (dual)
    {
        const float gap = 8, w = std::floor ((area.getWidth() - gap) / 2);
        drawBox (area.withWidth (w), channelSpectrum[0], 0, "L");
        drawBox (area.withTrimmedLeft (w + gap), channelSpectrum[1], 1, "R");
    }
    else drawBox (area, spectrum, 0, nullptr);
}
} // namespace wuv
