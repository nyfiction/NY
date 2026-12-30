# The three layouts of Jung's window for WornMetal's face mode: panels.py <folder with JungShot's mattes>.
# Writes <layout>.json and the merged mattes there. The numbers are the window's design units (JungWindow.cpp, Panels.cpp,
# Sequencer.cpp); the pictures are made at the size shown (x 0.875), 2 pixels a point.
import json, os, sys
import numpy as np
from PIL import Image

work, K = sys.argv[1], 0.875
strips = [[24 + v * 137, 62, 129, 196] for v in range(8)] + [[1127, 62, 129, 196]]
sequencer = [[24, 484, 308, 121], [340, 484, 216, 121], [564, 484, 372, 121], [944, 484, 312, 121]]
def row(widths):
    x, out = 24, []
    for w in widths:
        out.append([x, 286, w, 190]); x += w + 8
    return out + [[x, 286, 1256 - x, 190]]
layouts = {
    "drums": strips + row([380, 146, 204]) + sequencer,
    "bass": strips + row([200, 146, 192, 146, 84, 200]) + sequencer,
    "groove": strips + [[24, 264, 1232, 424]],
    "jungbass": [[x, y - 200, w, h] for x, y, w, h in row([200, 146, 192, 146, 84, 200]) + sequencer],   # JungBass (1.11.0): 200 lower rows up
}
heights = {"jungbass": 462}   # points; the others 637
load = lambda n: np.asarray(Image.open(os.path.join(work, n)).convert("RGB")).astype(np.float32) / 255
cover = {}   # how much of each pixel a control or a letter covers, over every state of that layout
for n in layouts:
    cover[n] = np.max([np.clip(1 - (load(f"{n}{i}-white.png") - load(f"{n}{i}-black.png")).mean(2), 0, 1) for i in (1, 2)], 0)
# The top bar and the voice strips are the same in all three: the same calm places, so the same wear.
top = int(260 * K * 2)
common = np.max([c[:top] for n, c in cover.items() if n not in heights], 0)
for n, plates in layouts.items():
    c = cover[n]
    if n not in heights: c[:top] = common
    white = (np.repeat((1 - c)[..., None], 3, 2) * 255 + .5).astype(np.uint8)
    Image.fromarray(white).save(os.path.join(work, f"{n}-merged-white.png"))
    Image.fromarray(np.zeros_like(white)).save(os.path.join(work, f"{n}-merged-black.png"))
    json.dump({"name": n, "size": [1120, heights.get(n, 637)], "seed": 21, "side": 16, "header": 50, "title": 0, "radius": 7,
               "plates": [[v * K for v in p] for p in plates],
               "mattes": [f"{n}-merged-black.png", f"{n}-merged-white.png"],
               "inks": {"cream": "ece5d3", "amber": "f2a33a", "teal": "45c6cf", "dim": "9d968a"}},
              open(os.path.join(work, f"{n}.json"), "w"), indent=1)
