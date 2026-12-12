#include "Spectrogram.h"
#include "Theme.h"
#include <EffectsCore/Dsp.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace wuv
{
namespace
{
constexpr double minLogHz = 30.0;
constexpr float twoPi = 2.0f * 3.14159265358979323846f;

// A colour as the picture's bytes (R, G, B, A)
void putPixel (std::uint8_t* at, ui::Color c)
{
    const auto v = c.toARGB();
    at[0] = (std::uint8_t) (v >> 16);
    at[1] = (std::uint8_t) (v >> 8);
    at[2] = (std::uint8_t) v;
    at[3] = 255;
}
}

ui::Color SpectrogramPainter::colourFor (float t)
{
    // dark -> deep purple -> teal (Wuv's accent) -> amber -> near white
    struct Stop { float at; std::uint32_t rgb; };
    static const Stop stops[] = { { 0.0f, 0xff0d0e11 }, { 0.25f, 0xff2a1846 }, { 0.5f, 0xff1d6e74 }, { 0.68f, 0xff2fbfa5 },
                                  { 0.85f, 0xffffb547 }, { 1.0f, 0xfffff3d6 } };
    t = std::clamp (t, 0.0f, 1.0f);
    for (size_t i = 1; i < std::size (stops); ++i)
        if (t <= stops[i].at)
        {
            const float k = (t - stops[i - 1].at) / (stops[i].at - stops[i - 1].at);
            return ui::argb (stops[i - 1].rgb).interpolatedWith (ui::argb (stops[i].rgb), k);
        }
    return ui::argb (stops[std::size (stops) - 1].rgb);
}

float SpectrogramPainter::yForFrequency (double hz, float height, double rate, const SpectrogramSettings& s)
{
    const double top = rate * 0.5;
    const double t = s.logFrequency ? std::log (std::max (hz, minLogHz) / minLogHz) / std::log (top / minLogHz) : hz / top;
    return (float) ((1.0 - std::clamp (t, 0.0, 1.0)) * height);
}

void SpectrogramPainter::paint (ui::Painter& g, ui::Box area, const AudioDocument& doc, int channel,
                                double viewStart, double spp, const SpectrogramSettings& s)
{
    const int w = (int) area.getWidth(), h = (int) area.getHeight();
    if (w <= 0 || h <= 0) return;
    const Key k { &doc, doc.changeCount(), channel, w, h, viewStart, spp, s };
    if (! (k == key) || ! image.isValid())
    {
        render (doc, channel, w, h, viewStart, spp, s);
        key = k;
    }
    g.drawImage (image, ui::Box { area.getX(), area.getY(), (float) w, (float) h });
}

void SpectrogramPainter::render (const AudioDocument& doc, int channel, int w, int h, double viewStart, double spp,
                                 const SpectrogramSettings& s)
{
    std::uint8_t* pixels = image.prepareForOverwrite (w, h);
    if (pixels == nullptr) return;
    const auto background = colourFor (0.0f);
    for (int i = 0; i < w * h; ++i) putPixel (pixels + (size_t) i * 4, background);
    const auto& audio = doc.audio();
    const int64 n = doc.numSamples();
    if (n == 0 || channel >= audio.numChannels()) return;
    const int order = std::clamp (s.fftOrder, 8, 15), size = 1 << order, bins = size / 2 + 1;
    fx::RealFFT fft (order);
    std::vector<float> window ((size_t) size), data ((size_t) size * 2), column ((size_t) bins), mags ((size_t) bins);
    double windowSum = 0.0;
    for (int i = 0; i < size; ++i)
    {
        window[(size_t) i] = 0.5f - 0.5f * std::cos (twoPi * (float) i / (float) size);
        windowSum += window[(size_t) i];
    }
    const float norm = (float) (2.0 / windowSum);
    const double rate = doc.sampleRate();
    // which bins each pixel row covers
    std::vector<int> rowLo ((size_t) h), rowHi ((size_t) h);
    std::vector<float> rowBin ((size_t) h);   // where a row narrower than a bin falls between two bins
    const double top = rate * 0.5;
    auto freqAt = [&] (double y)   // y from the top, in pixels
    {
        const double t = 1.0 - y / h;
        return s.logFrequency ? minLogHz * std::pow (top / minLogHz, t) : t * top;
    };
    for (int y = 0; y < h; ++y)
    {
        const double fHi = freqAt (y), fLo = freqAt (y + 1);
        rowLo[(size_t) y] = std::clamp ((int) std::floor (fLo / rate * size), 0, bins - 1);
        rowHi[(size_t) y] = std::clamp (std::max (rowLo[(size_t) y], (int) std::ceil (fHi / rate * size)), 0, bins - 1);
        rowBin[(size_t) y] = (fHi - fLo) / rate * size < 1.0 ? (float) (0.5 * (fHi + fLo) / rate * size) : -1.0f;
    }
    const float* p = audio.readChannel (channel);
    const int framesPerColumn = std::clamp ((int) std::lround (spp / (size / 4.0)), 1, 4);
    for (int x = 0; x < w; ++x)
    {
        const double s0 = viewStart + x * spp;
        if (s0 >= (double) n || s0 + spp <= 0) continue;
        std::fill (column.begin(), column.end(), 0.0f);
        for (int f = 0; f < framesPerColumn; ++f)
        {
            const int64 centre = (int64) (s0 + spp * (f + 0.5) / framesPerColumn);
            const int64 first = centre - size / 2;
            std::fill (data.begin(), data.end(), 0.0f);
            for (int i = 0; i < size; ++i)
            {
                const int64 at = first + i;
                if (at >= 0 && at < n) data[(size_t) i] = p[at] * window[(size_t) i];
            }
            fft.forward (data.data());   // unscaled: bins as (re, im) pairs
            for (int b = 0; b < bins; ++b)
                column[(size_t) b] = std::max (column[(size_t) b], std::hypot (data[(size_t) (2 * b)], data[(size_t) (2 * b + 1)]) * norm);
        }
        for (int y = 0; y < h; ++y)
        {
            float m = 0.0f;
            if (const float fb = rowBin[(size_t) y]; fb >= 0.0f)
            {
                // narrower than a bin (low notes on a log scale): blend the two nearest bins, so no blocky steps
                const int b0 = std::clamp ((int) fb, 0, bins - 2);
                const float k = std::clamp (fb - (float) b0, 0.0f, 1.0f);
                m = column[(size_t) b0] * (1.0f - k) + column[(size_t) b0 + 1] * k;
            }
            else
                for (int b = rowLo[(size_t) y]; b <= rowHi[(size_t) y]; ++b) m = std::max (m, column[(size_t) b]);
            const float db = m > 1e-9f ? 20.0f * std::log10 (m) : -200.0f;
            putPixel (pixels + ((size_t) y * (size_t) w + (size_t) x) * 4, colourFor ((db - s.floorDb) / -s.floorDb));
        }
    }
}

void SpectrogramPainter::paintScale (ui::Painter& g, ui::Box area, double rate, const SpectrogramSettings& s)
{
    g.setFont (monoFont (10.0f));
    g.setColour (ui::argb (0xff8d949e));
    const double nyquist = rate * 0.5;
    struct Mark { double hz; const char* text; };
    static const Mark logMarks[] = { { 50, "50" }, { 100, "100" }, { 200, "200" }, { 500, "500" }, { 1000, "1k" }, { 2000, "2k" },
                                     { 5000, "5k" }, { 10000, "10k" }, { 20000, "20k" } };
    static const Mark linMarks[] = { { 5000, "5k" }, { 10000, "10k" }, { 15000, "15k" }, { 20000, "20k" } };
    float lastY = 1.0e9f;
    auto draw = [&] (const Mark& m)
    {
        if (m.hz >= nyquist) return;
        const float y = area.getY() + yForFrequency (m.hz, area.getHeight(), rate, s);
        if (y < area.getY() + 6.0f || y > area.getBottom() - 6.0f || std::abs (lastY - y) < 14.0f) return;
        lastY = y;
        g.drawText (m.text, ui::Box (area.getX(), y - 6.0f, area.getWidth() - 6.0f, 12.0f), ui::Align::right);
    };
    if (s.logFrequency) for (const auto& m : logMarks) draw (m);
    else for (const auto& m : linMarks) draw (m);
}
} // namespace wuv
