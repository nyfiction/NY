#!/usr/bin/env python3
"""Draws Wuv's app icon (Resources/AppIcon.png) in the family style of Chop / Jung / Mug Synth: their navy rounded
square with a lighter rim, cyan and gold; Wuv's own pink. From 1.0.19 (the owner chose version D of four, 2026-12-11).

Usage: Tools/make_icon.py <out.png> [variant] [size]   (variant default D; size default 1024)
Needs Pillow and numpy (the owner's ~/.venvs/audio has both):
  ~/.venvs/audio/bin/python Tools/make_icon.py Resources/AppIcon.png
Variants (shown to the owner): A everything (beamed note + star kept), B without note / star, C flat (no glow),
D = B with slightly bolder lines and the gold wave mirrored about the centre line (Wuv's icon)."""
import sys, math
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

NAVY = (20, 28, 51)
RIM = (47, 60, 99)
BAND = (36, 49, 84)
CYAN = (116, 221, 255)
PINK = (236, 116, 226)
GOLD = (232, 191, 90)
CY = 512


def spline (pts, n=40):
    """Catmull-Rom through pts (list of (x, y))."""
    p = [pts[0]] + pts + [pts[-1]]
    out = []
    for i in range (1, len (p) - 2):
        p0, p1, p2, p3 = map (np.array, (p[i - 1], p[i], p[i + 1], p[i + 2]))
        for t in np.linspace (0, 1, n, endpoint=False):
            t2, t3 = t * t, t * t * t
            out.append (tuple (0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2
                                      + (-p0 + 3 * p1 - 3 * p2 + p3) * t3)))
    out.append (pts[-1])
    return out


def thick (d, pts, k, r, col):
    for x, y in pts:
        d.ellipse ([(x - r) * k, (y - r) * k, (x + r) * k, (y + r) * k], fill=col)


def layer (W, fn):
    im = Image.new ("RGBA", (W, W), (0, 0, 0, 0))
    fn (ImageDraw.Draw (im))
    return im


def glow_of (im, k, blur, strength):
    g = im.filter (ImageFilter.GaussianBlur (blur * k))
    g.putalpha (g.getchannel ("A").point (lambda a: int (a * strength)))
    return g


def dense (pts, step=1.5):
    out = [pts[0]]
    for a, b in zip (pts, pts[1:]):
        dist = math.hypot (b[0] - a[0], b[1] - a[1])
        m = max (1, int (dist / step))
        for i in range (1, m + 1):
            out.append ((a[0] + (b[0] - a[0]) * i / m, a[1] + (b[1] - a[1]) * i / m))
    return out


# Wuv's shapes, traced from the original (design units 1024)
CYAN_PTS = [(150, 516), (180, 506), (205, 470), (232, 508), (262, 390), (292, 500), (318, 512),
            (342, 302), (370, 512), (405, 520), (432, 470), (452, 430), (476, 506), (512, 512)]
PINK_PTS = [(150, 612), (190, 560), (240, 548), (290, 600), (330, 716), (368, 560), (398, 428),
            (430, 520), (462, 470), (488, 510), (512, 512)]
GOLD_TOP = [(512, 512), (548, 470), (590, 378), (632, 392), (672, 430), (720, 440), (768, 400),
            (812, 330), (846, 302), (872, 318), (886, 380), (890, 450), (884, 512)]
GOLD_BOT = [(884, 512), (872, 548), (856, 506), (838, 560), (812, 470), (782, 580), (752, 548),
            (724, 600), (690, 556), (650, 588), (610, 600), (570, 560), (540, 528), (512, 512)]


def draw (variant, size=1024):
    S = 4
    W = 1024 * S
    k = S
    glow = variant in "ABD"
    lw = {"A": 9, "B": 9, "C": 11, "D": 12}[variant]
    img = Image.new ("RGBA", (W, W), (0, 0, 0, 0))
    d = ImageDraw.Draw (img)
    x0, x1 = 92 * k, 931 * k
    d.rounded_rectangle ([x0, x0, x1, x1], radius=190 * k, fill=RIM)
    d.rounded_rectangle ([x0 + 9 * k, x0 + 9 * k, x1 - 9 * k, x1 - 9 * k], radius=181 * k, fill=NAVY)

    # the selection band and the playhead
    d.rectangle ([512 * k, 250 * k, 680 * k, 774 * k], fill=BAND)

    # gold wave to the right
    if variant == "D":
        top = spline (GOLD_TOP[:])
        bot = [(x, 2 * CY - y) for x, y in reversed (top)]
    else:
        top, bot = spline (GOLD_TOP), spline (GOLD_BOT)
    poly = [(x * k, y * k) for x, y in top + bot]
    gold = layer (W, lambda dd: dd.polygon (poly, fill=GOLD))
    if glow:
        img.alpha_composite (glow_of (gold, k, 14, 0.35))
    img.alpha_composite (gold)

    # the two lines to the left: pink behind, cyan in front, each with a navy channel
    for pts, col in ((PINK_PTS, PINK), (CYAN_PTS, CYAN)):
        line = dense (spline (pts))
        under = layer (W, lambda dd: thick (dd, line, k, lw / 2 + 6, NAVY))
        img.alpha_composite (under)
        ln = layer (W, lambda dd: thick (dd, line, k, lw / 2, col))
        if glow:
            img.alpha_composite (glow_of (ln, k, 12, 0.6))
        img.alpha_composite (ln)

    # playhead on top
    d = ImageDraw.Draw (img)
    d.rounded_rectangle ([508 * k, 238 * k, 516 * k, 786 * k], radius=4 * k, fill=GOLD)

    if variant == "A":
        # beamed note and a four-point star, flat
        d.ellipse ([614 * k, 290 * k, 634 * k, 306 * k], fill=GOLD)
        d.ellipse ([644 * k, 282 * k, 664 * k, 298 * k], fill=GOLD)
        d.rectangle ([629 * k, 258 * k, 635 * k, 298 * k], fill=GOLD)
        d.rectangle ([659 * k, 250 * k, 665 * k, 290 * k], fill=GOLD)
        d.polygon ([(629 * k, 258 * k), (665 * k, 250 * k), (665 * k, 260 * k), (629 * k, 268 * k)], fill=GOLD)
        cx, cy, r = 764, 304, 22
        star = []
        for i in range (8):
            a = math.pi / 4 * i - math.pi / 2
            rr = r if i % 2 == 0 else r * 0.3
            star.append (((cx + rr * math.cos (a)) * k, (cy + rr * math.sin (a)) * k))
        d.polygon (star, fill=GOLD)

    return img.resize ((size, size), Image.LANCZOS)


if __name__ == "__main__":
    out = sys.argv[1]
    v = sys.argv[2] if len (sys.argv) > 2 else "D"
    size = int (sys.argv[3]) if len (sys.argv) > 3 else 1024
    draw (v, size).save (out)
    print ("Wrote", out)
