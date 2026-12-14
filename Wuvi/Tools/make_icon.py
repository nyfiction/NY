#!/usr/bin/env python3
"""Draws Wuvi's app icon (Resources/AppIcon.png) in the NY family style of Chop / Jung / Mug Synth / Wuv: their navy
rounded square with a lighter rim, cyan and gold, a soft glow; Wuv's pink. Wuvi's own: a cyan 16:9 shot with the red
record dot, and under it two sound tracks (gold, pink): picture and sound, one track per source. Chosen by the owner
from four options (A, "Picture and tracks"), 2026-12-14; it replaced the first version (two frames and a dot).

Usage: ~/.venvs/audio/bin/python Tools/make_icon.py [out.png] [size]   (default Resources/AppIcon.png, 1024)
Needs Pillow and numpy. Then rebuild (Tools/build.sh): CMake makes AppIcon.icns from the PNG."""
import os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

NAVY = (20, 28, 51)
RIM = (47, 60, 99)
CYAN = (116, 221, 255)
GOLD = (232, 191, 90)
PINK = (236, 116, 226)
RED = (255, 92, 92)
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


def box (x0, y0, x1, y1):
    return [x0 * K, y0 * K, x1 * K, y1 * K]


# a track's bursts: (position 0..1, height 0..1, width in design units)
HITS_GOLD = [(0.06, 0.95, 40), (0.24, 0.80, 30), (0.43, 0.70, 26), (0.58, 0.90, 36), (0.80, 0.75, 30)]
HITS_PINK = [(0.12, 0.55, 22), (0.30, 0.85, 38), (0.52, 0.60, 26), (0.70, 0.95, 44), (0.90, 0.70, 30)]


def track (img, x0, x1, cy, amp, col, hits, wiggle):
    xs = np.linspace (x0, x1, 3000)
    env = np.zeros_like (xs) + 0.07
    for pos, h, dec in hits:
        p = x0 + pos * (x1 - x0)
        # a burst: a quick swell, a longer fade (no hard edge: hard edges read as arrows when small)
        u = (xs - p) / np.where (xs < p, dec * 0.45, dec)
        env = np.maximum (env, h * np.exp (-u * u))
    a = amp * env * (0.7 + 0.3 * np.abs (np.sin (xs / 3.3 + wiggle)))
    a = np.maximum (a, 3.5)
    # round the ends
    a *= np.sqrt (np.clip (np.minimum (xs - x0, x1 - xs) / 6, 0, 1))
    top = [(x * K, (cy - v) * K) for x, v in zip (xs, a)]
    bot = [(x * K, (cy + v) * K) for x, v in zip (xs[::-1], a[::-1])]
    put (img, layer (lambda d: d.polygon (top + bot, fill=col)), glow=0.4)


def draw (size=1024):
    img = Image.new ("RGBA", (W, W), (0, 0, 0, 0))
    d = ImageDraw.Draw (img)
    x0, x1 = 92 * K, 931 * K
    d.rounded_rectangle ([x0, x0, x1, x1], radius=190 * K, fill=RIM)
    d.rounded_rectangle ([x0 + 9 * K, x0 + 9 * K, x1 - 9 * K, x1 - 9 * K], radius=181 * K, fill=NAVY)

    dy = -14   # centres the group (shot + tracks) in the square
    # the shot (16:9 outside)
    sx0, sy0, sx1, sy1 = 196, 218 + dy, 828, 574 + dy
    put (img, layer (lambda dd: dd.rounded_rectangle (box (sx0, sy0, sx1, sy1), radius=36 * K,
                                                      outline=CYAN, width=26 * K)), glow=0.45)
    # the record dot, with a soft red halo
    cx, cy, r = 512, (sy0 + sy1) / 2, 70
    halo = layer (lambda dd: dd.ellipse (box (cx - r * 1.5, cy - r * 1.5, cx + r * 1.5, cy + r * 1.5),
                                         fill=RED + (110,)))
    img.alpha_composite (halo.filter (ImageFilter.GaussianBlur (18 * K)))
    img.alpha_composite (layer (lambda dd: dd.ellipse (box (cx - r, cy - r, cx + r, cy + r), fill=RED)))
    # the sound tracks, one per source
    track (img, 200, 824, 672 + dy, 60, GOLD, HITS_GOLD, 0.0)
    track (img, 200, 824, 790 + dy, 60, PINK, HITS_PINK, 1.3)
    return img.resize ((size, size), Image.LANCZOS)


if __name__ == "__main__":
    here = os.path.dirname (os.path.dirname (os.path.abspath (__file__)))
    out = sys.argv[1] if len (sys.argv) > 1 else os.path.join (here, "Resources", "AppIcon.png")
    size = int (sys.argv[2]) if len (sys.argv) > 2 else 1024
    draw (size).save (out)
    print ("Wrote", out)
