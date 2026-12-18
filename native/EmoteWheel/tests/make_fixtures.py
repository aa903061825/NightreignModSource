"""Create local, synthetic test inputs only. Never copy these into the runtime folder."""
from pathlib import Path
import json
import subprocess
import sys

from PIL import Image, ImageDraw

root = Path(sys.argv[1]).resolve()
stickers = root / "assets" / "stickers"
stickers.mkdir(parents=True, exist_ok=True)
for i in range(1, 23):
    frames = []
    for step in (0, 12, 24):
        frame = Image.new("RGB", (96, 96), (32, 46, 66))
        pen = ImageDraw.Draw(frame)
        pen.ellipse((12+step, 20, 58+step, 66), fill=(i*11, 210-i*5, 178))
        pen.text((8, 70), str(i), fill="white")
        frames.append(frame)
    if i in (8, 14, 18, 19, 20, 21):
        frames[0].save(stickers / f"{i:02}.jpg")
    else:
        frames[0].save(stickers / f"{i:02}.gif", save_all=True, append_images=frames[1:],
                       duration=[90, 130, 110], loop=0)

words = {"test": ["红灯", "云朵山", "blue"], "t2s": "雲云紅红燈灯"}
bulk = {"test": [f"试验项{i:05}" for i in range(10100)]}
for filename, data in (("blocked-words.json", words), ("blocked-words-lib.json", bulk)):
    (root / filename).write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
generator = Path(__file__).resolve().parents[1] / "Generate-Words.py"
subprocess.run([sys.executable, generator, root, "--out", root / "TestWords.h"], check=True)
# Independently specified expected results for the optional parity branch.
with (root / "parity.dat").open("wb") as stream:
    for i in range(10100):
        word = f"试验项{i:05}"
        for text, hit, mask in ((word, word, "*"*8), (word[:2]+" "+word[2:], word, "*"*9),
                                ("樣本雲朵山", "云朵山", "樣本***"), ("ＢＬＵＥ", "blue", "****"),
                                ("ok", "", "ok")):
            stream.write(("\0".join((text, hit, mask))+"\0").encode("utf-8"))
