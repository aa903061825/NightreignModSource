"""Pack a screenshot (e.g. a decoded in-game frame) as preview_bg.pak, sprite name PREVIEW_BG.

usage: make_bg_pak.py frame.png out.pak
abyss_preview.exe --bg out.pak draws it full-screen under the UI, for aligning the expedition-list entry.
"""
import struct
import sys

from PIL import Image

im = Image.open(sys.argv[1]).convert("RGBA").resize((1920, 1080), Image.LANCZOS)
data = im.tobytes()
with open(sys.argv[2], "wb") as f:
    f.write(b"AWPK" + struct.pack("<II", 1, 1))
    f.write(struct.pack("<48sIII", b"PREVIEW_BG", im.width, im.height, 12 + 60))
    f.write(data)
print(sys.argv[2], im.size)
