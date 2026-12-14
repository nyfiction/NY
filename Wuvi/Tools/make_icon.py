#!/usr/bin/env python3
"""Draws Wuvi's app icon (Resources/AppIcon.png) in the NY family style (Chop / Jung / Mug Synth / Wuv): the navy
rounded square with a lighter rim, cyan and gold lines. Wuvi's own: two shot frames, one behind the other (cyan, gold),
and a red record dot. A first version (2026-12-13), to be replaced when the owner picks one.

Usage: ~/.venvs/audio/bin/python Tools/make_icon.py Resources/AppIcon.png [size]   (needs Pillow)"""
import sys
from PIL import Image, ImageDraw, ImageFilter

NAVY = (20, 28, 51)
RIM = (47, 60, 99)
CYAN = (116, 221, 255)
GOLD = (232, 191, 90)
RED = (255, 92, 92)


def draw(size=1024):
    s = 4  # supersampling
    S = size * s
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    m = int(S * 0.09)
    r = int(S * 0.2)
    d.rounded_rectangle([m, m, S - m, S - m], r, fill=RIM)
    rim = int(S * 0.012)
    d.rounded_rectangle([m + rim, m + rim, S - m - rim, S - m - rim], r - rim, fill=NAVY)

    def frame(x0, y0, x1, y1, colour, width):
        d.rounded_rectangle([x0, y0, x1, y1], int(S * 0.035), outline=colour, width=width)

    lw = int(S * 0.03)
    # the back shot (gold), the front shot (cyan), 16:9 each
    w = S * 0.5
    h = w * 9 / 16
    bx, by = S * 0.3, S * 0.28
    frame(bx, by, bx + w, by + h, GOLD, lw)
    fx, fy = S * 0.2, S * 0.42
    d.rounded_rectangle([fx, fy, fx + w, fy + h], int(S * 0.035), fill=NAVY)
    frame(fx, fy, fx + w, fy + h, CYAN, lw)
    # the record dot, inside the front shot
    cr = S * 0.065
    cx, cy = fx + w * 0.5, fy + h * 0.5
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse([cx - cr * 1.6, cy - cr * 1.6, cx + cr * 1.6, cy + cr * 1.6], fill=RED + (90,))
    glow = glow.filter(ImageFilter.GaussianBlur(S * 0.02))
    img = Image.alpha_composite(img, glow)
    d = ImageDraw.Draw(img)
    d.ellipse([cx - cr, cy - cr, cx + cr, cy + cr], fill=RED)
    return img.resize((size, size), Image.LANCZOS)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "AppIcon.png"
    size = int(sys.argv[2]) if len(sys.argv) > 2 else 1024
    draw(size).save(out)
    print("wrote", out)
