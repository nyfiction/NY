#pragma once
// The spectrogram (M6): time left to right, frequency bottom to top (log or linear), level as colour. Drawn for the
// part of the file on screen only, one FFT per pixel column (up to 4 when zoomed out, keeping the loudest so short
// sounds still show), and kept as a picture until the view, the audio or the settings change.
#include "Kit/Kit.h"
#include "Core/AudioDocument.h"

namespace wuv
{
struct SpectrogramSettings
{
    int fftOrder = 11;          // 2048 points
    float floorDb = -100.0f;    // the darkest colour
    bool logFrequency = true;
    bool operator== (const SpectrogramSettings&) const = default;
};

class SpectrogramPainter
{
public:
    void paint (ui::Painter&, ui::Box area, const AudioDocument&, int channel,
                double viewStart, double samplesPerPixel, const SpectrogramSettings&);
    // The frequency labels (for the scale on the left)
    static void paintScale (ui::Painter&, ui::Box area, double sampleRate, const SpectrogramSettings&);
    // The colour for a level between 0 (the floor) and 1 (full scale)
    static ui::Color colourFor (float t);
    // Height (0 = top of the area) of a frequency, and back
    static float yForFrequency (double hz, float height, double sampleRate, const SpectrogramSettings&);

private:
    struct Key
    {
        const void* doc = nullptr;
        int changes = -1, channel = -1, w = 0, h = 0;
        double start = 0, spp = 0;
        SpectrogramSettings settings;
        bool operator== (const Key&) const = default;
    };
    Key key;
    eacp::Graphics::Image image;   // RGBA, one pixel per point
    void render (const AudioDocument&, int channel, int w, int h, double viewStart, double spp, const SpectrogramSettings&);
};
} // namespace wuv
