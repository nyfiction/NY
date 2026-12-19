#!/usr/bin/env python3
"""Draws Deep's icon (docs/icon/deep-icon.png, 1024 px, and deep-icon-128.png) in the NY family style of Chop / Eeq /
Jung / Mug / Ox / Wuv / Wuvi: their navy rounded square with a lighter rim, cyan and gold, a soft glow. Deep's own: a
cyan whale (the deep singer: Deep is made for sung bass) under one long, low gold wave; the four grooves on its throat
are a bass's four strings. Chosen by the owner from four options (A, "Whale"), 2026-12-18.

Usage: ~/.venvs/audio/bin/python Tools/make_icon.py [out.png] [size]   (default docs/icon/deep-icon.png, 1024)
Needs Pillow and numpy."""
import os, sys
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

NAVY = (20, 28, 51)
RIM = (47, 60, 99)
CYAN = (116, 221, 255)
GOLD = (232, 191, 90)
K = 4            # drawn at 4 x, then scaled down
W = 1024 * K

# the wave over the whale: from x to x, its middle, half its height, how many periods
WAVE_X0, WAVE_X1, WAVE_Y, WAVE_AMP, WAVE_PERIODS = 190, 834, 262, 42, 1.5
# the whale's outline, clockwise from the mouth; each list is one smooth curve, with a corner where two meet
BACK = [(186, 590), (200, 510), (270, 445), (390, 415), (510, 430), (610, 480), (690, 510), (742, 480), (764, 420)]
TAIL = [[(764, 420), (725, 398), (690, 385), (664, 350)], [(664, 350), (725, 338), (790, 385)],
        [(790, 385), (815, 335), (866, 322)], [(866, 322), (862, 375), (838, 410), (806, 430)]]
BELLY = [(806, 430), (806, 530), (750, 640), (640, 725), (490, 765), (340, 750), (232, 695), (186, 590)]
FLIPPER = [[(470, 610), (560, 640), (640, 720), (668, 810)],
           [(668, 810), (570, 790), (480, 720), (440, 640), (470, 610)]]
EYE = (352, 560, 17)       # x, y, radius
STRINGS = 4                # the throat's grooves


def layer (fn):
    im = Image.new ("RGBA", (W, W), (0, 0, 0, 0))
    fn (ImageDraw.Draw (im))
    return im


def put (img, im, glow=0.0, blur=12):
    if glow > 0:
        g = im.filter (ImageFilter.GaussianBlur (blur * K))
        g.putalpha (g.getchannel ("A").point (lambda a: int (a * glow)))
        img.alpha_composite (g)
    img.alpha_composite (im)


def scaled (pts):
    return [(x * K, y * K) for x, y in pts]


def stroke (d, pts, width, col):
    """A smooth round-capped line (design units)."""
    q = [pts[0]]
    for a, b in zip (pts, pts[1:]):
        m = max (1, int (np.hypot (b[0] - a[0], b[1] - a[1])))
        q += [(a[0] + (b[0] - a[0]) * i / m, a[1] + (b[1] - a[1]) * i / m) for i in range (1, m + 1)]
    r = width / 2
    for x, y in q:
        d.ellipse ([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=col)


def curve (pts, n=40):
    """A smooth curve through the points (Catmull-Rom)."""
    p = [np.array (q, float) for q in [pts[0]] + list (pts) + [pts[-1]]]
    out = []
    for a, b, c, e in zip (p, p[1:], p[2:], p[3:]):
        for t in np.linspace (0, 1, n, endpoint=False):
            out.append (tuple (0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - e) * t ** 2
                                      + (3 * b - a - 3 * c + e) * t ** 3)))
    return out + [tuple (pts[-1])]


def wave ():
    t = np.linspace (0, 1, 500)
    return list (zip (WAVE_X0 + (WAVE_X1 - WAVE_X0) * t, WAVE_Y - WAVE_AMP * np.sin (2 * np.pi * WAVE_PERIODS * t)))


def grooves (d):
    for i in range (STRINGS):
        stroke (d, curve ([(170, 618 + 30 * i), (300, 655 + 27 * i), (430, 668 + 25 * i), (560 - 12 * i, 650 + 24 * i)]),
                13, NAVY)


def draw (size=1024):
    img = Image.new ("RGBA", (W, W), (0, 0, 0, 0))
    d = ImageDraw.Draw (img)
    x0, x1 = 92 * K, 931 * K
    d.rounded_rectangle ([x0, x0, x1, x1], radius=190 * K, fill=RIM)
    d.rounded_rectangle ([x0 + 9 * K, x0 + 9 * K, x1 - 9 * K, x1 - 9 * K], radius=181 * K, fill=NAVY)

    put (img, layer (lambda dd: stroke (dd, wave (), 24, GOLD)), glow=0.5)

    outline = curve (BACK) + [p for part in TAIL for p in curve (part)] + curve (BELLY)
    body = layer (lambda dd: dd.polygon (scaled (outline), fill=CYAN))
    put (img, body, glow=0.4)
    lines = layer (grooves)                                                    # kept inside the body
    lines.putalpha (ImageChops.multiply (lines.getchannel ("A"), body.getchannel ("A")))
    img.alpha_composite (lines)
    x, y, r = EYE
    img.alpha_composite (layer (lambda dd: dd.ellipse ([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=NAVY)))

    flipper = [p for part in FLIPPER for p in curve (part)]
    img.alpha_composite (layer (lambda dd: stroke (dd, flipper, 26, NAVY)))    # a navy edge round the flipper
    put (img, layer (lambda dd: dd.polygon (scaled (flipper), fill=CYAN)))
    return img.resize ((size, size), Image.LANCZOS)


if __name__ == "__main__":
    here = os.path.dirname (os.path.dirname (os.path.abspath (__file__)))
    out = sys.argv[1] if len (sys.argv) > 1 else os.path.join (here, "docs", "icon", "deep-icon.png")
    size = int (sys.argv[2]) if len (sys.argv) > 2 else 1024
    os.makedirs (os.path.dirname (os.path.abspath (out)), exist_ok=True)
    big = draw (1024)
    big.resize ((size, size), Image.LANCZOS).save (out)
    print ("Wrote", out)
    if len (sys.argv) <= 1:
        small = os.path.join (os.path.dirname (out), "deep-icon-128.png")
        big.resize ((128, 128), Image.LANCZOS).save (small)
        print ("Wrote", small)
