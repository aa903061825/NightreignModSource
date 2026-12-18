"""Decode an in-game F8 dump (abyss_dump_N.raw: u32 w,h,format,colorspace + R10G10B10A2 words).

usage: decode_dump.py in.raw out_prefix
Writes <out>_sdr.png (codes shown as-is, i.e. if the game were SDR) and <out>_pq.png (PQ decoded at
200-nit paper white) and prints code-value statistics so the two hypotheses can be compared.
"""
import struct
import sys

import numpy as np
from PIL import Image

src, out = sys.argv[1], sys.argv[2]
d = open(src, "rb").read()
w, h, fmt, cs = struct.unpack_from("<4I", d, 0)
words = np.frombuffer(d, dtype="<u4", offset=16, count=w * h).reshape(h, w)
rgb = np.stack([(words >> s) & 0x3FF for s in (0, 10, 20)], axis=-1).astype(np.float64) / 1023.0
print(f"{w}x{h} fmt={fmt} colorspace={cs}")
mx = rgb.max(axis=-1)
for q in (50, 90, 99, 99.9, 100):
    print(f"max-channel code p{q}: {np.percentile(mx, q):.3f}")
print("fraction of pixels with a channel at 1023:", float((rgb >= 1).any(axis=-1).mean()))

Image.fromarray((rgb * 255 + 0.5).astype(np.uint8)).resize((w // 2, h // 2)).save(out + "_sdr.png")
m1, m2, c1, c2, c3 = 0.1593017578125, 78.84375, 0.8359375, 18.8515625, 18.6875
p = rgb ** (1 / m2)
lin = (np.maximum(p - c1, 0) / (c2 - c3 * p)) ** (1 / m1) * 10000.0 / 200.0
to709 = np.array([[1.6605, -0.5876, -0.0728], [-0.1246, 1.1329, -0.0083], [-0.0182, -0.1006, 1.1187]])
lin = np.clip(lin @ to709.T, 0, 1)
srgb = np.where(lin <= 0.0031308, lin * 12.92, 1.055 * lin ** (1 / 2.4) - 0.055)
Image.fromarray((srgb * 255 + 0.5).astype(np.uint8)).resize((w // 2, h // 2)).save(out + "_pq.png")
