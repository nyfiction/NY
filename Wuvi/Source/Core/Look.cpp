#include "Look.h"
#include <algorithm>
#include <cmath>

namespace wuvi::look
{
namespace
{
double luma (const Rgb& c) { return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]; }
double clamp01 (double v) { return std::clamp (v, 0.0, 1.0); }
Rgb clamp01 (Rgb c) { for (auto& v : c) v = clamp01 (v); return c; }
Rgb saturate (const Rgb& c, double s)
{
    const double l = luma (c);
    return { l + (c[0] - l) * s, l + (c[1] - l) * s, l + (c[2] - l) * s };
}
// contrast (k > 1: more) as a soft S that keeps black and white where they are (a plain stretch around the middle
// cut off at 1 and burnt the whites again: the owner's preset screenshots, 2026-12-13)
double contrast (double v, double k)
{
    v = clamp01 (v);
    const double s = v * v * (3 - 2 * v);
    return clamp01 (v + (k - 1) * 2.5 * (s - v));
}
Rgb contrast (Rgb c, double k)
{
    // (a colour tinted past white is first dimmed as a whole, so the curve doesn't cut it)
    if (const double hi = std::max ({ c[0], c[1], c[2] }); hi > 1) c = { c[0] / hi, c[1] / hi, c[2] / hi };
    return { contrast (c[0], k), contrast (c[1], k), contrast (c[2], k) };
}
Rgb gamma (const Rgb& c, double g) { return { std::pow (clamp01 (c[0]), g), std::pow (clamp01 (c[1]), g), std::pow (clamp01 (c[2]), g) }; }
// the darks raised (a faded look)
Rgb fade (const Rgb& c, double f) { return { f + c[0] * (1 - f), f + c[1] * (1 - f), f + c[2] * (1 - f) }; }
// shadows and highlights tinted apart (split toning)
Rgb split (const Rgb& c, const Rgb& shadows, const Rgb& highlights)
{
    const double l = luma (c), s = (1 - l) * (1 - l), h = l * l;
    return { c[0] + shadows[0] * s + highlights[0] * h, c[1] + shadows[1] * s + highlights[1] * h, c[2] + shadows[2] * s + highlights[2] * h };
}
} // namespace

Stats measure (const std::vector<Rgb>& pixels)
{
    Stats s;
    if (pixels.empty()) return s;
    Rgb sum {}, sq {};
    std::vector<double> lumas;
    lumas.reserve (pixels.size());
    for (const auto& p : pixels)
    {
        for (int c = 0; c < 3; ++c) { sum[c] += p[c]; sq[c] += p[c] * p[c]; }
        lumas.push_back (luma (p));
    }
    const double n = (double) pixels.size();
    for (int c = 0; c < 3; ++c)
    {
        s.mean[c] = sum[c] / n;
        s.sd[c] = std::sqrt (std::max (0.0, sq[c] / n - s.mean[c] * s.mean[c]));
    }
    const auto k = (size_t) std::floor (0.98 * (double) (lumas.size() - 1));
    std::nth_element (lumas.begin(), lumas.begin() + (long) k, lumas.end());
    s.high = lumas[k];
    s.valid = true;
    return s;
}

Stats blend (const Stats& a, const Stats& b, double k)
{
    if (! a.valid) return b;
    if (! b.valid) return a;
    Stats s;
    for (int c = 0; c < 3; ++c)
    {
        s.mean[c] = a.mean[c] + (b.mean[c] - a.mean[c]) * k;
        s.sd[c] = a.sd[c] + (b.sd[c] - a.sd[c]) * k;
    }
    s.high = a.high + (b.high - a.high) * k;
    s.valid = true;
    return s;
}

double ColourFix::tone (double l) const
{
    auto lin = [this] (double x) { return mid + (lifted (std::clamp (x * gain, 0.0, 1.0), lift) - mid) * contrast; };
    double y = lin (l);
    // a soft shoulder from 0.7 if white would pass 1 (lin (1) lands exactly on 1, the slope kept at 0.7)
    const double knee = 0.7, top = lin (1.0);
    if (top > 1 && y > knee)
    {
        const double a = ((top - knee) / (1 - knee) - 1) / (top - knee);
        y = knee + (y - knee) / (1 + (y - knee) * a);
    }
    // a soft toe below 0.12 if black would go under 0
    const double toe = 0.12, bottom = lin (0.0);
    if (bottom < 0 && y < toe)
    {
        const double b = ((toe - bottom) / toe - 1) / (toe - bottom);
        y = toe - (toe - y) / (1 + (toe - y) * b);
    }
    return clamp01 (y);
}

Rgb ColourFix::apply (const Rgb& in) const
{
    const Rgb b { in[0] * balance[0], in[1] * balance[1], in[2] * balance[2] };
    const double l = luma (b), y = tone (l);
    Rgb out = l > 1e-5 ? Rgb { b[0] * y / l, b[1] * y / l, b[2] * y / l } : Rgb { y, y, y };
    out = saturate (out, saturation);
    // a channel under 0 (the saturation): eased toward its grey; a channel past 1: the whole pixel scaled down, so a
    // strong colour keeps its colour and gives up a little brightness (eased toward grey, the red hat went dull)
    if (const double lo = std::min ({ out[0], out[1], out[2] }); lo < 0 && y - lo > 1e-9)
    {
        const double t = y / (y - lo);
        out = { y + (out[0] - y) * t, y + (out[1] - y) * t, y + (out[2] - y) * t };
    }
    if (const double hi = std::max ({ out[0], out[1], out[2] }); hi > 1) out = { out[0] / hi, out[1] / hi, out[2] / hi };
    return clamp01 (out);
}

Stats ColourFix::apply (const Stats& s) const
{
    Stats o = s;
    o.mean = apply (s.mean);
    const double l = luma (Rgb { s.mean[0] * balance[0], s.mean[1] * balance[1], s.mean[2] * balance[2] }), d = 0.01;
    const double slope = (tone (std::min (1.0, l + d)) - tone (std::max (0.0, l - d))) / (std::min (1.0, l + d) - std::max (0.0, l - d));
    for (size_t c = 0; c < 3; ++c) o.sd[c] = s.sd[c] * balance[c] * slope;
    o.high = tone (s.high);
    return o;
}

bool ColourFix::same (const ColourFix& o, double t) const
{
    for (size_t c = 0; c < 3; ++c)
        if (std::abs (balance[c] - o.balance[c]) > t) return false;
    return std::abs (lift - o.lift) <= t && std::abs (gain - o.gain) <= t && std::abs (mid - o.mid) <= t && std::abs (contrast - o.contrast) <= t
        && std::abs (saturation - o.saturation) <= t;
}

namespace
{
// balance scaled so grey keeps its brightness
void normalise (Rgb& wb)
{
    const double l = luma (wb);
    for (auto& v : wb) v /= std::max (0.1, l);
}
} // namespace

ColourFix autoFix (const Stats& s)
{
    ColourFix f;
    if (! s.valid) return f;
    // white balance (grey world): each channel half way toward the picture's grey, within limits (a warm room's wood
    // and skin are not a cast: the owner's studio went grey at 70%)
    const double l0 = std::max (0.02, luma (s.mean));
    Rgb wb;
    for (size_t c = 0; c < 3; ++c)
        wb[c] = 1 + 0.5 * (std::clamp (l0 / std::max (0.02, s.mean[c]), 0.85, 1.15) - 1);
    normalise (wb);
    f.balance = wb;
    // brightness: the middle toward 0.46, gently, by the midtone lift (the bright parts stay where they are)
    const double l = std::clamp (luma (Rgb { s.mean[0] * wb[0], s.mean[1] * wb[1], s.mean[2] * wb[2] }), 0.02, 0.98);
    const double target = std::min (0.85, l * std::clamp (std::pow (0.46 / l, 0.7), 0.7, 1.7));
    if (target >= l) f.lift = std::clamp ((target - l) / (l * (1 - l) * (1 - l)), 0.0, 1.5);
    else f.gain = target / l;
    const double lm = ColourFix::lifted (l * f.gain, f.lift);
    // a flat picture: more contrast around its own (lifted) middle; less for one that's bright at the top already
    const double sd = std::max (0.01, luma (s.sd) * lm / l);
    double ck = std::clamp (0.17 / sd, 1.0, 1.25);
    if (s.high > 0.9) ck = 1 + (ck - 1) * 0.3;
    f.contrast = ck;
    f.mid = lm;
    f.saturation = 1.12;   // (the owner's studio: 1.06 left Natural a little less colourful than no correction)
    return f;
}

std::vector<ColourFix> fixCameras (const std::vector<Stats>& stats, int main)
{
    std::vector<ColourFix> fixes;
    for (const auto& s : stats) fixes.push_back (autoFix (s));
    if (stats.size() < 2 || main < 0 || main >= (int) stats.size() || ! stats[(size_t) main].valid) return fixes;
    const auto ref = fixes[(size_t) main].apply (stats[(size_t) main]);
    const double refL = std::max (0.02, luma (ref.mean));
    auto inputL = [] (const Stats& s, const ColourFix& f)
    { return std::clamp (luma (Rgb { s.mean[0] * f.balance[0], s.mean[1] * f.balance[1], s.mean[2] * f.balance[2] }), 0.02, 0.98); };
    for (size_t i = 0; i < stats.size(); ++i)
    {
        if ((int) i == main || ! stats[i].valid) continue;
        auto& f = fixes[i];
        // brightness most of the way to the main camera's, colour (each channel's share) half way, contrast most of
        // the way; then the fix refined to land there
        const auto start = f.apply (stats[i]);
        const double startL = std::max (0.02, luma (start.mean));
        const double wantL = std::exp (std::log (startL) + 0.8 * (std::log (refL) - std::log (startL)));
        Rgb wantShare;
        for (size_t c = 0; c < 3; ++c)
        {
            const double a = std::max (0.02, start.mean[c]) / startL, b = std::max (0.02, ref.mean[c]) / refL;
            wantShare[c] = std::exp (std::log (a) + 0.5 * (std::log (b) - std::log (a)));
        }
        f.contrast = std::clamp (f.contrast + 0.8 * (fixes[(size_t) main].contrast - f.contrast), 1.0, 1.25);
        for (int round = 0; round < 4; ++round)
        {
            const auto now = f.apply (stats[i]);
            const double nowL = std::max (0.02, luma (now.mean));
            // up: the midtone lift; down: less lift first, then the whole picture evenly
            const double li = std::clamp (inputL (stats[i], f) * f.gain, 0.02, 0.98);
            if (wantL >= nowL || f.lift > 0)
                f.lift = std::clamp (f.lift + (wantL - nowL) / (li * (1 - li) * (1 - li)), 0.0, 1.5);
            else
                f.gain = std::clamp (f.gain * wantL / nowL, 0.4, 1.0);
            for (size_t c = 0; c < 3; ++c)
                f.balance[c] = std::clamp (f.balance[c] * wantShare[c] / (std::max (0.02, now.mean[c]) / nowL), 0.7, 1.35);
            normalise (f.balance);
            f.mid = std::min (0.85, wantL);
        }
    }
    return fixes;
}

const std::vector<Preset>& presets()
{
    static const std::vector<Preset> list {
        { "natural", "Natural" }, { "orangeTeal", "Orange & Teal" }, { "blueMoon", "Blue Moon" }, { "warmFilm", "Warm Film" },
        { "cleanBright", "Clean & Bright" }, { "moody", "Moody" }, { "vintage", "Vintage" }, { "mono", "Black & White" },
    };
    return list;
}

// a pixel tinted past white is dimmed as a whole (keeps its colour) instead of cut channel by channel
static Rgb fit (Rgb c)
{
    for (auto& v : c) v = std::max (0.0, v);
    if (const double hi = std::max ({ c[0], c[1], c[2] }); hi > 1) c = { c[0] / hi, c[1] / hi, c[2] / hi };
    return c;
}

Rgb applyLook (const std::string& id, const Rgb& in)
{
    Rgb c = in;
    if (id == "orangeTeal")
    {
        c = split (c, { -0.06, 0.03, 0.07 }, { 0.09, 0.03, -0.07 });
        c = contrast (saturate (c, 1.12), 1.08);
    }
    else if (id == "blueMoon")
    {
        c = { c[0] * 0.9, c[1] * 0.98, c[2] * 1.1 };
        c = fade (saturate (c, 0.78), 0.04);
        c = split (c, { -0.02, 0.0, 0.05 }, { 0, 0, 0 });
        c = contrast (c, 1.05);
    }
    else if (id == "warmFilm")
    {
        c = { c[0] * 1.06, c[1] * 1.0, c[2] * 0.88 };
        c = fade (saturate (c, 0.95), 0.05);
        c = contrast (c, 0.97);
    }
    else if (id == "cleanBright")
    {
        c = gamma (c, 0.88);
        // vibrance: the pale colours more saturated than the strong ones
        const double l = luma (c), mx = std::max ({ c[0], c[1], c[2] }), mn = std::min ({ c[0], c[1], c[2] });
        c = saturate (c, 1 + 0.25 * (1 - (mx - mn)));
        (void) l;
        c = contrast (c, 1.03);
    }
    else if (id == "moody")
    {
        c = gamma (c, 1.12);
        c = saturate (c, 0.82);
        c = split (c, { -0.02, 0.03, 0.03 }, { 0.02, 0.0, -0.02 });
        c = contrast (c, 1.15);
    }
    else if (id == "vintage")
    {
        c = fade (c, 0.07);
        c = split (c, { 0.04, -0.01, 0.03 }, { 0.05, 0.04, -0.06 });
        c = saturate (c, 0.82);
    }
    else if (id == "mono")
    {
        const double l = luma (c);
        c = contrast (Rgb { l, l, l }, 1.1);
    }
    return clamp01 (fit (c));
}

std::vector<unsigned char> sampleScene (int w, int h, const std::string& id)
{
    std::vector<unsigned char> out ((size_t) w * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const double u = (double) x / w, v = (double) y / h;
            Rgb c;
            if (v < 0.58)
            {
                // sky: deep blue at the top, pale at the horizon; a warm sun
                c = { 0.25 + 0.5 * v, 0.45 + 0.4 * v, 0.85 - 0.1 * v };
                const double dx = u - 0.78, dy = v - 0.2, d = std::sqrt (dx * dx + dy * dy);
                if (d < 0.09) c = { 1.0, 0.86, 0.55 };
                else if (d < 0.18) { const double k = (0.18 - d) / 0.09; c = { c[0] + 0.4 * k, c[1] + 0.25 * k, c[2] - 0.1 * k }; }
            }
            else
            {
                // foliage: greens, darker toward the bottom, with a shadow on the left
                const double n = 0.5 + 0.5 * std::sin (x * 0.9 + y * 0.35) * std::sin (y * 0.7);
                c = { 0.16 + 0.12 * n, 0.38 + 0.2 * n - 0.2 * (v - 0.58), 0.12 + 0.06 * n };
                if (u < 0.35) c = { c[0] * 0.45, c[1] * 0.5, c[2] * 0.6 };
            }
            // a face: skin, a darker side, hair
            const double fx = (u - 0.4) / 0.13, fy = (v - 0.5) / 0.27;
            if (fx * fx + fy * fy < 1)
            {
                c = { 0.88, 0.66, 0.52 };
                if (fx > 0.3) c = { 0.7, 0.5, 0.38 };
                if (fy < -0.55) c = { 0.24, 0.16, 0.1 };
                if (std::abs (fy + 0.05) < 0.08 && (std::abs (fx + 0.4) < 0.12 || std::abs (fx - 0.4) < 0.12)) c = { 0.15, 0.12, 0.1 };
            }
            // shoulders: a red shirt
            if (v > 0.78 && std::abs (u - 0.4) < 0.24 - (1 - v) * 0.3) c = { 0.72, 0.16, 0.14 };
            c = applyLook (id, c);
            auto* p = &out[((size_t) y * w + x) * 4];
            for (int k = 0; k < 3; ++k) p[k] = (unsigned char) std::lround (clamp01 (c[k]) * 255);
            p[3] = 255;
        }
    return out;
}
} // namespace wuvi::look
