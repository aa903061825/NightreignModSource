# 将自备的结算图像打包为 AWPK，输出 abyss_settle.pak 和预览图。
import struct
from pathlib import Path
import numpy as np
from PIL import Image

import sys
R = Path(sys.argv[1]).resolve()


def crop_square(a, rgba, pad=.06):
    ys, xs = np.nonzero(a > .04)
    y0, y1, x0, x1 = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
    s = int(max(y1 - y0, x1 - x0) * (1 + 2 * pad))
    cy, cx = (y0 + y1) // 2, (x0 + x1) // 2
    out = np.zeros((s, s, 4), np.float32)
    sy0, sx0 = cy - s // 2, cx - s // 2
    for y in range(s):
        yy = sy0 + y
        if 0 <= yy < rgba.shape[0]:
            xa, xb = max(0, sx0), min(rgba.shape[1], sx0 + s)
            out[y, xa - sx0:xb - sx0] = rgba[yy, xa:xb]
    return out


def to_img(rgba, size):
    im = Image.fromarray(np.clip(rgba * 255, 0, 255).astype(np.uint8), 'RGBA')
    return im.resize(size, Image.LANCZOS)


def emblem():
    rgb = np.asarray(Image.open(R / 'kudos-emblem.png').convert('RGB')).astype(np.float32) / 255
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    d = g - np.maximum(r, b)                                   # how green
    a = np.clip(1 - (d - .10) / (.30 - .10), 0, 1)
    g2 = np.minimum(g, np.maximum(r, b) + .02)                  # despill
    rgba = np.dstack([r, g2, b, a])
    sq = crop_square(a, rgba)
    gold = to_img(sq, (160, 160))
    lum = .3 * sq[..., 0] + .59 * sq[..., 1] + .11 * sq[..., 2]
    dim = np.dstack([lum * .80, lum * .76, lum * .95, sq[..., 3]])   # 银灰偏紫，和卡片的淡紫描边一路
    return gold, to_img(dim, (160, 160))


def glow(name, size=None, width=None):
    rgb = np.asarray(Image.open(R / name).convert('RGB')).astype(np.float32) / 255
    m = rgb.max(axis=2)
    a = np.clip((m - .025) / .975, 0, 1)
    col = np.where(m[..., None] > 1e-4, rgb / np.maximum(m[..., None], 1e-4), 0)
    h, w = a.shape                                             # fade the edges out (no square border)
    yy, xx = np.mgrid[0:h, 0:w]
    edge = np.minimum.reduce([xx, w - 1 - xx, yy, h - 1 - yy]).astype(np.float32) / (.06 * min(h, w))
    a = a * np.clip(edge, 0, 1)
    rgba = np.dstack([col, a])
    if width:                                                  # the trail: its rows only
        ys = np.nonzero(a.max(axis=1) > .03)[0]
        y0, y1 = max(0, ys.min() - 8), min(h, ys.max() + 9)
        rgba = rgba[y0:y1]
        return to_img(rgba, (width, max(16, int(width * (y1 - y0) / w))))
    return to_img(crop_square(a, rgba, .02), (size, size))


def spark(n=64):
    yy, xx = (np.mgrid[0:n, 0:n].astype(np.float32) - (n - 1) / 2) / (n / 2)
    r = np.hypot(xx, yy)
    core = np.exp(-(r / .16) ** 2)
    halo = np.exp(-(r / .45) ** 2) * .45
    rays = (np.exp(-(np.abs(xx) / .045) ** 2) * np.exp(-(np.abs(yy) / .95) ** 2) +
            np.exp(-(np.abs(yy) / .045) ** 2) * np.exp(-(np.abs(xx) / .95) ** 2)) * .9
    a = np.clip(core + halo + rays, 0, 1) * np.clip(1 - r, 0, 1) ** .5
    white = np.clip(core * 1.2, 0, 1)
    col = np.dstack([np.ones_like(a), .82 + .18 * white, .55 + .45 * white])
    return to_img(np.dstack([col, a]), (n, n))


def main():
    gold, dim = emblem()
    sprites = {'SET_KUDOS': gold, 'SET_KUDOS_DIM': dim, 'SET_FLARE': glow('fx-flare.png', 256),
               'SET_RING': glow('fx-ring.png', 512), 'SET_TRAIL': glow('fx-trail.png', width=512), 'SET_SPARK': spark()}
    blobs, ents, off = [], [], 12 + 60 * len(sprites)
    for k, im in sprites.items():
        data = im.convert('RGBA').tobytes()
        ents.append(struct.pack('<48sIII', k.encode(), im.width, im.height, off))
        blobs.append(data); off += len(data)
    with open(R / 'abyss_settle.pak', 'wb') as f:
        f.write(b'AWPK' + struct.pack('<II', 1, len(sprites)))
        for e in ents: f.write(e)
        for b in blobs: f.write(b)
    # a look on the page's dark
    W = sum(im.width for im in sprites.values()) + 20 * (len(sprites) + 1)
    sheet = Image.new('RGBA', (W, 552), (10, 8, 18, 255))
    x = 20
    for k, im in sprites.items():
        sheet.alpha_composite(im, (x, 20)); x += im.width + 20
    sheet.convert('RGB').save(R / 'sheet.png')
    for k, im in sprites.items(): print(k, im.size)
    print('pak', (R / 'abyss_settle.pak').stat().st_size)


main()
