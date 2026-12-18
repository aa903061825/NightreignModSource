"""Shared helpers: find a sprite by name across the vanilla menu atlases; render a labelled sheet of chosen sprites.
usage: icon_pick.py OUT.png NAME [NAME ...]   (names without MENU_ prefix, e.g. MenuIcon_40051 PropertyIcon_35000)"""
import re
import sys
from functools import lru_cache
from pathlib import Path
from PIL import Image, ImageDraw

BASE = Path(__file__).resolve().parents[2] / 'inputs/vanilla-menu'
ATLASES = ['SB_MenuIcon_0', 'SB_MenuIcon_1', 'SB_PropertyIcon_0', 'SB_StatusIcon_0', 'SB_Condition_0', 'SB_In_Game_0',
           'SB_In_Game_1', 'SB_FE_0', 'SB_ItemIcon_0', 'SB_ItemIcon_1', 'SB_ItemIcon_2', 'SB_ItemIcon_DLC01_0',   # item icons
           'SB_MenuIcon_DLC01_0']   # the DLC heroes' own art; last, so base sprites win
LAYOUT_DIR = {'SB_ItemIcon_DLC01_0': 'dlc01', 'SB_MenuIcon_DLC01_0': 'dlc01'}   # the DLC atlas's layout


@lru_cache(None)
def atlas(a):
    lay = (BASE / LAYOUT_DIR.get(a, '01_common_h-sblytbnd-dcx') / f'{a}.layout').read_text(encoding='utf-8', errors='ignore')
    rects = {m.group(1)[:-4]: tuple(map(int, m.groups()[1:])) for m in re.finditer(
        r'name="([^"]+)" x="(\d+)" width="(\d+)" y="(\d+)" height="(\d+)"', lay)}
    return rects


@lru_cache(None)
def image(a):
    return Image.open(BASE / 'png' / f'{a}.png').convert('RGBA')


def sprite(name):
    full = name if name.startswith('MENU_') else 'MENU_' + name
    for a in ATLASES:
        r = atlas(a).get(full)
        if r:
            x, w, y, h = r
            return image(a).crop((x, y, x + w, y + h))
    loose = BASE / 'port-icons' / f'{full}.png'
    if loose.exists():
        return Image.open(loose).convert('RGBA')
    raise KeyError(name)


if __name__ == '__main__':
    out, names = sys.argv[1], sys.argv[2:]
    cell, cols = 132, 10
    rows = (len(names) + cols - 1) // cols
    sheet = Image.new('RGBA', (cols * cell, rows * (cell + 16)), (24, 22, 34, 255))
    d = ImageDraw.Draw(sheet)
    for i, n in enumerate(names):
        s = sprite(n)
        k = min(120 / s.width, 120 / s.height)
        s = s.resize((max(1, round(s.width * k)), max(1, round(s.height * k))), Image.LANCZOS)
        cx, cy = (i % cols) * cell, (i // cols) * (cell + 16)
        sheet.alpha_composite(s, (cx + (cell - s.width) // 2, cy + (cell - s.height) // 2))
        d.text((cx + 2, cy + cell + 1), n.replace('MenuIcon_', 'M').replace('PropertyIcon_', 'P'), fill=(230, 230, 230, 255))
    sheet.save(out)
    print(out)
