#!/usr/bin/env python3
"""Draws DeepFuzz's icon (docs/icon/deepfuzz-icon.png, 1024 px, and deepfuzz-icon-128.png) in the NY family style of Chop / Deep /
Eeq / Jung / Mug / Ox / Wuv / Wuvi: their navy rounded square with a lighter rim, cyan and gold, a soft glow. DeepFuzz's own:
an anglerfish, a deep-sea neighbour of Deep's whale, with its own gold light; its teeth are a fuzz wave. Chosen by the owner from
four options (A, "Angler"), 2026-12-19.

Usage: ~/.venvs/audio/bin/python Tools/make_icon.py [out.png] [size]   (default docs/icon/deepfuzz-icon.png, 1024)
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

# the stalk over its head and the light at its end (x, y, radius)
STALK = [(560, 372), (520, 270), (430, 225), (330, 262), (292, 330)]
LIGHT = (286, 352, 44)
# the fish's outline, clockwise from the mouth; each list is one smooth curve, with a corner where two meet
BODY = [[(238, 520), (330, 420), (470, 365), (610, 380), (720, 450), (770, 505)], [(770, 505), (830, 430), (868, 400)],
        [(868, 400), (850, 520), (868, 655)], [(868, 655), (815, 630), (765, 570)],
        [(765, 570), (700, 690), (560, 770), (410, 770), (290, 705), (222, 600)]]
# the mouth: the upper teeth from left to right, then the lower ones back
MOUTH = [(200, 520), (262, 600), (318, 528), (374, 616), (430, 540), (486, 622), (540, 556),
         (506, 650), (452, 590), (398, 680), (342, 610), (288, 680), (236, 610), (190, 640)]
EYE, GLINT = (500, 462, 30), (492, 454, 9)
FIN = [[(610, 600), (690, 590), (735, 625)], [(735, 625), (690, 655), (625, 655), (610, 600)]]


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


def joined (parts):
    return [p for part in parts for p in curve (part)]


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

    put (img, layer (lambda dd: stroke (dd, curve (STALK), 18, CYAN)), glow=0.3)
    put (img, disc (*LIGHT, GOLD), glow=1.0, blur=34)
    body = polygon (joined (BODY), CYAN)
    put (img, body, glow=0.4)
    mouth = polygon (MOUTH, NAVY)                                              # kept inside the body
    mouth.putalpha (ImageChops.multiply (mouth.getchannel ("A"), body.getchannel ("A")))
    img.alpha_composite (mouth)
    img.alpha_composite (disc (*EYE, NAVY))
    img.alpha_composite (disc (*GLINT, CYAN))
    fin = joined (FIN)
    img.alpha_composite (layer (lambda dd: stroke (dd, fin + fin[:1], 16, NAVY)))
    return img.resize ((size, size), Image.LANCZOS)


if __name__ == "__main__":
    here = os.path.dirname (os.path.dirname (os.path.abspath (__file__)))
    out = sys.argv[1] if len (sys.argv) > 1 else os.path.join (here, "docs", "icon", "deepfuzz-icon.png")
    size = int (sys.argv[2]) if len (sys.argv) > 2 else 1024
    os.makedirs (os.path.dirname (os.path.abspath (out)), exist_ok=True)
    big = draw (1024)
    big.resize ((size, size), Image.LANCZOS).save (out)
    print ("Wrote", out)
    if len (sys.argv) <= 1:
        small = os.path.join (os.path.dirname (out), "deepfuzz-icon-128.png")
        big.resize ((128, 128), Image.LANCZOS).save (small)
        print ("Wrote", small)
