#!/usr/bin/env python3
"""Draws DeepMorph's icon (docs/icon/deepmorph-icon.png, 1024 px, and deepmorph-icon-128.png) in the NY family style of Chop / Deep /
DeepFuzz / Eeq / Jung / Mug / Ox / Wuv / Wuvi: their navy rounded square with a lighter rim, cyan and gold, a soft glow. DeepMorph's own:
an octopus, the sea's shape changer, a neighbour of Deep's whale and DeepFuzz's anglerfish; its arms are soft waves on one side and
square ones on the other. Chosen by the owner from four options (A, "Octopus"), 2026-12-23.

Usage: ~/.venvs/audio/bin/python Tools/make_icon.py [out.png] [size]   (default docs/icon/deepmorph-icon.png, 1024)
Needs Pillow and numpy."""
import os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

NAVY = (20, 28, 51)
RIM = (47, 60, 99)
CYAN = (116, 221, 255)
GOLD = (232, 191, 90)
K = 4            # drawn at 4 x, then scaled down
W = 1024 * K

# the head, one smooth closed curve
HEAD = [(400, 600), (395, 500), (330, 400), (345, 265), (450, 190), (574, 190), (679, 265), (694, 400), (629, 500), (624, 600),
        (512, 625), (400, 600)]
EYES, EYE_Y = (440, 584), 455
# the soft arms (smooth curves) and the square ones (straight lines), each from the head to its tip
SOFT = [[(445, 550), (400, 618), (320, 640), (240, 605), (205, 530), (232, 470), (285, 478)],
        [(490, 580), (478, 690), (420, 775), (325, 812), (235, 780), (212, 712), (258, 680)]]
SQUARE = [[(596, 520), (596, 635), (712, 635), (712, 520), (828, 520), (828, 600)],
          [(536, 560), (536, 805), (652, 805), (652, 735), (768, 735), (768, 805), (840, 805)]]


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


def stroke (d, pts, first, last, col):
    """A round-capped line whose width goes evenly from first to last (design units)."""
    lengths = [np.hypot (b[0] - a[0], b[1] - a[1]) for a, b in zip (pts, pts[1:])]
    total, done = sum (lengths), 0
    for (a, b), length in zip (zip (pts, pts[1:]), lengths):
        steps = max (1, int (length))
        for i in range (steps + 1):
            f = i / steps
            x, y = a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f
            r = (first + (last - first) * (done + length * f) / total) / 2
            d.ellipse ([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=col)
        done += length


def curve (pts, n=40):
    """A smooth curve through the points (Catmull-Rom)."""
    p = [np.array (q, float) for q in [pts[0]] + list (pts) + [pts[-1]]]
    out = []
    for a, b, c, e in zip (p, p[1:], p[2:], p[3:]):
        for t in np.linspace (0, 1, n, endpoint=False):
            out.append (tuple (0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - e) * t ** 2
                                      + (3 * b - a - 3 * c + e) * t ** 3)))
    return out + [tuple (pts[-1])]


def polygon (pts, col):
    return layer (lambda d: d.polygon (scaled (pts), fill=col))


def disc (x, y, r, col):
    return layer (lambda d: d.ellipse ([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=col))


def draw (size=1024):
    img = Image.new ("RGBA", (W, W), (0, 0, 0, 0))
    d = ImageDraw.Draw (img)
    x0, x1 = 92 * K, 931 * K
    d.rounded_rectangle ([x0, x0, x1, x1], radius=190 * K, fill=RIM)
    d.rounded_rectangle ([x0 + 9 * K, x0 + 9 * K, x1 - 9 * K, x1 - 9 * K], radius=181 * K, fill=NAVY)

    put (img, layer (lambda dd: [stroke (dd, arm, 46, 38, GOLD) for arm in SQUARE]), glow=0.35)
    body = layer (lambda dd: [stroke (dd, curve (arm), 62, 30, CYAN) for arm in SOFT])
    body.alpha_composite (polygon (curve (HEAD), CYAN))
    put (img, body, glow=0.35)
    for x in EYES:
        img.alpha_composite (disc (x, EYE_Y, 31, NAVY))
        img.alpha_composite (disc (x - 9, EYE_Y - 9, 9, CYAN))
    return img.resize ((size, size), Image.LANCZOS)


if __name__ == "__main__":
    here = os.path.dirname (os.path.dirname (os.path.abspath (__file__)))
    out = sys.argv[1] if len (sys.argv) > 1 else os.path.join (here, "docs", "icon", "deepmorph-icon.png")
    size = int (sys.argv[2]) if len (sys.argv) > 2 else 1024
    os.makedirs (os.path.dirname (os.path.abspath (out)), exist_ok=True)
    big = draw (1024)
    big.resize ((size, size), Image.LANCZOS).save (out)
    print ("Wrote", out)
    if len (sys.argv) <= 1:
        small = os.path.join (os.path.dirname (out), "deepmorph-icon-128.png")
        big.resize ((128, 128), Image.LANCZOS).save (small)
        print ("Wrote", small)
