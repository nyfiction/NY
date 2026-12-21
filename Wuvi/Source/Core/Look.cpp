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

bool isSkin (const Rgb& p)
{
    const double y = luma (p);
    const double cb = 0.5 - 0.1687 * p[0] - 0.3313 * p[1] + 0.5 * p[2], cr = 0.5 + 0.5 * p[0] - 0.4187 * p[1] - 0.0813 * p[2];
    // (and red over green over blue, not too strong: a dark red wall is inside the box, the owner's studio)
    return y > 0.12 && y < 0.92 && cb > 0.30 && cb < 0.50 && cr > 0.52 && cr < 0.68
        && p[0] >= p[1] && p[1] >= p[2] * 0.9 && (p[0] - p[2]) < 0.55 * p[0];
}

Stats measure (const std::vector<Rgb>& pixels, int cols, Face face)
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
    // skin: the usual YCbCr box (Cb 77..127, Cr 133..173 of 255), not too dark or bright; its colour from the
    // brightest quarter only: the face is the lit skin, while a skin-coloured ceiling, wood or shadow is mostly dimmer
    // (the owner's take, 2026-12-14: all of it averaged 0.33 in the big camera where the face was 0.63, so Match made
    // the small camera's face much darker; the brighter half still left it 0.57 against 0.63; the brightest quarter: 0.60)
    std::vector<size_t> skins;
    for (size_t i = 0; i < pixels.size(); ++i)
        if (isSkin (pixels[i])) skins.push_back (i);
    s.skinShare = (double) skins.size() / n;
    if (! skins.empty())
    {
        std::sort (skins.begin(), skins.end(), [&] (size_t a, size_t b) { return luma (pixels[a]) > luma (pixels[b]); });
        skins.resize (std::max<size_t> (1, skins.size() / 4));   // the lit skin
        Rgb skin {};
        for (auto i : skins) for (int c = 0; c < 3; ++c) skin[c] += pixels[i][c];
        for (int c = 0; c < 3; ++c) s.skin[c] = skin[c] / (double) skins.size();
        // the face: where the lit skin is (its middle, and its spread: the median distance from it), then the clothes
        // just below it (the owner's take, 2026-12-14: matched on the darkest quarter of each picture - black
        // corners in one, the sweater in the other - the small camera's sweater went almost black)
        const int rows = cols > 0 ? (int) pixels.size() / cols : 0;
        if (cols > 0 && rows > 0 && skins.size() >= 3)
        {
            // where: the middle of the brightest tenth of the skin (a skin-coloured wall's many dimmer pixels don't
            // pull it away); how big: from all the skin-coloured pixels near there (the face's shaded side too)
            auto median = [] (std::vector<double> v) { std::nth_element (v.begin(), v.begin() + (long) (v.size() / 2), v.end()); return v[v.size() / 2]; };
            std::vector<double> xs, ys;
            for (size_t k = 0; k < std::max<size_t> (3, skins.size() * 2 / 5) && k < skins.size(); ++k)
            { xs.push_back ((double) (skins[k] % (size_t) cols)); ys.push_back ((double) (skins[k] / (size_t) cols)); }
            const double sx = median (xs), sy = median (ys), rx = std::max (2.0, cols / 6.0), ry = std::max (2.0, rows / 3.0);
            xs.clear();
            ys.clear();
            for (size_t i = 0; i < pixels.size(); ++i)
            {
                const double x = (double) (i % (size_t) cols), y = (double) (i / (size_t) cols);
                if (std::abs (x - sx) <= rx && std::abs (y - sy) <= ry && isSkin (pixels[i])) { xs.push_back (x); ys.push_back (y); }
            }
            std::sort (xs.begin(), xs.end());
            std::sort (ys.begin(), ys.end());
            auto at = [] (const std::vector<double>& v, double q) { return v[std::min (v.size() - 1, (size_t) (q * (double) v.size()))]; };
            // the face's edges (10 % / 90 %: a stray pixel doesn't stretch it); the clothes from half a face below the chin
            // (the neck), two faces down, no wider than the face and a half (the room beside the shoulders left out)
            const double top = at (ys, 0.1), bottom = at (ys, 0.9), left = at (xs, 0.1), right = at (xs, 0.9);
            const double fh = std::max (1.0, bottom - top + 1), fw = std::max (1.0, right - left + 1), cx = (left + right) / 2;
            const int y0 = (int) std::ceil (bottom + 1 + fh * 0.5), y1 = std::min (rows, y0 + (int) std::ceil (fh * 2));
            const int x0 = std::max (0, (int) std::floor (cx - fw * 0.75)), x1 = std::min (cols, (int) std::ceil (cx + fw * 0.75) + 1);
            std::vector<const Rgb*> below;
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x)
                {
                    const auto& p = pixels[(size_t) y * (size_t) cols + (size_t) x];
                    if (! isSkin (p) && luma (p) < 0.85) below.push_back (&p);   // (not a hand, not a title)
                }
            if (below.size() >= 4)
            {
                // its middle half by brightness (a zipper, a fold, a cord left out)
                std::sort (below.begin(), below.end(), [] (const Rgb* a, const Rgb* b) { return luma (*a) < luma (*b); });
                Rgb sum {};
                size_t cnt = 0;
                for (size_t k = below.size() / 4; k < below.size() - below.size() / 4; ++k, ++cnt) for (int c = 0; c < 3; ++c) sum[c] += (*below[k])[c];
                for (int c = 0; c < 3; ++c) s.clothes[c] = sum[c] / (double) std::max<size_t> (1, cnt);
                s.hasClothes = true;
            }
        }
    }
    // a face found by its shape: the skin is its middle (cheeks, nose, forehead: the middle 60 % across, 20-75 % down),
    // the lit half of it; the clothes from half a face below its chin, two faces down, a face and a half wide
    const int rows = cols > 0 ? (int) pixels.size() / cols : 0;
    if (face.valid() && cols > 0 && rows > 0)
    {
        auto cell = [&] (double fx, double fy) { return std::pair<int, int> { (int) std::floor (fx * cols), (int) std::floor (fy * rows) }; };
        std::vector<const Rgb*> mid;
        const auto [mx0, my0] = cell (face.x + face.w * 0.2, face.y + face.h * 0.2);
        const auto [mx1, my1] = cell (face.x + face.w * 0.8, face.y + face.h * 0.75);
        for (int y = std::max (0, my0); y <= std::min (rows - 1, my1); ++y)
            for (int x = std::max (0, mx0); x <= std::min (cols - 1, mx1); ++x) mid.push_back (&pixels[(size_t) y * (size_t) cols + (size_t) x]);
        if (! mid.empty())
        {
            std::sort (mid.begin(), mid.end(), [] (const Rgb* a, const Rgb* b) { return luma (*a) > luma (*b); });
            const size_t n = std::max<size_t> (1, mid.size() / 2);
            Rgb sum {};
            for (size_t k = 0; k < n; ++k) for (int c = 0; c < 3; ++c) sum[c] += (*mid[k])[c];
            for (int c = 0; c < 3; ++c) s.skin[c] = sum[c] / (double) n;
            s.skinShare = std::max (0.01, face.w * face.h);
        }
        const double cx = face.x + face.w / 2;
        const auto [x0, y0] = cell (cx - face.w * 0.75, face.y + face.h * 1.5);
        const auto [x1, y1] = cell (cx + face.w * 0.75, face.y + face.h * 3.5);
        std::vector<const Rgb*> below;
        for (int y = std::max (0, y0); y <= std::min (rows - 1, y1); ++y)
            for (int x = std::max (0, x0); x <= std::min (cols - 1, x1); ++x)
            {
                const auto& p = pixels[(size_t) y * (size_t) cols + (size_t) x];
                if (luma (p) < 0.85) below.push_back (&p);
            }
        s.hasClothes = false;
        if (below.size() >= 4)
        {
            std::sort (below.begin(), below.end(), [] (const Rgb* a, const Rgb* b) { return luma (*a) < luma (*b); });
            Rgb sum {};
            size_t cnt = 0;
            for (size_t k = below.size() / 4; k < below.size() - below.size() / 4; ++k, ++cnt) for (int c = 0; c < 3; ++c) sum[c] += (*below[k])[c];
            for (int c = 0; c < 3; ++c) s.clothes[c] = sum[c] / (double) std::max<size_t> (1, cnt);
            s.hasClothes = true;
        }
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
    for (int c = 0; c < 3; ++c) s.skin[c] = a.skin[c] + (b.skin[c] - a.skin[c]) * k;
    // the clothes: blended when both found them, else the one that did (a turned head loses them for a moment)
    s.hasClothes = a.hasClothes || b.hasClothes;
    for (int c = 0; c < 3; ++c)
        s.clothes[c] = a.hasClothes && b.hasClothes ? a.clothes[c] + (b.clothes[c] - a.clothes[c]) * k : (b.hasClothes ? b.clothes[c] : a.clothes[c]);
    s.skinShare = a.skinShare + (b.skinShare - a.skinShare) * k;
    s.valid = true;
    return s;
}

namespace
{
// A smooth rising curve through the points (0, 0), pts..., (1, 1) (monotone cubic, Fritsch-Carlson: never dips)
double smoothCurve (const std::vector<std::array<double, 2>>& pts, double x)
{
    std::vector<std::array<double, 2>> p { { 0, 0 } };
    for (const auto& q : pts) if (q[0] > p.back()[0] + 1e-4 && q[0] < 1 - 1e-4) p.push_back (q);
    p.push_back ({ 1, 1 });
    const size_t n = p.size();
    std::vector<double> d (n - 1), m (n);
    for (size_t i = 0; i + 1 < n; ++i) d[i] = (p[i + 1][1] - p[i][1]) / (p[i + 1][0] - p[i][0]);
    m[0] = d[0];
    m[n - 1] = d[n - 2];
    for (size_t i = 1; i + 1 < n; ++i) m[i] = d[i - 1] * d[i] <= 0 ? 0 : (d[i - 1] + d[i]) / 2;
    for (size_t i = 0; i + 1 < n; ++i)
        if (d[i] == 0) m[i] = m[i + 1] = 0;
        else
        {
            const double a = m[i] / d[i], b = m[i + 1] / d[i], r = a * a + b * b;
            if (r > 9) { const double t = 3 / std::sqrt (r); m[i] = t * a * d[i]; m[i + 1] = t * b * d[i]; }
        }
    x = clamp01 (x);
    size_t i = 0;
    while (i + 2 < n && x > p[i + 1][0]) ++i;
    const double hgt = p[i + 1][0] - p[i][0], t = (x - p[i][0]) / hgt, t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * p[i][1] + (t3 - 2 * t2 + t) * hgt * m[i] + (-2 * t3 + 3 * t2) * p[i + 1][1] + (t3 - t2) * hgt * m[i + 1];
}
} // namespace

Rgb tintAt (const std::vector<std::pair<double, Rgb>>& tints, double y)
{
    // below the first point: its tint; between points: blended; above the last: fading to none at white
    if (tints.empty()) return { 1, 1, 1 };
    if (y <= tints.front().first) return tints.front().second;
    for (size_t i = 0; i + 1 < tints.size(); ++i)
        if (y <= tints[i + 1].first)
        {
            const double k = (y - tints[i].first) / std::max (1e-6, tints[i + 1].first - tints[i].first);
            Rgb o;
            for (size_t c = 0; c < 3; ++c) o[c] = tints[i].second[c] + (tints[i + 1].second[c] - tints[i].second[c]) * k;
            return o;
        }
    const auto& last = tints.back();
    const double k = (y - last.first) / std::max (1e-6, 1 - last.first);
    Rgb o;
    for (size_t c = 0; c < 3; ++c) o[c] = last.second[c] + (1 - last.second[c]) * k;
    return o;
}

double ColourFix::tone (double l) const
{
    if (! curve.empty()) return clamp01 (smoothCurve (curve, l));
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

Rgb Range::apply (const Rgb& in) const
{
    if (none()) return in;
    Rgb c = clamp01 (in);
    const double l = luma (c);
    if (l > 1e-5)
    {
        // the brightness: a gamma, then a soft S around the middle (contrast() keeps black and white), the colour kept
        double y = std::pow (l, gamma);
        if (contrast != 1) y = look::contrast (y, contrast);
        for (auto& v : c) v *= y / l;
    }
    c = saturate (c, saturation);
    if (const double lo = std::min ({ c[0], c[1], c[2] }); lo < 0)
    {
        const double y = luma (c), t = y / std::max (1e-9, y - lo);
        c = { y + (c[0] - y) * t, y + (c[1] - y) * t, y + (c[2] - y) * t };
    }
    if (const double hi = std::max ({ c[0], c[1], c[2] }); hi > 1) c = { c[0] / hi, c[1] / hi, c[2] / hi };
    return clamp01 (c);
}

Range evenOut (const std::vector<Rgb>& pixels, int cols, Face face)
{
    Range r;
    if (pixels.size() < 16) return r;
    std::vector<double> l, chroma;
    l.reserve (pixels.size());
    chroma.reserve (pixels.size());
    for (const auto& p : pixels)
    {
        l.push_back (luma (p));
        chroma.push_back (std::max ({ p[0], p[1], p[2] }) - std::min ({ p[0], p[1], p[2] }));
    }
    std::sort (l.begin(), l.end());
    std::sort (chroma.begin(), chroma.end());
    auto at = [] (const std::vector<double>& v, double q) { return v[std::min (v.size() - 1, (size_t) (q * (double) v.size()))]; };
    // what leads: a face (its lit half's brightness toward 0.62; its colour strength, red over blue, toward 0.2), else
    // the picture (its middle toward 0.45; its strong colours, the 90 % chroma, toward 0.32); each half way, capped
    const Stats st = face.valid() ? measure (pixels, cols, face) : Stats {};
    double now, want, strength, wantStrength;
    if (face.valid())
    {
        now = std::clamp (luma (st.skin), 0.05, 0.97);
        want = 0.62;
        strength = std::max (0.0, (st.skin[0] - st.skin[2]) / std::max (0.05, st.skin[0]));
        wantStrength = 0.2;
    }
    else
    {
        now = std::clamp (at (l, 0.5), 0.05, 0.95);
        want = 0.45;
        strength = std::max (0.01, at (chroma, 0.9));
        wantStrength = 0.32;
    }
    const double target = std::exp (std::log (now) + 0.5 * (std::log (want) - std::log (now)));
    r.gamma = std::clamp (std::log (target) / std::log (now), 0.88, 1.15);
    // the colour strength: only when it's out of the usual band (a face 0.1 .. 0.3, a picture 0.2 .. 0.45), toward
    // the band's edge; never raised for a face that leans blue (that would strengthen the cast)
    (void) wantStrength;
    const double lowEdge = face.valid() ? 0.1 : 0.2, highEdge = face.valid() ? 0.3 : 0.45;
    const bool blueFace = face.valid() && st.skin[2] > st.skin[0];
    if (strength > highEdge) r.saturation = std::clamp (std::pow (highEdge / strength, 0.5), 0.88, 1.0);
    else if (strength < lowEdge && ! blueFace) r.saturation = std::clamp (std::pow (lowEdge / strength, 0.5), 1.0, 1.12);
    // contrast: the spread of the brightness (5 % .. 95 %) toward 0.7, half way
    const double spread = std::max (0.05, at (l, 0.95) - at (l, 0.05));
    r.contrast = std::clamp (std::pow (0.7 / spread, 0.5), 0.92, 1.1);
    // (more contrast lifts the brights: never with a bright face - it would undo bringing it down)
    if (face.valid() && now > 0.7) r.contrast = std::min (r.contrast, 1.0);
    auto snap = [] (double& v) { if (std::abs (v - 1) < 0.015) v = 1; };
    snap (r.gamma);
    snap (r.contrast);
    snap (r.saturation);
    return r;
}

Rgb ColourFix::apply (const Rgb& in0) const
{
    const Rgb in = range.apply (in0);
    const Rgb b { in[0] * balance[0], in[1] * balance[1], in[2] * balance[2] };
    const double l = luma (b), y = tone (l);
    Rgb out = l > 1e-5 ? Rgb { b[0] * y / l, b[1] * y / l, b[2] * y / l } : Rgb { y, y, y };
    // Match's tints, by brightness (the pixel's brightness kept)
    if (! tints.empty())
    {
        const auto m = tintAt (tints, y);
        for (size_t k = 0; k < 3; ++k) out[k] *= m[k];
        if (const double lo = luma (out); lo > 1e-5) for (auto& v : out) v *= y / lo;
    }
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
    if (std::abs (range.gamma - o.range.gamma) > t || std::abs (range.contrast - o.range.contrast) > t
        || std::abs (range.saturation - o.range.saturation) > t) return false;
    for (size_t c = 0; c < 3; ++c)
        if (std::abs (balance[c] - o.balance[c]) > t) return false;
    if (curve.size() != o.curve.size() || tints.size() != o.tints.size()) return false;
    for (size_t i = 0; i < curve.size(); ++i)
        if (std::abs (curve[i][0] - o.curve[i][0]) > t || std::abs (curve[i][1] - o.curve[i][1]) > t) return false;
    for (size_t i = 0; i < tints.size(); ++i)
    {
        if (std::abs (tints[i].first - o.tints[i].first) > t) return false;
        for (size_t c = 0; c < 3; ++c) if (std::abs (tints[i].second[c] - o.tints[i].second[c]) > t) return false;
    }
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

ColourFix partly (const ColourFix& f, double k)
{
    ColourFix o = f;
    for (size_t c = 0; c < 3; ++c) o.balance[c] = std::pow (f.balance[c], k);
    normalise (o.balance);
    o.gain = std::pow (f.gain, k);
    o.lift = f.lift * k;
    o.contrast = 1 + (f.contrast - 1) * k;
    o.saturation = 1 + (f.saturation - 1) * k;
    // the contrast's middle: part of the way too (with no contrast change it doesn't matter)
    o.mid = ColourFix {}.mid + (f.mid - ColourFix {}.mid) * k;
    return o;
}

namespace
{
constexpr double minSkin = 0.01;   // (1 % of the picture: a face in a corner camera is 2-10 %)
bool hasSkin (const Stats& s) { return s.skinShare >= minSkin; }
} // namespace

int matchReference (const std::vector<Stats>& stats, int previous)
{
    // the owner: the camera with the cooler skin tone, or better contrast, is the good one. A score: a warm cast (red
    // over blue, of the skin, else of the picture) counts against; contrast (the brightness's spread for its level,
    // so a brighter picture doesn't win by being brighter) counts half; a picture burnt at the top a little against
    int best = -1;
    double bestScore = -1e9;
    std::vector<double> scores (stats.size(), -1e9);
    for (size_t i = 0; i < stats.size(); ++i)
    {
        const auto& s = stats[i];
        if (! s.valid) continue;
        const Rgb& c = hasSkin (s) ? s.skin : s.mean;
        // (2026-12-18: a face lit blue by a window is not "cool and good": the skin's distance from a pale natural warmth,
        // 0.15, either way, counts against - a warm cast as before, a blue one too)
        const double warmth = (c[0] - c[2]) / std::max (0.05, luma (c));
        const double off = hasSkin (s) ? std::abs (warmth - 0.15) : std::max (0.0, warmth);
        scores[i] = 0.5 * std::min (1.0, luma (s.sd) / std::max (0.05, luma (s.mean))) - off - (s.high > 0.97 ? 0.1 : 0.0);
        if (scores[i] > bestScore) { bestScore = scores[i]; best = (int) i; }
    }
    if (previous >= 0 && previous < (int) stats.size() && stats[(size_t) previous].valid && bestScore - scores[(size_t) previous] < 0.05)
        return previous;
    return best;
}

std::vector<ColourFix> matchCameras (const std::vector<Stats>& stats, int reference)
{
    std::vector<ColourFix> fixes (stats.size());   // (all as they are)
    if (stats.size() < 2 || reference < 0 || reference >= (int) stats.size() || ! stats[(size_t) reference].valid) return fixes;
    const auto& ref = stats[(size_t) reference];
    for (size_t i = 0; i < stats.size(); ++i)
    {
        const auto& s = stats[i];
        if ((int) i == reference || ! s.valid) continue;
        auto& f = fixes[i];
        f.saturation = 1;
        // the points matched, each with its brightness (the curve) and its colour (a tint): the face's lit skin
        // (the midtones), the clothes below it (the darks); without skin in both, the whole picture (its colour
        // only half way: one camera's red wall is not another's cast)
        struct Point { Rgb from, to; double colourK, reach; };
        std::vector<Point> pts;
        if (hasSkin (s) && hasSkin (ref))
        {
            pts.push_back ({ s.skin, ref.skin, 1.0, 0.9 });
            if (s.hasClothes && ref.hasClothes && luma (s.clothes) < luma (s.skin) - 0.08 && luma (ref.clothes) < luma (ref.skin) - 0.08)
                pts.push_back ({ s.clothes, ref.clothes, 0.5, 0.8 });   // (dark: its colour is noisier, half way; 80 % of the light)
        }
        else pts.push_back ({ s.mean, ref.mean, 0.5, 0.8 });
        for (const auto& p : pts)
        {
            // brightness: most of the way (in steps of light), the slope kept sane (a nearly black point is noise)
            const double in = std::clamp (luma (p.from), 0.01, 0.99), target = std::clamp (luma (p.to), 0.01, 0.99);
            const double out = std::clamp (std::exp (std::log (in) + p.reach * (std::log (target) - std::log (in))), in * 0.4, std::min (0.99, in * 2.5));
            f.curve.push_back ({ in, out });
            // colour: each channel's share of the brightness, the reference's (colourK of the way)
            Rgb m;
            for (size_t c = 0; c < 3; ++c)
            {
                const double a = std::max (0.01, p.from[c]) / in, b = std::max (0.01, p.to[c]) / target;
                m[c] = std::clamp (std::exp (p.colourK * (std::log (b) - std::log (a))), 0.75, 1.33);
            }
            normalise (m);
            f.tints.push_back ({ out, m });
        }
        // by brightness, and rising: a point that would fold the curve back is dropped (the clothes, if anything)
        std::vector<size_t> order (f.curve.size());
        for (size_t k = 0; k < order.size(); ++k) order[k] = k;
        std::sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return f.curve[a][0] < f.curve[b][0]; });
        std::vector<std::array<double, 2>> curve;
        std::vector<std::pair<double, Rgb>> tints;
        for (auto k : order)
            if (curve.empty() || f.curve[k][1] > curve.back()[1] + 0.02) { curve.push_back (f.curve[k]); tints.push_back (f.tints[k]); }
        // never bent too far (the owner's take, 2026-12-15: a flat-lit reference - a dim face, a navy hoodie - pulled a
        // contrasty camera's darks up 3x and its face down a third: grey blacks, glaring red walls, a flat picture).
        // The curve as drawn (the smooth one, sampled finely: between its points it bends more than a straight line)
        // keeps its slope within 0.85 .. 1.18 everywhere (the owner's next take, 2026-12-15: the dim camera's face
        // brought up 30 % to the other's crushed everything above it - a face almost burnt): the darker points' moves
        // (the clothes) taken back first, in steps of light; the brightest (the face) only if that is not enough
        auto bentOk = [&] (double kDark, double kBright)
        {
            auto bent = curve;
            for (size_t j = 0; j < bent.size(); ++j)
                bent[j][1] = bent[j][0] * std::pow (bent[j][1] / bent[j][0], j + 1 == bent.size() ? kBright : kDark);
            double py = 0;
            for (int step = 1; step <= 100; ++step)
            {
                const double y = smoothCurve (bent, step / 100.0), slope = (y - py) * 100;
                if (slope < 0.85 || slope > 1.18) return false;
                py = y;
            }
            return true;
        };
        if (! bentOk (1, 1))
        {
            auto most = [] (auto ok) { double lo = 0, hi = 1; for (int step = 0; step < 24; ++step) { const double k = (lo + hi) / 2; (ok (k) ? lo : hi) = k; } return lo; };
            double kDark = 0, kBright = 1;
            if (curve.size() > 1 && bentOk (0, 1)) kDark = most ([&] (double k) { return bentOk (k, 1); });
            else kBright = most ([&] (double k) { return bentOk (0, k); });
            for (size_t j = 0; j < curve.size(); ++j)
            {
                curve[j][1] = curve[j][0] * std::pow (curve[j][1] / curve[j][0], j + 1 == curve.size() ? kBright : kDark);
                tints[j].first = curve[j][1];
            }
        }
        f.curve = curve;
        f.tints = tints;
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
static Rgb fit (Rgb c);

static Rgb fit (Rgb c)
{
    for (auto& v : c) v = std::max (0.0, v);
    if (const double hi = std::max ({ c[0], c[1], c[2] }); hi > 1) c = { c[0] / hi, c[1] / hi, c[2] / hi };
    return c;
}

double toneCurve (const Adjust& a, double x)
{
    x = clamp01 (x);
    if (! a.tones()) return x;
    constexpr double reach = 0.12;
    std::vector<std::array<double, 2>> pts;
    const double b = std::clamp (a.blacks, -1.0, 1.0);
    if (b < 0) pts.push_back ({ -0.08 * b, 0 });   // (the darkest tones down to black)
    pts.push_back ({ 0.25, 0.25 + reach * std::clamp (a.shadows, -1.0, 1.0) });
    pts.push_back ({ 0.5, 0.5 + reach * std::clamp (a.midtones, -1.0, 1.0) });
    pts.push_back ({ 0.75, 0.75 + reach * std::clamp (a.highlights, -1.0, 1.0) });
    const double y = clamp01 (smoothCurve (pts, x));
    const double lift = b > 0 ? reach * b : 0;   // (black raised: a faded look)
    return lift + (1 - lift) * y;
}

Rgb adjust (const Adjust& a, const Rgb& in)
{
    if (a.none()) return in;
    Rgb c = clamp01 (in);
    // (1.5 times the first range, the owner 2026-12-21: the middle grey 0.5 goes to 0.74 at the top, 0.20 at the bottom)
    if (a.brightness != 0) c = gamma (c, std::pow (2.0, -1.2 * std::clamp (a.brightness, -1.0, 1.0)));
    if (a.contrast != 0) c = contrast (c, 1 + 0.4 * std::clamp (a.contrast, -1.0, 1.0));
    if (a.tones())
    {
        // on the brightness, each pixel keeping its colour; a lifted black is added evenly (grey, as film's)
        const double lift = a.blacks > 0 ? 0.12 * std::min (1.0, a.blacks) : 0;
        Adjust curveOnly = a;
        curveOnly.blacks = std::min (0.0, a.blacks);
        const double l = luma (c), to = toneCurve (curveOnly, l);
        if (l > 1e-4) c = fit ({ c[0] * to / l, c[1] * to / l, c[2] * to / l });
        else c = { to, to, to };
        c = { lift + (1 - lift) * c[0], lift + (1 - lift) * c[1], lift + (1 - lift) * c[2] };
    }
    if (a.hue != 0)
    {
        // turned around the grey axis (YIQ: the brightness kept, the colour's direction turned)
        const double y = 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2];
        const double i = 0.596 * c[0] - 0.274 * c[1] - 0.322 * c[2], q = 0.211 * c[0] - 0.523 * c[1] + 0.312 * c[2];
        const double t = std::clamp (a.hue, -1.0, 1.0) * M_PI, i2 = i * std::cos (t) - q * std::sin (t), q2 = i * std::sin (t) + q * std::cos (t);
        c = { y + 0.956 * i2 + 0.621 * q2, y - 0.272 * i2 - 0.647 * q2, y - 1.106 * i2 + 1.703 * q2 };
    }
    if (a.saturation != 0) c = saturate (c, 1 + std::clamp (a.saturation, -1.0, 1.0));
    return clamp01 (fit (c));
}

namespace
{
// the usual biquads (RBJ's cookbook), Q 0.707
template <typename B> void lowPass (B& f, double fc, double rate)
{
    const double w = 2 * M_PI * fc / rate, cw = std::cos (w), al = std::sin (w) / (2 * 0.7071), a0 = 1 + al;
    f.b0 = (1 - cw) / 2 / a0; f.b1 = (1 - cw) / a0; f.b2 = f.b0; f.a1 = -2 * cw / a0; f.a2 = (1 - al) / a0;
}
template <typename B> void highPass (B& f, double fc, double rate)
{
    const double w = 2 * M_PI * fc / rate, cw = std::cos (w), al = std::sin (w) / (2 * 0.7071), a0 = 1 + al;
    f.b0 = (1 + cw) / 2 / a0; f.b1 = -(1 + cw) / a0; f.b2 = f.b0; f.a1 = -2 * cw / a0; f.a2 = (1 - al) / a0;
}
} // namespace

BeatEars::BeatEars (double rate)
{
    rate = std::max (8000.0, rate);
    slice = std::max (32, (int) std::lround (rate / 120));   // (about 8 ms)
    auto lp = [rate] (double f) { Biquad q; lowPass (q, f, rate); return q; };
    auto hp = [rate] (double f) { Biquad q; highPass (q, f, rate); return q; };
    bands[0].filters = { hp (35), lp (150) };              // the kick
    bands[1].filters = { hp (150), lp (400) };             // a snare's body
    bands[2].filters = { hp (1500), hp (1500), lp (5000) };   // its crack
    bands[0].need = 5; bands[1].need = 3; bands[2].need = 4;
}

bool BeatEars::slicePassed()
{
    const size_t keep = 180;   // (1.5 s of slices)
    for (auto& b : bands)
    {
        const double db = 10 * std::log10 (std::max (1e-10, b.sum / slice));
        b.sum = 0;
        bool up = false;
        if (b.recent.size() >= 4)
        {
            const double rise = db - *std::min_element (b.recent.end() - 4, b.recent.end());
            double usual = 0;
            if (b.rises.size() > 8)
            {
                auto tmp = b.rises;
                std::nth_element (tmp.begin(), tmp.begin() + (long) (tmp.size() / 2), tmp.end());
                usual = std::max (0.0, tmp[tmp.size() / 2]);
            }
            b.rises.push_back (rise);
            if (b.rises.size() > keep) b.rises.erase (b.rises.begin());
            // (and loud enough: -40 dBFS in the band. The owner, 2026-12-15: a laptop microphone's room noise, about -51 dBFS
            // with its rumble reaching -42 in the kick's band, made ~275 moves a minute at the old -55; at -40 none,
            // while the album keeps 99.7 % of its moves, ~80 % played 20 dB quieter, ~48 % 30 dB quieter)
            up = rise > usual + b.need && db > b.loud - 12 && db > -40;
        }
        b.since = up ? 0 : std::min (1000, b.since + 1);
        b.loud = std::max (db, b.loud - 0.06);   // (the recent loudest, falling about 7 dB a second)
        b.recent.push_back (db);
        if (b.recent.size() > 8) b.recent.erase (b.recent.begin());
    }
    // the kick alone; the snare's body and crack together
    return bands[0].since == 0 || (bands[1].since <= 3 && bands[2].since <= 3 && (bands[1].since == 0 || bands[2].since == 0));
}

bool BeatEars::hear (const float* x, int n) { return hearAt (x, n) >= 0; }

int BeatEars::hearAt (const float* x, int n)
{
    int attack = -1;
    for (int i = 0; i < n; ++i)
    {
        const double v = x[i];
        for (auto& b : bands)
        {
            double y = v;
            for (auto& f : b.filters) y = f.run (y);
            b.sum += y * y;
        }
        if (++filled == slice)
        {
            filled = 0;
            if (slicePassed() && attack < 0) attack = i;
        }
    }
    return attack;
}

bool BeatFollower::feed (bool attack, double now)
{
    if (! attack || now - lastAttack < 0.12 - 1e-6) return false;
    lastAttack = now;
    ++attacks;
    return ! jazz || attacks % 2 == 0;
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
