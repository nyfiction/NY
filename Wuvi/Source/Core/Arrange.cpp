#include "Arrange.h"
#include "Geometry.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

namespace wuvi::arrange
{
namespace
{
using geometry::Rect;

enum class Kind { single, mainFull, sideBySide, grid, stack, cameraWithCards, column, only };
struct Layout { Kind kind; int main = 0; };   // main: an index into shot.video

int firstOf (const Shot& s, bool camera)
{
    for (size_t i = 0; i < s.video.size(); ++i)
        if (isCamera (s.video[i]) == camera) return (int) i;
    return -1;
}

std::vector<Layout> layouts (const Shot& s)
{
    const int n = (int) s.video.size();
    if (n == 0) return {};
    if (n == 1) return { { Kind::single, 0 } };
    const int screen = firstOf (s, false), camera = firstOf (s, true);
    const bool mixed = screen >= 0 && camera >= 0;
    const int a = mixed ? screen : 0, b = mixed ? camera : 1;
    if (! s.portrait())
        return { { Kind::mainFull, a }, { Kind::mainFull, b }, { n == 2 ? Kind::sideBySide : Kind::grid, a } };
    if (mixed)
        return { { Kind::stack, a }, { Kind::cameraWithCards, b }, { Kind::mainFull, a } };
    return { { Kind::stack, a }, { Kind::mainFull, a }, { Kind::mainFull, b } };
}

// ---- placing one source ----
// No crop, as large as fits in `cell`, placed by `alignY` (0 top, 0.5 middle, 1 bottom)
void fitIn (VideoSource& v, Rect cell, double alignY = 0.5)
{
    v.layer.crop = {};
    const double a = geometry::aspect (v);
    double w = cell.w, h = w / a;
    if (h > cell.h) { h = cell.h; w = h * a; }
    v.layer.w = w;
    v.layer.h = h;
    v.layer.x = cell.x + (cell.w - w) / 2;
    v.layer.y = cell.y + (cell.h - h) * alignY;
}

// Cropped (evenly, on the long side) to the cell's shape, filling it exactly
void fillIn (VideoSource& v, Rect cell)
{
    v.layer.crop = {};
    const auto native = geometry::nativeSize (v);
    const bool turned = v.layer.rotation == 90 || v.layer.rotation == 270;
    const double sw = turned ? native.h : native.w, sh = turned ? native.w : native.h;   // as shown
    const double target = cell.w / std::max (1.0, cell.h);
    Crop c;
    if (sw / sh > target)
    {
        const int cut = (int) std::floor ((sw - sh * target) / 2);   // shown width: native width, or height if turned
        if (turned) c.top = c.bottom = cut; else c.left = c.right = cut;
    }
    else
    {
        const int cut = (int) std::floor ((sh - sw / target) / 2);
        if (turned) c.left = c.right = cut; else c.top = c.bottom = cut;
    }
    v.layer.crop = c;
    // the cell's box at the cropped picture's exact aspect (whole pixels of crop: a hair off the cell at most)
    const double a = geometry::aspect (v);
    double w = cell.w, h = w / a;
    if (h < cell.h) { h = cell.h; w = h * a; }
    v.layer.w = w;
    v.layer.h = h;
    v.layer.x = cell.x + (cell.w - w) / 2;
    v.layer.y = cell.y + (cell.h - h) / 2;
}

// The main picture filling the shot: a camera filled (cropped), a screen fitted whole
void full (VideoSource& v, const Shot& s)
{
    if (isCamera (v) || s.fill) fillIn (v, { 0, 0, (double) s.width, (double) s.height });
    else fitIn (v, { 0, 0, (double) s.width, (double) s.height });
}

double marginOf (const Shot& s) { return std::round (std::min (s.width, s.height) * 0.03); }

// ---- Fill (the owner, 2026-12-29): every picture cropped evenly, the whole shot covered, areas of one kind equal ----
// The small pictures in the corners, all one size (16:9); more than corners: rows further in
void equalInCorners (Shot& s, const std::vector<int>& which, const std::vector<int>& corners)
{
    if (which.empty()) return;
    const double m = marginOf (s), W = s.width, H = s.height;
    double w = s.portrait() ? (W - 3 * m) / 2 : W * 0.27, h = w * 9 / 16;
    // (the rows at the bottom and at the top share the height)
    const int perRound = (int) corners.size(), rounds = ((int) which.size() + perRound - 1) / perRound;
    const int rows = rounds * (perRound > 2 ? 2 : 1);
    if (const double room = (H - m * (rows + 1)) / rows; h > room) { h = room; w = h * 16 / 9; }
    for (size_t k = 0; k < which.size(); ++k)
    {
        const int corner = corners[k % corners.size()], level = (int) (k / corners.size());
        const bool right = corner == 0 || corner == 2, bottom = corner == 0 || corner == 1;
        const double y = bottom ? H - m - h - level * (h + m) : m + level * (h + m);
        fillIn (s.video[(size_t) which[k]], { right ? W - m - w : m, y, w, h });
    }
}

// Equal parts of `area`, in rows of `cols`; a short last row's are wider
void equalCells (Shot& s, const std::vector<int>& which, Rect area, int cols)
{
    const int n = (int) which.size(), rows = (n + cols - 1) / cols;
    for (int i = 0; i < n; ++i)
    {
        const int r = i / cols, inRow = std::min (cols, n - r * cols);
        const double w = area.w / inRow, h = area.h / rows;
        fillIn (s.video[(size_t) which[(size_t) i]], { area.x + (i % cols) * w, area.y + r * h, w, h });
    }
}

// Small pictures in the corners, in this order of corners (0 bottom right, 1 bottom left, 2 top right, 3 top left);
// more pictures than corners go on top of the ones there (towards the middle).
// Lined up (the owner, 2026-12-13): pictures in the same row (the same level of the bottom or top corners) get the
// same top AND bottom, pictures in the same column (the same side) the same left AND right, resized to match. A
// picture held both ways: a camera is cropped to the box; a screen is never cropped (its text stays whole): it keeps
// its shape inside the box, on the box's outer edges. A row's height and a column's width follow its screens.
void inCorners (Shot& s, const std::vector<int>& which, const std::vector<int>& corners)
{
    if (s.fill) { equalInCorners (s, which, corners); return; }
    const double m = marginOf (s), W = s.width, H = s.height;
    struct Item { int index, corner, level; bool right, bottom, camera; double a, w, h; };
    std::vector<Item> items;
    std::vector<int> pile (4, 0);
    for (size_t k = 0; k < which.size(); ++k)
    {
        auto& v = s.video[(size_t) which[k]];
        v.layer.crop = {};
        const double frac = s.portrait() ? (isCamera (v) ? 0.40 : 0.60) : (isCamera (v) ? 0.25 : 0.32);
        const double a = geometry::aspect (v);
        double w = W * frac, h = w / a;
        const double maxH = H * (s.portrait() ? 0.28 : 0.40);
        if (h > maxH) { h = maxH; w = h * a; }
        const int corner = corners[k % corners.size()];
        items.push_back ({ which[k], corner, pile[(size_t) corner]++, corner == 0 || corner == 2, corner == 0 || corner == 1,
                           isCamera (v), a, w, h });
    }
    // rows: (bottom, level); columns: the side
    auto rowOf = [] (const Item& t) { return (t.bottom ? 0 : 100) + t.level; };
    auto sharesRow = [&] (const Item& t)
    { for (const auto& o : items) if (&o != &t && rowOf (o) == rowOf (t)) return true; return false; };
    auto sharesColumn = [&] (const Item& t)
    { for (const auto& o : items) if (&o != &t && o.right == t.right) return true; return false; };
    // a group's size: its screens' (the largest), else its cameras' (the largest)
    auto pick = [] (const std::vector<std::pair<bool, double>>& v)
    {
        double screens = 0, cameras = 0;
        for (const auto& [camera, x] : v) (camera ? cameras : screens) = std::max (camera ? cameras : screens, x);
        return screens > 0 ? screens : cameras;
    };
    std::map<int, double> rowH;
    for (const auto& t : items)
        if (sharesRow (t))
        {
            std::vector<std::pair<bool, double>> v;
            for (const auto& o : items) if (rowOf (o) == rowOf (t)) v.push_back ({ o.camera, o.h });
            rowH[rowOf (t)] = pick (v);
        }
    // widths once the rows are set (a row's picture follows its new height)
    auto widthAfterRow = [&] (const Item& t) { return rowH.count (rowOf (t)) ? rowH[rowOf (t)] * t.a : t.w; };
    std::map<bool, double> colW;
    for (const auto& t : items)
        if (sharesColumn (t))
        {
            std::vector<std::pair<bool, double>> v;
            for (const auto& o : items) if (o.right == t.right) v.push_back ({ o.camera, widthAfterRow (o) });
            colW[t.right] = pick (v);
        }
    // each picture's box
    struct Box { double w, h; bool both; };
    auto boxOf = [&] (const Item& t) -> Box
    {
        const bool row = rowH.count (rowOf (t)) > 0, col = colW.count (t.right) > 0;
        if (row && col) return { colW[t.right], rowH[rowOf (t)], true };
        // a camera that would grow past a small picture's limits (an upright phone in a wide column) is cropped
        const double maxW = W * (s.portrait() ? 0.6 : 0.4), maxH = H * (s.portrait() ? 0.28 : 0.40);
        if (row)
        {
            const double h = rowH[rowOf (t)], w = h * t.a;
            if (t.camera && w > maxW) return { maxW, h, true };
            return { w, h, false };
        }
        if (col)
        {
            const double w = colW[t.right], h = w / t.a;
            if (t.camera && h > maxH) return { w, maxH, true };
            return { w, h, false };
        }
        return { t.w, t.h, false };
    };
    // everything smaller alike if a row is too wide or a side too tall for the shot
    double k = 1;
    std::map<int, double> rowWidth, rowHeight;
    std::map<bool, double> sideHeight;
    for (const auto& t : items)
    {
        const auto b = boxOf (t);
        rowWidth[rowOf (t)] += b.w;
        rowHeight[rowOf (t)] = std::max (rowHeight[rowOf (t)], b.h);
    }
    for (const auto& [r, h] : rowHeight) sideHeight[r < 100] += h + m;   // (bottom and top piles on one side share it)
    for (const auto& [r, w] : rowWidth) if (w > W - 3 * m) k = std::min (k, (W - 3 * m) / w);
    double tallest = 0;
    for (const auto& [b, h] : sideHeight) tallest += h;
    if (tallest > H - m) k = std::min (k, (H - m) / tallest);
    // placed: bottom rows up from the bottom, top rows down from the top
    std::map<int, double> rowY;
    {
        double down = m, up = H - m;
        std::vector<int> rows;
        for (const auto& [r, h] : rowHeight) rows.push_back (r);
        std::sort (rows.begin(), rows.end());
        for (int r : rows)
        {
            const double h = rowHeight[r] * k;
            if (r < 100) { up -= h; rowY[r] = up; up -= m; }
            else { rowY[r] = down; down += h + m; }
        }
    }
    for (const auto& t : items)
    {
        auto& v = s.video[(size_t) t.index];
        const auto b = boxOf (t);
        const double bw = b.w * k, bh = b.h * k, rh = rowHeight[rowOf (t)] * k;
        const double x = t.right ? W - m - bw : m;
        const double y = t.bottom ? rowY[rowOf (t)] + rh - bh : rowY[rowOf (t)];   // (on the row's outer edge)
        if (b.both && t.camera) { fillIn (v, { x, y, bw, bh }); continue; }
        double w = bw, h = bh;
        if (b.both)   // a screen held both ways: its own shape inside the box, on the box's outer edges
        {
            h = std::min (bh, bw / t.a);
            w = h * t.a;
        }
        v.layer.w = w;
        v.layer.h = h;
        v.layer.x = t.right ? x + bw - w : x;
        v.layer.y = t.bottom ? y + bh - h : y;
    }
}

// The main source to the bottom of the drawing order; returns the others' indices (after the move)
std::vector<int> mainToBottom (Shot& s, int main)
{
    auto v = s.video[(size_t) main];
    s.video.erase (s.video.begin() + main);
    s.video.insert (s.video.begin(), v);
    std::vector<int> rest;
    for (int i = 1; i < (int) s.video.size(); ++i) rest.push_back (i);
    return rest;
}

void sideBySide (Shot& s, int main)
{
    mainToBottom (s, main);
    auto& a = s.video[0];
    auto& b = s.video[1];
    const double W = s.width, H = s.height;
    if (s.fill)   // the whole height: halves, or two thirds for the screen
    {
        const double wa = isCamera (a) == isCamera (b) ? W / 2 : W * 2 / 3;
        fillIn (a, { 0, 0, wa, H });
        fillIn (b, { wa, 0, W - wa, H });
        return;
    }
    if (isCamera (a) == isCamera (b))
    {
        // two of a kind: halves
        const Rect left { 0, 0, W / 2, H }, right { W / 2, 0, W / 2, H };
        if (isCamera (a)) { fillIn (a, left); fillIn (b, right); return; }
        // two screens: the same height (the lower of the two fitted ones), each in the middle of its half
        a.layer.crop = {};
        b.layer.crop = {};
        const double ra = geometry::aspect (a), rb = geometry::aspect (b);
        const double h = std::min ({ H, W / 2 / ra, W / 2 / rb });
        const double y = (H - h) / 2;
        fitIn (a, { 0, y, W / 2, h });
        fitIn (b, { W / 2, y, W / 2, h });
        return;
    }
    // the screen takes about two thirds of the width (whole), the camera the rest of the row, at the same height
    a.layer.crop = {};
    const double ra = geometry::aspect (a);
    const double h = std::min (H, W * 2.0 / 3.0 / ra);
    const double wa = h * ra;
    const double y = (H - h) / 2;
    fitIn (a, { 0, y, wa, h });
    fillIn (b, { wa, y, W - wa, h });
}

void grid (Shot& s, int main)
{
    mainToBottom (s, main);
    const int n = (int) s.video.size();
    const int cols = (int) std::ceil (std::sqrt ((double) n)), rows = (n + cols - 1) / cols;
    if (s.fill)
    {
        const double W = s.width, H = s.height;
        std::vector<int> all;
        for (int i = 0; i < n; ++i) all.push_back (i);
        if (n == 3)   // one (a camera: a face survives the crop, a screen's text may not) in a tall half, two in the other
        {
            const int tall = std::max (0, firstOf (s, true));
            std::erase (all, tall);
            fillIn (s.video[(size_t) tall], { W / 2, 0, W / 2, H });
            equalCells (s, all, { 0, 0, W / 2, H }, 1);
        }
        else equalCells (s, all, { 0, 0, W, H }, cols);
        return;
    }
    const double cw = (double) s.width / cols, ch = (double) s.height / rows;
    auto cellOf = [&] (int i)
    {
        const int r = i / cols, c = i % cols;
        const int inRow = std::min (cols, n - r * cols);
        const double x0 = (s.width - inRow * cw) / 2;   // a short last row is centred
        return Rect { x0 + c * cw, r * ch, cw, ch };
    };
    // a row: all at the same top and bottom: the height its screens fit at (the lowest), else the cell's
    std::vector<double> rowH ((size_t) rows, ch);
    for (int i = 0; i < n; ++i)
    {
        auto& v = s.video[(size_t) i];
        v.layer.crop = {};
        if (! isCamera (v)) rowH[(size_t) (i / cols)] = std::min (rowH[(size_t) (i / cols)], std::min (ch, cw / geometry::aspect (v)));
    }
    // a column: cameras as wide as its screens (the narrowest), else the cell
    std::vector<double> colW ((size_t) cols, cw);
    for (int i = 0; i < n; ++i)
        if (! isCamera (s.video[(size_t) i]))
        {
            const double w = rowH[(size_t) (i / cols)] * geometry::aspect (s.video[(size_t) i]);
            colW[(size_t) (i % cols)] = std::min (colW[(size_t) (i % cols)], w);
        }
    for (int i = 0; i < n; ++i)
    {
        auto& v = s.video[(size_t) i];
        const auto cell = cellOf (i);
        const double h = rowH[(size_t) (i / cols)], y = cell.y + (ch - h) / 2;
        if (isCamera (v))
        {
            const double w = colW[(size_t) (i % cols)];
            fillIn (v, { cell.x + (cw - w) / 2, y, w, h });
        }
        else fitIn (v, { cell.x, y, cw, h });
    }
}

// Vertical: one above the other, the full width. Screens first (cropped to at most square), cameras sharing the rest.
void stack (Shot& s)
{
    std::stable_partition (s.video.begin(), s.video.end(), [] (const VideoSource& v) { return ! isCamera (v); });
    const double W = s.width, H = s.height;
    if (s.fill)   // equal bands
    {
        std::vector<int> all;
        for (int i = 0; i < (int) s.video.size(); ++i) all.push_back (i);
        equalCells (s, all, { 0, 0, W, H }, 1);
        return;
    }
    std::vector<int> screens, cameras;
    for (int i = 0; i < (int) s.video.size(); ++i) (isCamera (s.video[(size_t) i]) ? cameras : screens).push_back (i);
    std::vector<double> heights;
    double screensH = 0;
    for (int i : screens)
    {
        auto& v = s.video[(size_t) i];
        v.layer.crop = {};
        const double h = W / std::min (1.0, geometry::aspect (v));   // landscape: cropped square; portrait: whole, full width
        heights.push_back (h);
        screensH += h;
    }
    const double cameraMin = cameras.empty() ? 0.0 : H * 0.3 * std::min<size_t> (2, cameras.size());
    const double room = H - cameraMin;
    const double k = screensH > room ? room / screensH : 1.0;
    screensH *= k;
    double y = cameras.empty() ? (H - screensH) / 2 : 0.0;
    for (size_t j = 0; j < screens.size(); ++j)
    {
        const double h = heights[j] * k;
        fillIn (s.video[(size_t) screens[j]], { 0, y, W, h });
        y += h;
    }
    if (cameras.empty()) return;
    const double ch = (H - y) / cameras.size();
    for (int i : cameras)
    {
        fillIn (s.video[(size_t) i], { 0, y, W, ch });
        y += ch;
    }
}

// Vertical: the camera fills the shot; the screens are wide cards at the top, other cameras in the bottom corners
void cameraWithCards (Shot& s, int main)
{
    const auto rest = mainToBottom (s, main);
    full (s.video[0], s);
    const double m = marginOf (s), W = s.width;
    double y = m * 2;
    std::vector<int> others;
    // the cards one above the other at ONE width (the same left and right), smaller alike if they'd pass 45% of
    // the shot's height
    std::vector<int> cards;
    double total = 0;
    for (int i : rest)
    {
        auto& v = s.video[(size_t) i];
        if (isCamera (v)) { others.push_back (i); continue; }
        v.layer.crop = {};
        cards.push_back (i);
        total += W * 0.9 / (s.fill ? 16.0 / 9 : geometry::aspect (v));
    }
    const double cw = W * 0.9 * std::min (1.0, s.height * 0.45 / std::max (1.0, total));
    for (int i : cards)
    {
        auto& v = s.video[(size_t) i];
        if (s.fill) fillIn (v, { (W - cw) / 2, y, cw, cw * 9 / 16 });   // (alike)
        else fitIn (v, { (W - cw) / 2, y, cw, cw / geometry::aspect (v) }, 0.0);
        y += v.layer.h + m;
    }
    inCorners (s, others, { 0, 1 });
}

// Vertical, Fill: a landscape screen covering the whole shot would lose most of its width, so it takes the upper two
// thirds, and the others share the rest equally (up to three in a row)
void screenAbove (Shot& s, const std::vector<int>& rest)
{
    const double W = s.width, H = s.height, h = std::round (H * 0.675);
    fillIn (s.video[0], { 0, 0, W, h });
    const int n = (int) rest.size();
    equalCells (s, rest, { 0, h, W, H - h }, n <= 3 ? n : (n + 1) / 2);
}

// The main picture three quarters of the width, the others in a column beside it as tall as it: nothing covered
void column (Shot& s, int main)
{
    const auto rest = mainToBottom (s, main);
    const double W = s.width, H = s.height;
    auto& a = s.video[0];
    if (s.fill)
    {
        fillIn (a, { 0, 0, W * 0.75, H });
        equalCells (s, rest, { W * 0.75, 0, W * 0.25, H }, 1);
        return;
    }
    a.layer.crop = {};
    double w = W * 0.75, h = H * 0.75;   // (a camera: cropped to the shot's shape)
    if (! isCamera (a))
    {
        const double ra = geometry::aspect (a);
        h = std::min (H, w / ra);
        w = h * ra;
    }
    const double cw = std::min (W - w, W * 0.35);   // (beside a narrow screen: no wider than this)
    const double x = (W - w - cw) / 2, y = (H - h) / 2, ch = h / (double) rest.size();
    if (isCamera (a)) fillIn (a, { x, y, w, h }); else fitIn (a, { x, y, w, h });
    for (size_t i = 0; i < rest.size(); ++i)
    {
        auto& v = s.video[(size_t) rest[i]];
        const Rect cell { x + w, y + ch * (double) i, cw, ch };
        if (isCamera (v)) fillIn (v, cell); else fitIn (v, cell);
    }
}

void lone (Shot& s)
{
    auto& v = s.video[0];
    // a landscape screen in a vertical shot: its middle, square, across the shot; otherwise full
    if (s.portrait() && ! isCamera (v) && ! s.fill)
    {
        v.layer.crop = {};
        if (geometry::aspect (v) > 1.0)
        {
            const double W = s.width;
            fillIn (v, { 0, (s.height - W) / 2, W, W });
            return;
        }
    }
    full (v, s);
}

std::string describe (const Shot& s, const Layout& l)
{
    const auto& main = s.video[(size_t) l.main].name;
    switch (l.kind)
    {
        case Kind::single: return main + " full";
        case Kind::mainFull: return main + " full, the rest in the corners";
        case Kind::sideBySide: return "Side by side";
        case Kind::grid: return "Grid";
        case Kind::stack: return "Stacked";
        case Kind::cameraWithCards: return main + " full, the screens above it";
        case Kind::column: return main + " large, the rest beside it";
        case Kind::only: return main + " only";
    }
    return {};
}
} // namespace

bool isCamera (const VideoSource& v)
{
    return v.kind == VideoKind::camera || (v.kind == VideoKind::testPattern && v.device.rfind ("picture:camera|", 0) == 0);
}

namespace
{
// The pictures Auto Arrange lays out: the shown ones (the owner, 2026-12-26: a muted one takes no part), without the
// texts (placed after them: in front). One muted by a layout, not by the user, counts as shown.
Shot picturesOf (const Shot& s)
{
    Shot p = s;
    for (auto& v : p.video) if (v.layer.mutedByLayout) v.layer.setMuted (false);
    std::erase_if (p.video, [] (const VideoSource& v) { return v.kind == VideoKind::text || ! v.layer.visible; });
    return p;
}

bool overlaps (const Layer& a, const Layer& b)
{
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

// The owner (2026-12-13): texts go to the bottom middle (a lower third), or the top middle if a small picture (a
// camera in a corner) is in the way; several stack; one wider than 80% of the shot is made smaller to fit
void placeTexts (Shot& s, std::vector<VideoSource> texts)
{
    if (texts.empty()) return;
    const double W = s.width, H = s.height, m = std::round (std::min (W, H) * 0.06);
    std::vector<Layer> small;   // the pictures a text mustn't cover (not the full-size one)
    for (const auto& v : s.video)
        if (v.layer.visible && v.layer.w * v.layer.h < W * H * 0.6) small.push_back (v.layer);
    auto sized = [&] (VideoSource& t)
    {
        const double maxW = W * 0.8;
        if (t.layer.w > maxW) { const double k = maxW / t.layer.w; t.layer.w *= k; t.layer.h *= k; }
        t.layer.x = (W - t.layer.w) / 2;
    };
    for (auto& t : texts) sized (t);
    // bottom first: each text above the one before it
    bool clear = true;
    double y = H - m;
    for (auto& t : texts)
    {
        y -= t.layer.h;
        t.layer.y = y;
        y -= m / 2;
        for (const auto& l : small) if (overlaps (t.layer, l)) clear = false;
    }
    if (! clear)
    {
        y = m;
        for (auto& t : texts) { t.layer.y = y; y += t.layer.h + m / 2; }
    }
    for (auto& t : texts) s.video.push_back (t);
}
} // namespace

int count (const Shot& s) { return (int) layouts (picturesOf (s)).size(); }

std::string name (const Shot& s0, int k)
{
    const auto s = picturesOf (s0);
    const auto list = layouts (s);
    if (list.empty()) return {};
    return describe (s, list[(size_t) (((k % (int) list.size()) + (int) list.size()) % (int) list.size())]);
}

int next (const Shot& s)
{
    const int n = count (s);
    return n == 0 ? 0 : (s.arrangement + 1 + n) % n;
}

namespace
{
// Lays the shot out as `choose` says for its shown pictures (it is given only those, and may change their order; none:
// nothing changes). Texts are placed after them, or left where they are (`keepTexts`).
template <typename Choose>
bool layOut (Shot& s, Choose choose, bool keepTexts)
{
    for (auto& v : s.video) if (v.layer.mutedByLayout) v.layer.setMuted (false);
    // aside: the muted ones, pictures and texts: they stay muted, as they are, at their place in the list
    std::vector<std::pair<size_t, VideoSource>> aside;
    auto stays = [&] (const VideoSource& v) { return ! v.layer.visible || (keepTexts && v.kind == VideoKind::text); };
    for (size_t i = 0; i < s.video.size(); ++i) if (stays (s.video[i])) aside.push_back ({ i, s.video[i] });
    std::erase_if (s.video, stays);
    // the texts aside: the pictures are laid out, then the texts placed in front of them
    std::vector<VideoSource> texts;
    for (const auto& v : s.video) if (v.kind == VideoKind::text) texts.push_back (v);
    std::erase_if (s.video, [] (const VideoSource& v) { return v.kind == VideoKind::text; });
    const std::optional<Layout> l = choose (s);
    if (l)
        switch (l->kind)
        {
            case Kind::single: lone (s); break;
            case Kind::mainFull:
            {
                const auto rest = mainToBottom (s, l->main);
                s.video[0].layer.crop = {};
                if (s.fill && s.portrait() && ! rest.empty() && ! isCamera (s.video[0]) && geometry::aspect (s.video[0]) > 1)
                {
                    screenAbove (s, rest);
                    break;
                }
                full (s.video[0], s);
                inCorners (s, rest, { 0, 1, 2, 3 });
                break;
            }
            case Kind::sideBySide: sideBySide (s, l->main); break;
            case Kind::grid: grid (s, l->main); break;
            case Kind::stack: stack (s); break;
            case Kind::cameraWithCards: cameraWithCards (s, l->main); break;
            case Kind::column: column (s, l->main); break;
            case Kind::only:
                mainToBottom (s, l->main);
                lone (s);
                for (size_t i = 1; i < s.video.size(); ++i)
                {
                    s.video[i].layer.visible = false;
                    s.video[i].layer.mutedByLayout = true;
                }
                break;
        }
    placeTexts (s, std::move (texts));
    for (const auto& [i, v] : aside) s.video.insert (s.video.begin() + (std::ptrdiff_t) i, v);   // (lowest first)
    return l.has_value();
}

// The Layout section's list, for a shot of shown pictures only
struct Entry { const char* id; const char* name; Layout layout; };
std::vector<Entry> entries (const Shot& s)
{
    const int n = (int) s.video.size();
    if (n == 0) return {};
    if (n == 1) return { { "full", "Full", { Kind::single, 0 } } };
    const int screen = firstOf (s, false), camera = firstOf (s, true), main = screen >= 0 ? screen : camera;
    const bool tall = s.portrait();
    std::vector<Entry> list;
    if (tall) list.push_back ({ "stack", "Stacked", { Kind::stack, main } });
    if (screen >= 0) list.push_back ({ "screenBig", "Screen big", { Kind::mainFull, screen } });
    if (camera >= 0) list.push_back ({ "cameraBig", "Camera big", { tall && screen >= 0 ? Kind::cameraWithCards : Kind::mainFull, camera } });
    if (! tall && n == 2) list.push_back ({ "side", "Side by side", { Kind::sideBySide, main } });
    if (! tall && n > 2)
    {
        list.push_back ({ "grid", "Grid", { Kind::grid, main } });
        list.push_back ({ "column", "Column", { Kind::column, main } });
    }
    if (screen >= 0) list.push_back ({ "screenOnly", "Screen only", { Kind::only, screen } });
    if (camera >= 0) list.push_back ({ "cameraOnly", "Camera only", { Kind::only, camera } });
    return list;
}

std::optional<Layout> layoutFor (const Shot& shown, const std::string& id)
{
    for (const auto& e : entries (shown)) if (id == e.id) return e.layout;
    return std::nullopt;
}

bool put (Shot& s, const std::string& id, bool keepTexts)
{
    // (Auto Arrange goes on from here: which of its layouts this is, if any)
    int same = -1;
    if (! layOut (s, [&] (const Shot& shown)
                  {
                      const auto l = layoutFor (shown, id);
                      const auto list = layouts (shown);
                      for (size_t i = 0; l && i < list.size(); ++i)
                          if (list[i].kind == l->kind && list[i].main == l->main) same = (int) i;
                      return l;
                  }, keepTexts)) return false;
    s.arrangement = same;
    return true;
}
} // namespace

void apply (Shot& s, int k)
{
    int used = -1;
    if (layOut (s, [&] (const Shot& shown) -> std::optional<Layout>
                {
                    const auto list = layouts (shown);
                    if (list.empty()) return std::nullopt;
                    used = ((k % (int) list.size()) + (int) list.size()) % (int) list.size();
                    return list[(size_t) used];
                }, false)) s.arrangement = used;
}

// ------------------------------------------------------------------------------------------ the Layout section
std::vector<Option> options (const Shot& s)
{
    std::vector<Option> out;
    for (const auto& e : entries (picturesOf (s))) out.push_back ({ e.id, e.name });
    return out;
}

void use (Shot& s, const std::string& id)
{
    if (! layoutFor (picturesOf (s), id)) return;
    put (s, id, false);
    s.swaps = 0;
}

void refit (Shot& s, const std::string& id) { put (s, id, true); }

void setFill (Shot& s, bool fill)
{
    if (s.fill == fill) return;
    const auto id = currentOption (s);
    s.fill = fill;
    if (! id.empty()) refit (s, id);
}

std::string currentOption (const Shot& s)
{
    // the layout that would change nothing: the same pictures in the same order and places
    auto pictures = [] (Shot p)
    {
        std::erase_if (p.video, [] (const VideoSource& v) { return v.kind == VideoKind::text; });
        return p;
    };
    const auto now = pictures (s);
    auto near = [] (double a, double b) { return std::abs (a - b) < 1.0; };   // (a pixel of the shot)
    for (const auto& o : options (s))
    {
        auto then = now;
        put (then, o.id, true);
        bool same = true;
        for (size_t i = 0; i < now.video.size() && same; ++i)
        {
            const auto& a = now.video[i];
            const auto& b = then.video[i];
            const auto& p = a.layer;
            const auto& q = b.layer;
            same = a.id == b.id && p.visible == q.visible
                && (! p.visible || (near (p.x, q.x) && near (p.y, q.y) && near (p.w, q.w) && near (p.h, q.h) && p.crop == q.crop));
        }
        if (same) return o.id;
    }
    return {};
}

Swap nextSwap (const Shot& s, const std::string& id)
{
    const auto shown = picturesOf (s);
    if (! layoutFor (shown, id)) return Swap::none;
    const auto cameras = std::count_if (shown.video.begin(), shown.video.end(), [] (const VideoSource& v) { return isCamera (v); });
    const bool c = cameras > 1 && id != "screenOnly", d = (std::ptrdiff_t) shown.video.size() - cameras > 1 && id != "cameraOnly";
    if (c && d) return s.swaps % 2 == 0 ? Swap::cameras : Swap::screens;
    return c ? Swap::cameras : d ? Swap::screens : Swap::none;
}

Swap swap (Shot& s, const std::string& id)
{
    const auto which = nextSwap (s, id);
    if (which == Swap::none) return which;
    // each one's place in the list goes to the next of its kind, the first one's to the last (the user's muted ones
    // and the texts keep theirs); the layout then puts them where their place says
    std::vector<size_t> places;
    for (size_t i = 0; i < s.video.size(); ++i)
    {
        const auto& v = s.video[i];
        if (v.kind != VideoKind::text && (v.layer.visible || v.layer.mutedByLayout) && isCamera (v) == (which == Swap::cameras)) places.push_back (i);
    }
    for (size_t i = 0; i + 1 < places.size(); ++i) std::swap (s.video[places[i]], s.video[places[i + 1]]);
    put (s, id, true);
    ++s.swaps;
    return which;
}

// ------------------------------------------------------------------------------------------ presets
const std::vector<PresetInfo>& presets()
{
    static const std::vector<PresetInfo> list {
        { Preset::empty, "Empty", false, false },
        { Preset::desktop, "Desktop", false, false },
        { Preset::desktopCam, "Desktop and Cam", false, true },
        { Preset::verticalDesktop, "Vertical Desktop", true, false },
        { Preset::verticalDesktopCam, "Vertical Desktop and Cam", true, true },
    };
    return list;
}

const PresetInfo& info (Preset p)
{
    for (const auto& i : presets()) if (i.preset == p) return i;
    return presets().front();
}

void applyPreset (Project& p, Shot& s, Preset preset, const PresetDevices& d)
{
    if (preset == Preset::empty) return;
    const auto& pi = info (preset);
    {
        VideoSource v;
        v.id = p.newId ('v');
        v.kind = VideoKind::display;
        v.device = d.displayId;
        v.deviceName = d.displayName;
        v.name = Project::freeName (s, "Display");
        v.nativeW = d.displayW > 0 ? d.displayW : 1920;
        v.nativeH = d.displayH > 0 ? d.displayH : 1080;
        v.layer = { 0, 0, (double) v.nativeW, (double) v.nativeH };
        s.video.push_back (v);
    }
    if (pi.camera)
    {
        VideoSource v;
        v.id = p.newId ('v');
        v.kind = VideoKind::camera;
        v.device = d.cameraId;
        v.deviceName = d.cameraName;
        v.name = Project::freeName (s, "Camera");
        v.showCursor = false;
        v.nativeW = d.cameraW > 0 ? d.cameraW : 1920;
        v.nativeH = d.cameraH > 0 ? d.cameraH : 1080;
        v.layer = { 0, 0, (double) v.nativeW, (double) v.nativeH };
        s.video.push_back (v);
    }
    // the sound is the project's (0.3.0): the default input and the Mac's sound, unless the project has them already
    if (! d.micDevice.empty()
        && std::none_of (p.audio.begin(), p.audio.end(), [&] (const AudioSource& x) { return x.kind == AudioKind::input && x.device == d.micDevice; }))
    {
        AudioSource a;
        a.id = p.newId ('a');
        a.kind = AudioKind::input;
        a.device = a.deviceName = d.micDevice;
        a.firstChannel = 0;
        a.channels = 1;
        a.name = p.freeAudioName ("Mic");
        p.audio.push_back (a);
    }
    if (std::none_of (p.audio.begin(), p.audio.end(), [] (const AudioSource& x) { return x.kind == AudioKind::system; }))
    {
        AudioSource a;
        a.id = p.newId ('a');
        a.kind = AudioKind::system;
        a.name = "System audio";
        a.channels = 2;
        p.audio.push_back (a);
    }
    apply (s, 0);
}
double margin (const Shot& s) { return marginOf (s); }

namespace
{
// The places lined up with the small pictures already in the shot (front first; each: its row's other side, next to it
// in the row, its column's other end, next to it in the column), at the picture's shape; then the free corners at
// Auto Arrange's size (`corners`). `v` itself is left out of the shot's pictures.
struct Places { bool anyPicture = false; std::vector<Rect> linedUp, corners; };
Places placesFor (const VideoSource& v, const Shot& s)
{
    Places out;
    const double W = s.width, H = s.height, m = marginOf (s);
    std::vector<Rect> small;   // the small pictures there, front first
    for (auto o = s.video.rbegin(); o != s.video.rend(); ++o)
    {
        if (o->id == v.id || o->kind == VideoKind::text || ! o->layer.visible) continue;
        out.anyPicture = true;
        const auto r = geometry::boxOf (o->layer);
        if (r.w * r.h < 0.5 * W * H) small.push_back (r);
    }
    // a place inside the shot, not over another small picture, not too big
    auto fits = [&] (const Rect& r)
    {
        if (r.w < 16 || r.h < 16 || r.w > W * 0.6 || r.h > H * 0.6) return false;
        if (r.x < -0.5 || r.y < -0.5 || r.x + r.w > W + 0.5 || r.y + r.h > H + 0.5) return false;
        for (const auto& q : small)
            if (r.x < q.x + q.w - 0.5 && q.x < r.x + r.w - 0.5 && r.y < q.y + q.h - 0.5 && q.y < r.y + r.h - 0.5) return false;
        return true;
    };
    const double a = geometry::aspect (v);
    for (const auto& t : small)
    {
        const bool right = t.x + t.w / 2 > W / 2, bottom = t.y + t.h / 2 > H / 2;
        const double rw = t.h * a;   // in its row: its height
        const double ch = t.w / a;   // in its column: its width
        for (const Rect r : { Rect { right ? m : W - m - rw, t.y, rw, t.h },                  // the row's other side
                              Rect { right ? t.x - m - rw : t.x + t.w + m, t.y, rw, t.h },    // the row, next to it
                              Rect { t.x, bottom ? m : H - m - ch, t.w, ch },                 // the column's other end
                              Rect { t.x, bottom ? t.y - m - ch : t.y + t.h + m, t.w, ch } }) // the column, next to it
            if (fits (r)) out.linedUp.push_back (r);
    }
    // Auto Arrange's size for a small picture, in the corners (bottom right first)
    const double frac = s.portrait() ? (isCamera (v) ? 0.40 : 0.60) : (isCamera (v) ? 0.25 : 0.32);
    double w = W * frac, h = w / a;
    if (const double maxH = H * (s.portrait() ? 0.28 : 0.40); h > maxH) { h = maxH; w = h * a; }
    for (const Rect r : { Rect { W - m - w, H - m - h, w, h }, Rect { m, H - m - h, w, h }, Rect { W - m - w, m, w, h }, Rect { m, m, w, h } })
        if (fits (r)) out.corners.push_back (r);
    if (out.corners.empty()) out.corners.push_back ({ W - m - w, H - m - h, w, h });
    return out;
}

void putAt (VideoSource& v, Rect r)
{
    v.layer.x = std::round (r.x);
    v.layer.y = std::round (r.y);
    v.layer.w = r.w;
    v.layer.h = r.h;
}
} // namespace

void placeNew (VideoSource& v, const Shot& s)
{
    const auto places = placesFor (v, s);
    if (! places.anyPicture) { geometry::fit (v, s.width, s.height); return; }
    v.layer.crop = {};
    v.layer.zoom = 1;
    putAt (v, ! places.linedUp.empty() ? places.linedUp.front() : places.corners.front());
}

bool lineUp (VideoSource& v, const Shot& s)
{
    if (v.kind == VideoKind::text || ! v.layer.visible) return false;
    const auto box = geometry::boxOf (v.layer);
    if (box.w * box.h >= 0.5 * s.width * s.height) return false;   // (a big picture keeps its place)
    const auto places = placesFor (v, s);
    if (places.linedUp.empty()) return false;
    // the lined-up place nearest to where it was
    const auto c = box.centre();
    auto dist = [&] (const Rect& r) { const auto d = r.centre(); return std::hypot (d.x - c.x, d.y - c.y); };
    const auto best = std::min_element (places.linedUp.begin(), places.linedUp.end(),
                                        [&] (const Rect& p, const Rect& q) { return dist (p) < dist (q); });
    putAt (v, *best);
    return true;
}
} // namespace wuvi::arrange
