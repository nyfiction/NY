#pragma once
// Camera colour (the owner, 2026-12-13): per shot, for its cameras only (never displays, apps, windows, texts).
//   1. automatic fixes: brightness toward a normal level, white balance (grey world), a little contrast if flat
//   2. with several cameras: each brought toward the main one (the largest), channel by channel
//   3. a look preset (a colour grade)
// Steps 1 and 2 are one ColourFix per camera; step 3 is a function of the colour (applyLook); the compositor turns
// both into one colour table per camera. Colours are 0..1, as the pictures store them (sRGB).
// The owner's takes (2026-12-13): the first version (a gain and contrast on each channel) looked good on the flat
// webcam but burnt out the bright keyboard camera's hand and white keys; curves per channel then kept the whites but
// greyed strong colours (the red hat). So: brightness and contrast on the BRIGHTNESS only, each pixel keeping its
// colour (its channels' proportions), a soft shoulder only where something would pass white, less lift for a picture
// that already has bright parts, a touch more saturation.
#include <array>
#include <string>
#include <vector>

namespace wuvi::look
{
using Rgb = std::array<double, 3>;

// A picture's colour, from a sample of its pixels: each channel's mean and standard deviation
struct Stats
{
    Rgb mean { 0.5, 0.5, 0.5 }, sd { 0.2, 0.2, 0.2 };
    double high = 0.8;   // the brightness (luma) 2% of the picture is above
    bool valid = false;
};
Stats measure (const std::vector<Rgb>& pixels);
Stats blend (const Stats& old, const Stats& now, double k);   // (smoothing: k of the new)

// x * balance (white balance; grey keeps its brightness), then its brightness l: a MIDTONE lift
// l + lift * l * (1 - l)^2 (most at a third, none at black or white: the owner, 2026-12-13, "not for colours that
// are too bright, but for midtones"), then contrast around mid with a soft shoulder / toe only if that passes 1 / 0;
// the colour kept; then saturation
struct ColourFix
{
    Rgb balance { 1, 1, 1 };
    double gain = 1;   // (<= 1: a picture brought DOWN, evenly: safe, nothing passes white; up is the lift's job)
    double lift = 0, mid = 0.46, contrast = 1, saturation = 1;
    static double lifted (double l, double lift) { return l + lift * l * (1 - l) * (1 - l); }
    double tone (double l) const;   // the brightness curve
    Rgb apply (const Rgb&) const;
    Stats apply (const Stats&) const;   // what the fix makes of a picture's stats (about)
    bool same (const ColourFix&, double tolerance) const;
};
// 1. The automatic fix of one camera's picture
ColourFix autoFix (const Stats&);
// 2. Each camera's fix (auto, then matched to camera `main`); fixes[i] for stats[i]
std::vector<ColourFix> fixCameras (const std::vector<Stats>& stats, int main);

// 3. The presets
struct Preset { const char* id; const char* name; };
const std::vector<Preset>& presets();     // "natural" first
Rgb applyLook (const std::string& presetId, const Rgb&);

// The demonstration picture (a small scene drawn in code: sky, sun, a face, foliage, a shadow), RGBA 8-bit,
// with a look applied
std::vector<unsigned char> sampleScene (int w, int h, const std::string& presetId);
} // namespace wuvi::look
