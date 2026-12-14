#!/usr/bin/env python3
"""Draws Ox's icon (docs/icon/ox-icon.png, 1024 px, and ox-icon-128.png) in the NY family style of Chop / Jung /
Mug / Wuv: their navy rounded square with a lighter rim, cyan and gold, a soft glow. Ox's own: an ox head. The gold
horns are also an EQ curve's two shelves; the face is a cyan waveform standing upright (mirrored about the middle),
wide at the brow and narrow at the muzzle. Chosen by the owner from four options (B, "Horns"), 2026-12-14.

Usage: ~/.venvs/audio/bin/python Tools/make_icon.py [out.png] [size]   (default docs/icon/ox-icon.png, 1024)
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


def spline (pts, n=60):
    """Catmull-Rom through pts."""
    p = [pts[0]] + list (pts) + [pts[-1]]
    out = []
    for i in range (1, len (p) - 2):
        p0, p1, p2, p3 = map (np.array, (p[i - 1], p[i], p[i + 1], p[i + 2]))
        for t in np.linspace (0, 1, n, endpoint=False):
            t2, t3 = t * t, t * t * t
            out.append (tuple (0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2
                                      + (-p0 + 3 * p1 - 3 * p2 + p3) * t3)))
    out.append (tuple (pts[-1]))
    return out


def taper (d, pts, w0, w1, col):
    """A smooth line whose width goes from w0 to w1 along it (round ends), design units."""
    q = [pts[0]]
    for a, b in zip (pts, pts[1:]):
        m = max (1, int (np.hypot (b[0] - a[0], b[1] - a[1])))
        q += [(a[0] + (b[0] - a[0]) * i / m, a[1] + (b[1] - a[1]) * i / m) for i in range (1, m + 1)]
    n = len (q) - 1 or 1
    for i, (x, y) in enumerate (q):
        r = (w0 + (w1 - w0) * i / n) / 2
        d.ellipse ([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=col)


def draw (size=1024):
    img = Image.new ("RGBA", (W, W), (0, 0, 0, 0))
    d = ImageDraw.Draw (img)
    x0, x1 = 92 * K, 931 * K
    d.rounded_rectangle ([x0, x0, x1, x1], radius=190 * K, fill=RIM)
    d.rounded_rectangle ([x0 + 9 * K, x0 + 9 * K, x1 - 9 * K, x1 - 9 * K], radius=181 * K, fill=NAVY)

    # the face: an upright waveform, a rounded brow, widest under the horns, narrowing to a rounded muzzle
    top, bot = 372, 808
    ys = np.linspace (top, bot, 2400)
    t = (ys - top) / (bot - top)
    brow = np.sqrt (np.clip (t / 0.06, 0, 1))                       # rounds the top
    muzzle = np.sqrt (np.clip ((1 - t) / 0.05, 0, 1))               # rounds the bottom
    shape = 58 + 128 * (1 - t) ** 1.35 + 22 * np.exp (-((t - 0.12) / 0.1) ** 2)
    rough = 0.5 + 0.5 * np.abs (np.sin (ys / 4.6)) ** 0.8 * (0.55 + 0.45 * np.abs (np.sin (ys / 23.0)))
    half = shape * rough * brow * muzzle
    left = [(512 - h, y) for y, h in zip (ys, half)]
    right = [(512 + h, y) for y, h in zip (ys[::-1], half[::-1])]
    put (img, layer (lambda dd: dd.polygon ([(x * K, y * K) for x, y in left + right], fill=CYAN)), glow=0.45)

    # the horns: thick at the head, tapering out and up; a navy channel keeps them apart from the face
    for sign in (-1, 1):
        pts = spline ([(512 + sign * 105, 420), (512 + sign * 200, 402), (512 + sign * 290, 352),
                       (512 + sign * 312, 282), (512 + sign * 286, 214)])
        img.alpha_composite (layer (lambda dd: taper (dd, pts, 96, 40, NAVY)))
        put (img, layer (lambda dd: taper (dd, pts, 72, 20, GOLD)), glow=0.5)

    return img.resize ((size, size), Image.LANCZOS)


if __name__ == "__main__":
    here = os.path.dirname (os.path.dirname (os.path.abspath (__file__)))
    out = sys.argv[1] if len (sys.argv) > 1 else os.path.join (here, "docs", "icon", "ox-icon.png")
    size = int (sys.argv[2]) if len (sys.argv) > 2 else 1024
    os.makedirs (os.path.dirname (out), exist_ok=True)
    big = draw (size)
    big.save (out)
    print ("Wrote", out)
    if len (sys.argv) <= 1:
        small = os.path.join (os.path.dirname (out), "ox-icon-128.png")
        draw (1024).resize ((128, 128), Image.LANCZOS).save (small)
        print ("Wrote", small)
