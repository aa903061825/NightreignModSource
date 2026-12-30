"""Append the two shoulder button icons supplied by the caller."""
import argparse
from pathlib import Path
import struct
from PIL import Image

parser = argparse.ArgumentParser()
parser.add_argument("source", type=Path)
parser.add_argument("icons", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
d = args.source.read_bytes()
if d[:8] != b'AWPK\1\0\0\0':
    raise ValueError("Expected an AWPK v1 file")
n = struct.unpack_from('<I', d, 8)[0]
entries = [struct.unpack_from('<48sIII', d, 12 + i * 60) for i in range(n)]
names = {entry[0].rstrip(b'\0') for entry in entries}
table = bytearray()
images = []
offset = 12 + 60 * (n + 2)


def append(key, w, h, rgba):
    global offset
    if len(rgba) != w * h * 4:
        raise ValueError("Invalid RGBA data")
    table.extend(struct.pack('<48sIII', key, w, h, offset))
    images.append(rgba)
    offset += len(rgba)


for name, width, height, start in entries:
    append(name, width, height, d[start:start + width * height * 4])
for key, filename in [(b'KG_XboxSeries_R1', 'KG_XboxSeries_R1.png'), (b'KG_PS_R1', 'KG_PS5_R1.png')]:
    if key in names:
        raise ValueError(f"Duplicate icon {key!r}")
    with Image.open(args.icons / filename) as image:
        append(key, image.width, image.height, image.convert("RGBA").tobytes())
with args.output.open('xb') as target:
    target.write(struct.pack('<4sII', b'AWPK', 1, n + 2))
    target.write(table)
    for rgba in images:
        target.write(rgba)
