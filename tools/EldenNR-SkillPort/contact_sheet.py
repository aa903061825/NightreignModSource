"""Grid of PNGs with labels.  usage: contact_sheet.py OUT.png COLS CELL_W img1 [img2 ...]
Label = file stem. Images keep aspect; empty cells stay dark."""
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
out, cols, cw = Path(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3])
files = [Path(f) for f in sys.argv[4:]]
ims = [Image.open(f).convert('RGB') for f in files]
ch = max(int(cw * im.height / im.width) for im in ims)
rows = (len(ims) + cols - 1) // cols
sheet = Image.new('RGB', (cols * cw, rows * (ch + 22)), (16, 16, 20))
d = ImageDraw.Draw(sheet)
try: font = ImageFont.truetype('msyh.ttc', 15)
except OSError: font = ImageFont.load_default()
for i, (f, im) in enumerate(zip(files, ims)):
    x, y = (i % cols) * cw, (i // cols) * (ch + 22)
    sheet.paste(im.resize((cw, int(cw * im.height / im.width))), (x, y + 22))
    d.text((x + 4, y + 2), f.stem, fill=(230, 230, 230), font=font)
out.parent.mkdir(parents=True, exist_ok=True); sheet.save(out); print(out, sheet.size)
