#!/usr/bin/env python3
"""Draws Jung's icon (marketing thumbnail), in the style of Chop's and Wuv's app icons.

Usage: make_icon.py <out.png> [size] [layout]   (size default 1024; layout default "ring")
Needs Pillow and numpy (the owner's ~/.venvs/audio has both).

Chop's frame and colours (a dark navy rounded square with a lighter navy rim, cyan and gold) and Wuv's soft glow,
without their left / right split. The cyan shape is always a drum break (sharp hits with fast decays: kick, hats,
snare, ghosts, mirrored about the centre line like Chop's waveform). Layouts (gold = Jung's patterns and bass):
  ring    12 gold pads around a ring like a clock (pattern keys go by pitch class, C at the top)
  steps   a row of 8 gold steps under the break, lit where the hits land
  pads    a row of pads above and below the break (Jung's 12 pattern pads, 6 + 6)
  beats   gold beat lines behind the break, the bar's downbeats strong
  bass    a gold bass line weaving through the drum hits (Jung's two parts)
"""
import sys, math
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

NAVY = (20, 28, 51)
RIM = (47, 60, 99)
CYAN = (116, 221, 255)
GOLD = (232, 191, 90)

# kick, hat, snare, hat, ghost, kick, snare: (position 0..1, height, decay)
HITS = [(0.04, 1.00, 0.070), (0.19, 0.40, 0.032), (0.31, 0.86, 0.062), (0.46, 0.38, 0.032),
        (0.57, 0.52, 0.038), (0.68, 0.94, 0.070), (0.86, 0.74, 0.058)]


def glowing (W, k, shape_fn, colour, blur=16, strength=0.6):
    layer = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    shape_fn (ImageDraw.Draw (layer), colour)
    glow = layer.filter (ImageFilter.GaussianBlur (blur * k))
    glow.putalpha (glow.getchannel ("A").point (lambda a: int (a * strength)))
    return glow, layer


def break_shape (k, left, right, cy, amp, hits=HITS, n=3000):
    xs = np.linspace (0, 1, n)
    env = np.zeros_like (xs)
    for p, h, dec in hits:
        t = xs - p
        attack = np.clip (1 + t / 0.012, 0, 1) * (t < 0)
        decay = np.exp (-np.clip (t, 0, None) / dec) * (t >= 0)
        env = np.maximum (env, h * (attack + decay))
    env = env * np.clip (xs / 0.03, 0, 1) * np.clip ((1 - xs) / 0.05, 0, 1)
    env = np.maximum (env, 0.016)
    top = [(left + x * (right - left), cy - e * amp) for x, e in zip (xs, env)]
    bot = [(left + x * (right - left), cy + e * amp) for x, e in zip (xs[::-1], env[::-1])]
    return top + bot


def pad (d, box, k, on, radius=22, width=9):
    if on:
        d.rounded_rectangle (box, radius=radius * k, fill=GOLD)
    else:
        h = width * k / 2
        d.rounded_rectangle ([box[0] + h, box[1] + h, box[2] - h, box[3] - h], radius=radius * k,
                             outline=GOLD, width=int (width * k))


def draw (size=1024, layout="ring"):
    S = 4                      # supersampling
    W = size * S
    k = W / 1024.0             # design units are 1024
    img = Image.new ("RGBA", (W, W), (0, 0, 0, 0))
    d = ImageDraw.Draw (img)

    # The square (Chop: 92..931, rim ~9)
    x0, x1 = 92 * k, 931 * k
    d.rounded_rectangle ([x0, x0, x1, x1], radius=190 * k, fill=RIM)
    d.rounded_rectangle ([x0 + 9 * k, x0 + 9 * k, x1 - 9 * k, x1 - 9 * k], radius=181 * k, fill=NAVY)
    cy = 512 * k
    behind, front = [], []          # gold drawn behind the break / in front of it

    if layout == "ring":
        left, right, amp = 300 * k, 724 * k, 190 * k
        ring, pr = 318 * k, 40 * k
        for i in range (12):
            a = math.radians (-90 + 30 * i)
            x, y = 512 * k + ring * math.cos (a), cy + ring * math.sin (a)
            box = [x - pr, y - pr, x + pr, y + pr]
            if i in {0, 5, 9}:
                d.ellipse (box, fill=GOLD)
            else:
                h = 4.5 * k
                d.ellipse ([box[0] + h, box[1] + h, box[2] - h, box[3] - h], outline=GOLD, width=int (9 * k))

    elif layout == "steps":
        left, right, amp = 176 * k, 848 * k, 220 * k
        cy = 462 * k
        n, y0, y1 = 8, 736 * k, 816 * k
        gap = 18 * k
        w = (right - left - gap * (n - 1)) / n
        onsets = [round (p * n) for p, _, _ in HITS]
        for i in range (n):
            bx = left + i * (w + gap)
            pad (d, [bx, y0, bx + w, y1], k, i in onsets, radius=16, width=8)

    elif layout == "pads":
        left, right, amp = 176 * k, 848 * k, 150 * k
        cols, gap = 6, 16 * k
        w = (right - left - gap * (cols - 1)) / cols
        lit_top, lit_bottom = {0, 3}, {2, 5}
        for row, (y0, y1, lit) in enumerate ([(196 * k, 300 * k, lit_top), (724 * k, 828 * k, lit_bottom)]):
            for c in range (cols):
                bx = left + c * (w + gap)
                pad (d, [bx, y0, bx + w, y1], k, c in lit, radius=20, width=8)

    elif layout == "beats":
        left, right, amp = 176 * k, 848 * k, 250 * k
        # two bars of four beats: a line on every beat, the downbeats full height and bright
        for i in range (9):
            x = left + (right - left) * i / 8
            strong = i % 4 == 0
            hgt = (300 if strong else 210) * k
            col = GOLD if strong else tuple (int (c * 0.55 + n * 0.45) for c, n in zip (GOLD, NAVY))
            d.rounded_rectangle ([x - 6 * k, cy - hgt, x + 6 * k, cy + hgt], radius=6 * k, fill=col)

    elif layout == "bass":
        left, right, amp = 176 * k, 848 * k, 250 * k
        # a bass line: a slow wave, one note per beat with slides between, drawn over the break
        xs = np.linspace (0, 1, 2400)
        notes = [0.0, 0.0, 0.55, 0.3, -0.45, -0.45, 0.2, 0.75, 0.0]          # one per 8th of the width
        seg = xs * 8
        i = np.clip (seg.astype (int), 0, 7)
        f = seg - i
        smooth = f * f * (3 - 2 * f)
        line = np.array (notes)[i] * (1 - smooth) + np.array (notes)[i + 1] * smooth
        pts = [(left + x * (right - left), cy - v * 210 * k) for x, v in zip (xs, line)]
        front.append (pts)

    shape = break_shape (k, left, right, cy, amp)

    if front:
        # a navy channel under the bass line so it reads over the cyan
        pts = front[0]
        under = Image.new ("RGBA", (W, W), (0, 0, 0, 0))
        ud = ImageDraw.Draw (under)
        # a thick line as overlapping round dots (Pillow's wide lines break up on dense points)
        for x, y in pts:
            r = 24 * k
            ud.ellipse ([x - r, y - r, x + r, y + r], fill=NAVY)

    glow, wave = glowing (W, k, lambda dd, col: dd.polygon (shape, fill=col), CYAN)
    img.alpha_composite (glow)
    img.alpha_composite (wave)

    if front:
        img.alpha_composite (under)
        def line (dd, col):
            for x, y in pts:
                r = 11 * k
                dd.ellipse ([x - r, y - r, x + r, y + r], fill=col)
        g, l = glowing (W, k, line, GOLD, blur=12, strength=0.45)
        img.alpha_composite (g)
        img.alpha_composite (l)

    return img.resize ((size, size), Image.LANCZOS)


if __name__ == "__main__":
    out = sys.argv[1]
    size = int (sys.argv[2]) if len (sys.argv) > 2 else 1024
    layout = sys.argv[3] if len (sys.argv) > 3 else "ring"
    draw (size, layout).save (out)
    print ("Wrote", out)
