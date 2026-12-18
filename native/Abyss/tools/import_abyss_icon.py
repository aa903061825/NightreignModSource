"""Turn the 漫步深渊 emblem artwork (RGBA, transparent backdrop) into the UI sprites.

usage: import_abyss_icon.py [src]   (default assets/src/abyss_icon_art.webp)
Crops to the artwork, squares it with a small margin and writes three sizes because the overlay samples
without mipmaps (resampled premultiplied, so edges don't pick up dark fringes):
  assets/abyss_icon.png (1024), abyss_icon_m.png (320), abyss_icon_s.png (128)   - straight alpha.
"""
import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets")
SRC = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "src", "abyss_icon_art.webp")

px = np.asarray(Image.open(SRC).convert("RGBA"), np.float32) / 255
rgb, alpha = px[..., :3], px[..., 3]

ys, xs = np.nonzero(alpha > 0.02)
cx, cy = (xs.min() + xs.max()) / 2, (ys.min() + ys.max()) / 2
half = max(xs.max() - xs.min(), ys.max() - ys.min()) / 2 * 1.02
box = tuple(int(round(v)) for v in (cx - half, cy - half, cx + half, cy + half))


def resize(size):
    out = []
    for ch in range(4):
        plane = (rgb[..., ch] * alpha) if ch < 3 else alpha
        p = Image.fromarray(plane.astype(np.float32), "F").crop(box).resize((size, size), Image.LANCZOS)
        out.append(np.asarray(p))
    pr = np.clip(np.stack(out, -1), 0, 1)
    a = pr[..., 3:4]
    col = np.where(a > 1e-4, pr[..., :3] / np.maximum(a, 1e-4), 0)
    return Image.fromarray((np.clip(np.concatenate([col, a], -1), 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA")


for name, size in (("abyss_icon.png", 1024), ("abyss_icon_m.png", 320), ("abyss_icon_s.png", 128)):
    p = os.path.join(ROOT, name)
    resize(size).save(p)
    print(p, size)
