#!/usr/bin/env python3
"""Draws Eeq's icon (docs/icon/eeq-icon.png, 1024 px, and eeq-icon-128.png) in the NY family style of Chop / Jung /
Mug / Ox / Wuv / Wuvi: their navy rounded square with a lighter rim, cyan and gold, a soft glow. Eeq's own: a cyan
spectrum with three ringing peaks, each under a narrow gold cut (what Eeq's sweeping finds and cuts); the middle cut
goes deeper and its peak is pushed down with it. Chosen by the owner from four options (C, "Notches", the middle notch
deeper), 2026-12-17.

Usage: ~/.venvs/audio/bin/python Tools/make_icon.py [out.png] [size]   (default docs/icon/eeq-icon.png, 1024)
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

X0, X1 = 190, 834          # the spectrum's width
BASE, HEIGHT = 780, 330    # its floor and scale
LINE_Y = 250               # the gold EQ line at rest
# the peaks: (position 0..1, height 0..1, notch depth in design units); the middle one cut deeper
PEAKS = [(0.22, 0.95, 150), (0.50, 0.78, 225), (0.78, 0.95, 150)]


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


def stroke (d, pts, width, col):
    """A smooth round-capped line (design units)."""
    q = [pts[0]]
    for a, b in zip (pts, pts[1:]):
        m = max (1, int (np.hypot (b[0] - a[0], b[1] - a[1])))
        q += [(a[0] + (b[0] - a[0]) * i / m, a[1] + (b[1] - a[1]) * i / m) for i in range (1, m + 1)]
    r = width / 2
    for x, y in q:
        d.ellipse ([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=col)


def spectrum ():
    xs = np.linspace (X0, X1, 900)
    t = (xs - X0) / (X1 - X0)
    body = 0.28 + 0.12 * np.sin (t * 9.0) + 0.08 * np.sin (t * 23.0 + 1)
    body *= np.clip (np.minimum (t, 1 - t) / 0.08, 0, 1) ** 0.7
    env = body.copy ()
    for p, h, _ in PEAKS:
        env = np.maximum (env, h * np.exp (-((t - p) / 0.026) ** 2) + body * 0.6)
    return [(X0, BASE)] + [(x, BASE - e * HEIGHT) for x, e in zip (xs, env)] + [(X1, BASE)]


def eq_line ():
    xs = np.linspace (X0 - 20, X1 + 20, 900)
    t = (xs - X0) / (X1 - X0)
    dd = np.zeros_like (t)
    for p, _, depth in PEAKS:
        dd = np.maximum (dd, depth * np.exp (-((t - p) / 0.04) ** 2))
    return [(x, LINE_Y + v) for x, v in zip (xs, dd)]


def draw (size=1024):
    img = Image.new ("RGBA", (W, W), (0, 0, 0, 0))
    d = ImageDraw.Draw (img)
    x0, x1 = 92 * K, 931 * K
    d.rounded_rectangle ([x0, x0, x1, x1], radius=190 * K, fill=RIM)
    d.rounded_rectangle ([x0 + 9 * K, x0 + 9 * K, x1 - 9 * K, x1 - 9 * K], radius=181 * K, fill=NAVY)
    poly = spectrum ()
    put (img, layer (lambda dd: dd.polygon ([(x * K, y * K) for x, y in poly], fill=CYAN)), glow=0.45)
    line = eq_line ()
    img.alpha_composite (layer (lambda dd: stroke (dd, line, 44, NAVY)))      # a navy channel under the line
    put (img, layer (lambda dd: stroke (dd, line, 22, GOLD)), glow=0.5)
    return img.resize ((size, size), Image.LANCZOS)


if __name__ == "__main__":
    here = os.path.dirname (os.path.dirname (os.path.abspath (__file__)))
    out = sys.argv[1] if len (sys.argv) > 1 else os.path.join (here, "docs", "icon", "eeq-icon.png")
    size = int (sys.argv[2]) if len (sys.argv) > 2 else 1024
    os.makedirs (os.path.dirname (out), exist_ok=True)
    big = draw (1024)
    big.resize ((size, size), Image.LANCZOS).save (out)
    print ("Wrote", out)
    if len (sys.argv) <= 1:
        small = os.path.join (os.path.dirname (out), "eeq-icon-128.png")
        big.resize ((128, 128), Image.LANCZOS).save (small)
        print ("Wrote", small)
