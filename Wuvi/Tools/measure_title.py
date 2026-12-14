#!/usr/bin/env python3
"""Measures the drawn "NY | Wuvi RECORDER" title in a window snapshot (the NY title rule: NY and RECORDER centred
on Wuvi's ink height, the line as tall as Wuvi's ink, midway between NY's last ink column and Wuvi's first).
Usage: ~/.venvs/audio/bin/python Tools/measure_title.py <snapshot.png>  (a 2x snapshot; prints points)"""
import sys
from PIL import Image

img = Image.open(sys.argv[1]).convert("RGB")
W, H = 1000, 112   # the top bar's left part, in pixels (2x)
px = img.load()
def ink(x, y, thr=60):
    r, g, b = px[x, y]
    return max(r, g, b) - 20 > thr   # (lighter than the bar)
cols = [any(ink(x, y) for y in range(H)) for x in range(W)]
groups, start = [], None
for x, c in enumerate(cols + [False]):
    if c and start is None: start = x
    if not c and start is not None:
        groups.append((start, x - 1)); start = None
# join letters closer than 14 px (a word), keep the line on its own (it is 2 px wide)
words = []
for g in groups:
    if words and g[0] - words[-1][1] <= 14 and (words[-1][1] - words[-1][0]) > 3 and (g[1] - g[0]) > 3:
        words[-1] = (words[-1][0], g[1])
    else:
        words.append(g)
def rows(x0, x1):
    ys = [y for y in range(H) if any(ink(x, y) for x in range(x0, x1 + 1))]
    return ys[0], ys[-1]
names = ["NY", "line", "Wuvi", "RECORDER"]
info = {}
for name, (x0, x1) in zip(names, words):
    y0, y1 = rows(x0, x1)
    info[name] = (x0, x1, y0, y1)
    print(f"{name:9s} x {x0/2:6.1f}..{x1/2:6.1f}  y {y0/2:5.1f}..{y1/2:5.1f}  centre {(y0+y1)/4:5.2f}")
if len(info) == 4:
    c = lambda n: (info[n][2] + info[n][3]) / 4
    print(f"NY centre - Wuvi centre: {c('NY') - c('Wuvi'):+.2f} pt;  RECORDER: {c('RECORDER') - c('Wuvi'):+.2f} pt")
    print(f"line top - Wuvi top: {(info['line'][2] - info['Wuvi'][2])/2:+.1f} pt, line bottom - Wuvi bottom: {(info['line'][3] - info['Wuvi'][3])/2:+.1f} pt")
    gl = (info['line'][0] - info['NY'][1]) / 2; gr = (info['Wuvi'][0] - info['line'][1]) / 2
    print(f"gap NY->line {gl:.1f} pt, line->Wuvi {gr:.1f} pt (should match)")
    # Wuvi's u and v (its 2nd and 3rd letters): their ink centred on NY's (the owner, 2026-12-13)
    x0, x1 = info['Wuvi'][0], info['Wuvi'][1]
    letters = [g for g in groups if g[0] >= x0 and g[1] <= x1]
    if len(letters) >= 3:
        ys = [rows(*letters[1]), rows(*letters[2])]
        uv = (min(y[0] for y in ys) + max(y[1] for y in ys)) / 4
        print(f"u, v ink centre {uv:5.2f};  NY centre - u/v centre: {c('NY') - uv:+.2f} pt (should be 0)")
