#pragma once
// Camera colour (the owner, 2026-12-13 / 14): per shot, for its cameras only (never displays, apps, windows, texts).
//   1. Match (the ONLY matching): the best-looking camera kept, the others brought to it (matchCameras)
//   2. with Look on: one light correction for all the cameras (the automatic fix, measured on the reference camera,
//      at half strength: lightFix), the same for each, so they stay alike
//   3. with Look on: the preset (a colour grade; Natural: none, so Natural = matched + the light correction)
// Look on always means Match on (the owner, 2026-12-14). Steps 1 and 2 are ColourFixes (a camera's own, then the
// shared one); step 3 is a function of the colour (applyLook); the compositor turns them into one colour table per
// camera. Colours are 0..1, as the pictures store them (sRGB).
// The owner's takes (2026-12-13): the first version (a gain and contrast on each channel) looked good on the flat
// webcam but burnt out the bright keyboard camera's hand and white keys; curves per channel then kept the whites but
// greyed strong colours (the red hat). So: brightness and contrast on the BRIGHTNESS only, each pixel keeping its
// colour (its channels' proportions), a soft shoulder only where something would pass white, less lift for a picture
// that already has bright parts, a touch more saturation.
#include <array>
#include <utility>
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
    // (Match) the lit skin's colour (the brightest quarter of the skin-coloured pixels) and their share of the
    // picture; with a grid (measure's cols), the clothes just below the face (found from where the lit skin is)
    Rgb skin { 0.6, 0.45, 0.38 };
    Rgb clothes { 0.1, 0.1, 0.15 };
    bool hasClothes = false;   // the mean of its skin-coloured pixels (Match), and their share of the picture
    double skinShare = 0;
    bool valid = false;
};
// Where a face is, found by its shape (macOS's face finder; 0..1 of the picture, from its top-left): Match's skin is
// then the face's own (the owner's take, 2026-12-18: a face lit blue by a window, the room warm - by colour alone the
// warm ceiling was taken for the skin)
struct Face { double x = 0, y = 0, w = 0, h = 0; bool valid() const { return w > 0 && h > 0; } };
Stats measure (const std::vector<Rgb>& pixels, int cols = 0, Face face = {});   // cols: the pixels are a grid, row by row
Stats blend (const Stats& old, const Stats& now, double k);   // (smoothing: k of the new)

// x * balance (white balance; grey keeps its brightness), then its brightness l: a MIDTONE lift
// l + lift * l * (1 - l)^2 (most at a third, none at black or white: the owner, 2026-12-13, "not for colours that
// are too bright, but for midtones"), then contrast around mid with a soft shoulder / toe only if that passes 1 / 0;
// the colour kept; then saturation
// A camera evened out on its own before Match compares it (the owner, 2026-12-18: "before trying to equalize the
// images, do an initial pass of max/min brightness and max/min saturation"). DELICATE (the owner's take the same
// day: levels, a balance per channel and a curve through the face made both cameras look very odd - "only
// brightness / contrast and saturation +/-"): one brightness (a gamma, 0.88 .. 1.15), one contrast (a soft S around
// the middle, 0.92 .. 1.1) and one saturation (0.88 .. 1.12), each pixel keeping its colour's direction
struct Range
{
    double gamma = 1, contrast = 1, saturation = 1;
    bool none() const { return gamma == 1 && contrast == 1 && saturation == 1; }
    Rgb apply (const Rgb&) const;
};
// From a grid of the picture's pixels; with a face (found by its shape), its brightness and colour strength lead
Range evenOut (const std::vector<Rgb>& pixels, int cols = 0, Face face = {});

struct ColourFix
{
    Range range;   // first (Match: the camera evened out on its own), then the rest
    Rgb balance { 1, 1, 1 };
    double gain = 1;   // (<= 1: a picture brought DOWN, evenly: safe, nothing passes white; up is the lift's job)
    double lift = 0, mid = 0.46, contrast = 1, saturation = 1;
    // Match (the owner: "tint, and separate darks, midtones and brights"): when `curve` has points, the brightness
    // follows a smooth rising curve through them (and 0 -> 0, 1 -> 1) instead of the gain / lift / contrast; `tints`
    // colour each brightness (each channel times this; between the points it blends, toward white it fades out;
    // the pixel keeps its brightness). Points: { in, out } and { out brightness, tint }, by brightness.
    std::vector<std::array<double, 2>> curve;
    std::vector<std::pair<double, Rgb>> tints;
    static double lifted (double l, double lift) { return l + lift * l * (1 - l) * (1 - l); }
    double tone (double l) const;   // the brightness curve
    Rgb apply (const Rgb&) const;
    Stats apply (const Stats&) const;   // what the fix makes of a picture's stats (about)
    bool same (const ColourFix&, double tolerance) const;
};
// The automatic fix of one camera's picture
ColourFix autoFix (const Stats&);
// A fix taken only part of the way (k: 0 none .. 1 all of it): Look's light correction is lightFix (autoFix (the
// reference camera's stats))
ColourFix partly (const ColourFix&, double k);
inline ColourFix lightFix (const Stats& s) { return partly (autoFix (s), 0.5); }

// Match (the owner, 2026-12-14; a switch of its own under Look's, for two or more cameras): no automatic fix; the
// camera that looks best (the skin nearest a pale natural warmth - neither orange nor blue -, then the most contrast; see matchReference) is kept as it is and every
// other camera is brought to it: its skin's colour and brightness (the whole picture's if a camera shows no skin,
// colour then only half way: one camera's red wall is not another's cast) and its contrast
// (previous: the reference so far, kept unless another camera now scores clearly better: no flipping between two)
int matchReference (const std::vector<Stats>&, int previous = -1);
std::vector<ColourFix> matchCameras (const std::vector<Stats>&, int reference);
bool isSkin (const Rgb&);
Rgb tintAt (const std::vector<std::pair<double, Rgb>>& tints, double brightness);   // (ColourFix::tints)

// 3. The presets
struct Preset { const char* id; const char* name; };
const std::vector<Preset>& presets();     // "natural" first
Rgb applyLook (const std::string& presetId, const Rgb&);

// 4. The shot's own adjustments (the owner, 2026-12-14: four knobs in the Look panel), after Match, the light correction
// and the preset - and on their own with Look and Match off (the owner, 2026-12-21); each -1..1
// (hue: -1..1 = -180..180 degrees), 0 = none. Brightness bends the middle (black and white stay); contrast is the
// presets' soft S (black and white stay); hue turns the colours around the grey; saturation 0..2 times the colour.
// The second column (the owner, 2026-12-21): a tone curve on each pixel's brightness, its colour kept - highlights,
// midtones and shadows raise or lower the brightness around 3/4, 1/2 and 1/4 (by at most 0.12; black and white
// stay), blacks lifts black (up to 0.12: a faded look) or deepens the darkest tones to black (up to 0.08).
// Order: brightness, contrast, the tone curve, hue, saturation.
struct Adjust
{
    double brightness = 0, contrast = 0, hue = 0, saturation = 0;
    double highlights = 0, midtones = 0, shadows = 0, blacks = 0;
    bool tones() const { return highlights != 0 || midtones != 0 || shadows != 0 || blacks != 0; }
    bool none() const { return brightness == 0 && contrast == 0 && hue == 0 && saturation == 0 && ! tones(); }
    bool operator== (const Adjust&) const = default;
};
Rgb adjust (const Adjust&, const Rgb&);
// The tone curve alone: a brightness 0..1 in, out (the Look panel draws it while those knobs turn)
double toneCurve (const Adjust&, double brightness);

// Disco / Jazz's ears (the owner, 2026-12-14: kicks and snares every time; hi-hats don't matter). Tuned on the owner's
// album (16 songs, offline: Wuvi/CLAUDE.md): three bands - the kick (35-150 Hz), a snare's body (150-400 Hz) and its
// crack (1.5-5 kHz) - measured in slices of about 8 ms; in a band, a rise is its level over the lowest of the last 4
// slices (33 ms), and it counts when it beats that band's usual rise (the median over the last 1.5 s) by 5 dB (kick)
// / 3 dB (body) / 4 dB (crack), near the band's recent loudest (within 12 dB). An attack: the kick's rise, or the
// snare's body AND crack rising together (within 3 slices: a hi-hat or a voice alone is none). One sound source;
// it keeps its filters and history from one block to the next.
class BeatEars
{
public:
    explicit BeatEars (double sampleRate = 48000);
    bool hear (const float* samples, int n);   // true: an attack in these samples
    int hearAt (const float* samples, int n);  // where the first attack is (the end of its slice), else -1
private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    };
    struct Band
    {
        std::vector<Biquad> filters;
        double need = 4, sum = 0, loud = -100;
        std::vector<double> recent;   // the last 4 slices' levels
        std::vector<double> rises;    // the last 1.5 s of rises
        int since = 1000;             // slices since its last rise that counted
    };
    std::array<Band, 3> bands;
    int slice = 400, filled = 0;
    bool slicePassed();   // a slice's levels: did it make an attack
};

// When the colours move: at each attack (Disco) or every second one (Jazz), at least 120 ms after the last move
// (the owner, 2026-12-14: 200 ms could go - a kick and a snare close together are two hits)
struct BeatFollower
{
    bool jazz = false;
    double lastAttack = -1e9;   // (the last one counted)
    int attacks = 0;
    bool feed (bool attack, double seconds);   // true: move now
};

// The demonstration picture (a small scene drawn in code: sky, sun, a face, foliage, a shadow), RGBA 8-bit,
// with a look applied
std::vector<unsigned char> sampleScene (int w, int h, const std::string& presetId);
} // namespace wuvi::look
