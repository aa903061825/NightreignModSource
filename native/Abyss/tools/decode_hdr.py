"""Decode a hosttest --hdr capture (BMP header + raw R10G10B10A2 PQ/BT.2020 words) to an SDR PNG.

usage: decode_hdr.py in.bmp out.png [paper_white_nits=200]
UI pixels authored at `paper_white` nits should come back at their original sRGB values.
"""
import struct
import sys

import numpy as np
from PIL import Image

src, dst = sys.argv[1], sys.argv[2]
white = float(sys.argv[3]) if len(sys.argv) > 3 else 200.0
data = open(src, "rb").read()
w, h = struct.unpack_from("<ii", data, 18)
h = abs(h)
words = np.frombuffer(data, dtype="<u4", offset=54, count=w * h).reshape(h, w)
rgb = np.stack([(words >> s) & 0x3FF for s in (0, 10, 20)], axis=-1).astype(np.float64) / 1023.0

m1, m2, c1, c2, c3 = 0.1593017578125, 78.84375, 0.8359375, 18.8515625, 18.6875
p = rgb ** (1 / m2)
lin2020 = (np.maximum(p - c1, 0) / (c2 - c3 * p)) ** (1 / m1) * 10000.0 / white
to709 = np.array([[1.6605, -0.5876, -0.0728], [-0.1246, 1.1329, -0.0083], [-0.0182, -0.1006, 1.1187]])
lin = np.clip(lin2020 @ to709.T, 0, 1)
srgb = np.where(lin <= 0.0031308, lin * 12.92, 1.055 * lin ** (1 / 2.4) - 0.055)
Image.fromarray((srgb * 255 + 0.5).astype(np.uint8)).save(dst)
print(dst, w, h)
