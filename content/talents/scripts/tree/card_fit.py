"""Every stat row ("名称=数值")
of every card has to fit one line wherever the card shows it. Measured the way yongye_ui.cpp StatLine lays a row out:
  room = max(.45 tw, tw - nameW - 28 - icon), and the value wraps when it is wider than that.
  hover tip (DrawHoverTip, 星脉 frame): tw = 380 - 2*18 = 344, px 17; the effect's first section only
  a picker's option pane (DrawCard at kTipW - 14 = 446, pad 26): tw = 446 - 52 - 4 = 390, px 20; every section (the side
  card, kTipW 460, is wider)
Text is measured at the drawn px (never below 20, ui_draw.h kMinReadablePx); ImGui sizes a font by hhea ascent - descent,
not by its em, so 20 px = a 13.9 px em for Noto Serif SC.
tree_gen.py runs it on what it wrote and stops when a row does not fit.  usage: py -3.14 scripts/tree/card_fit.py"""
import re
from pathlib import Path

from PIL import ImageFont

W = Path(__file__).resolve().parents[2]
HEADER = W / 'out/yongye_tree.h'
FULL = W / 'inputs/NotoSerifSC-Regular.ttf'
FONT = FULL if FULL.exists() else W.parents[1] / 'native/DamageMeter/assets/fonts/NotoSerifSC-Regular.ttf'
PLACES = [('悬停', 17, 344, True), ('选项', 20, 390, False)]   # (where, px, text width, first section only)
_f = ImageFont.truetype(str(FONT), 1000)
_asc, _desc = _f.getmetrics()


def width(s, px):
    return _f.getlength(s) * max(px, 20) / (_asc + _desc)


def rows(text):   # yongye_ui.cpp DetailRows: (section index, label, value, has icon) of each stat after the first line
    sec = 0
    for line in text.split('\n')[1:]:
        if line.startswith('## '):
            sec += 1
            continue
        line = line.removeprefix('· ')
        icon = line.startswith('{') and '}' in line
        if icon:
            line = line[line.index('}') + 1:]
        if '=' in line:
            k, v = line.split('=', 1)
            yield sec, k, v, icon


def misfits(texts):
    out = []
    for t in texts:
        for sec, k, v, icon in rows(t):
            for where, px, tw, first in PLACES:
                if first and sec:
                    continue
                room = max(tw * .45, tw - width(k, px) - 28 - (px * 1.3 + 4 if icon else 0))
                if width(v, px) > room + .5:
                    out.append(f'{where} {k}={v}  宽 {width(v, px):.0f} > {room:.0f}')
    return sorted(set(out))


def fits(label, value):   # a stat row that fits every place a card shows it
    return not misfits(['\n' + label + '=' + value])


def header_texts(path=HEADER):
    src = path.read_text(encoding='utf-8')
    lits = (re.sub(r'\\(.)', lambda m: {'n': '\n', 't': '\t'}.get(m.group(1), m.group(1)), x)
            for x in re.findall(r'"((?:[^"\\\n]|\\.)*)"', src))
    return [x for x in lits if '\n' in x]


if __name__ == '__main__':
    bad = misfits(header_texts())
    print('\n'.join(bad) or 'all rows fit')
    raise SystemExit(1 if bad else 0)
