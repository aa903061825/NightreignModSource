"""Cut the 深渊等级 (depth level) icons out of the supplied artwork and give them transparency.

usage: import_rank_icons.py <grid.webp> <walker.webp>
  grid    3x3 sheet: levels Ⅰ..Ⅸ (each with its numeral label underneath, which is left out)
  walker  the 深渊漫步者 emblem (caption underneath left out); unlocked at the points cap
The art is glow on a near-black ground, so alpha comes from brightness above the ground and the colour
is un-mixed from it. The nine level icons share one scale, so the higher levels stay visibly larger.
Writes assets/rank/rank_<n>.png (256) + rank_<n>_s.png (96), walker.png (512) + walker_s.png (128),
and 330px copies (rank_<n>_330.png, walker_330.png) for the game's own menu atlas.
"""
import os
import sys

import numpy as np
from PIL import Image

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "rank")
ROWS = [(64, 312), (408, 692), (768, 1082)]          # icon rows (labels below are excluded)
COLS = [(60, 420), (446, 810), (830, 1200)]          # column cells (wide enough for the side spikes)
GLOW = 26                                            # px of halo kept around each icon's bright core


def matte(rgb, ground):
    lum = rgb.max(-1)
    alpha = np.clip((lum - ground - 0.010) / 0.13, 0, 1)
    col = np.where(alpha[..., None] > 1e-3, (rgb - ground * (1 - alpha[..., None])) / np.maximum(alpha[..., None], 1e-3), 0)
    return np.clip(col, 0, 1), alpha


def save(rgb, alpha, box, size, path):
    """Premultiplied resample of `box` (square, may extend past the image) to `size`."""
    h, w = alpha.shape
    x0, y0, x1, y1 = box
    planes = []
    for ch in range(4):
        plane = (rgb[..., ch] * alpha) if ch < 3 else alpha
        canvas = np.zeros((y1 - y0, x1 - x0), np.float32)
        sx0, sy0, sx1, sy1 = max(x0, 0), max(y0, 0), min(x1, w), min(y1, h)
        canvas[sy0 - y0:sy1 - y0, sx0 - x0:sx1 - x0] = plane[sy0:sy1, sx0:sx1]
        planes.append(np.asarray(Image.fromarray(canvas, "F").resize((size, size), Image.LANCZOS)))
    pr = np.clip(np.stack(planes, -1), 0, 1)
    a = pr[..., 3:4]
    col = np.where(a > 1e-4, pr[..., :3] / np.maximum(a, 1e-4), 0)
    Image.fromarray((np.clip(np.concatenate([col, a], -1), 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA").save(path)


def main():
    os.makedirs(OUT, exist_ok=True)
    grid = np.asarray(Image.open(sys.argv[1]).convert("RGB"), np.float32) / 255
    ground = float(np.median(grid[:40, :40].max(-1)))
    rgb, alpha = matte(grid, ground)
    boxes = []
    for r0, r1 in ROWS:
        for c0, c1 in COLS:
            ys, xs = np.nonzero(alpha[r0:r1, c0:c1] > 0.35)
            boxes.append((c0 + xs.min(), r0 + ys.min(), c0 + xs.max(), r0 + ys.max()))
    side = max(max(x1 - x0, y1 - y0) for x0, y0, x1, y1 in boxes) + 2 * GLOW
    for n, (x0, y0, x1, y1) in enumerate(boxes, 1):
        cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
        box = (cx - side // 2, cy - side // 2, cx - side // 2 + side, cy - side // 2 + side)
        (r0, r1), (c0, c1) = ROWS[(n - 1) // 3], COLS[(n - 1) % 3]
        own = np.zeros_like(alpha)  # only this icon's cell: no numeral label, no neighbour
        own[max(r0 - 8, 0):r1 + 6, c0:c1] = alpha[max(r0 - 8, 0):r1 + 6, c0:c1]
        save(rgb, own, box, 256, os.path.join(OUT, f"rank_{n}.png"))
        save(rgb, own, box, 96, os.path.join(OUT, f"rank_{n}_s.png"))
        save(rgb, own, box, 330, os.path.join(OUT, f"rank_{n}_330.png"))  # native depth-icon size (atlas)
    print(f"levels: 9 icons, common side {side}px")

    walker = np.asarray(Image.open(sys.argv[2]).convert("RGB"), np.float32) / 255
    ground = float(np.median(walker[:40, :40].max(-1)))
    rgb, alpha = matte(walker, ground)
    alpha[1050:] = 0  # the caption
    ys, xs = np.nonzero(alpha > 0.35)
    x0, y0, x1, y1 = xs.min(), ys.min(), xs.max(), ys.max()
    side = max(x1 - x0, y1 - y0) + 2 * GLOW
    cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
    box = (cx - side // 2, cy - side // 2, cx - side // 2 + side, cy - side // 2 + side)
    save(rgb, alpha, box, 512, os.path.join(OUT, "walker.png"))
    save(rgb, alpha, box, 128, os.path.join(OUT, "walker_s.png"))
    save(rgb, alpha, box, 330, os.path.join(OUT, "walker_330.png"))
    print(f"walker: side {side}px")


if __name__ == "__main__":
    main()
