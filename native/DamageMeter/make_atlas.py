"""Draw a self-contained fallback skin for the sprite layout in DmUiAtlas.inc."""
from pathlib import Path
import re
import sys

from PIL import Image, ImageDraw, ImageFont


def render():
    source = Path(__file__).parent / "source" / "DmUiAtlas.inc"
    atlas = Image.new("RGBA", (2048, 1024))
    labels = {"MouseLeft": "LMB", "MouseWheel": "MW", "KeyEnter": "Enter",
              "Chevron": ">", "EquipMark": "+", "KeyEsc": "Esc"}
    for line in source.read_text(encoding="utf-8").splitlines():
        match = re.match(r"\s*{(\d+),(\d+),(\d+),(\d+),\d+,\d+},\s*// (\w+)", line)
        if not match:
            continue
        x, y, w, h = map(int, match.groups()[:4])
        kind = match[5]
        tile = Image.new("RGBA", (w, h))
        pen = ImageDraw.Draw(tile)
        bounds = (0, 0, w-1, h-1)
        ivory = (252, 240, 206, 255)
        rim = (208, 183, 128, 210)
        if kind.startswith(("Hero", "Key", "Mouse")) or kind in labels:
            hero = kind.startswith("Hero")
            label = labels.get(kind, kind.removeprefix("Key").removeprefix("Hero"))
            if hero:
                label = str(int(label)+1)
            pen.rounded_rectangle(bounds, min(w, h)//4, (25, 34, 47, 230), rim, 2)
            font = ImageFont.load_default(size=min(h//2, w//max(1,len(label))))
            pen.text((w//2, h//2), label, fill=ivory, font=font, anchor="mm")
        elif kind in ("RowFrame", "CellFrame", "Frame9"):
            pen.rounded_rectangle(bounds, 6, (17, 22, 31, 235) if kind == "Frame9" else None, rim, 2)
        elif "Diamond" in kind or kind in ("Flash", "Motif"):
            pen.polygon([(w//2, 0), (w-1, h//2), (w//2, h-1), (0, h//2)], ivory)
        elif kind == "BurstRing":
            pen.ellipse(bounds, outline=ivory, width=5)
        elif kind in ("Banner", "RowPlate", "GaugeBg", "Strip"):
            pen.rectangle(bounds, (20, 27, 38, 220))
        elif kind == "TitleGlow":
            pen.ellipse(bounds, (230, 210, 150, 34))
        else:
            pen.rectangle(bounds, "white")
        atlas.paste(tile, (x, y))
    return atlas


if __name__ == "__main__":
    render().save(sys.argv[1])
