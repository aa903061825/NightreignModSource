"""Read yongye_tree.h: kSlots (x, y, bus, par, excl, label, arm), kDefs names / flags, kHeroFrom, kHeroOuter.
usage as a module (load()) or: tree_read.py HERO (prints the hero's slots as a tree)"""
import re
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parents[2] / 'out'


def load():
    T = (SRC / 'yongye_tree.h').read_bytes().decode('utf-8').replace('\r\n', '\n')
    frm = list(map(int, re.search(r'kHeroFrom\[kHeroCount \+ 1\] = \{([^}]*)\}', T).group(1).split(',')))
    s = T.index('kSlots[')
    body = T[T.index('{', s) + 1:]
    body = body[:body.index('}};') + 1]
    slots = []
    for m in re.finditer(r'\{(-?[\d.]+)f, (-?[\d.]+)f, (-?[\d.]+)f, \{(-?\d+), (-?\d+), (-?\d+)\}, (\d+), (\d+), (\d+)\}', body):
        x, y, bus, p0, p1, p2, excl, label, arm = m.groups()
        slots.append(dict(x=float(x), y=float(y), bus=float(bus), par=[int(p) for p in (p0, p1, p2) if int(p) >= 0],
                          excl=int(excl), label=int(label), arm=int(arm)))
    d = T.index('kDefs[')
    dbody = T[T.index('{', d) + 1:]
    dbody = dbody[:dbody.index('}};') + 2]
    defs = []
    for m in re.finditer(r'^\s*\{"([^"]*)", "(?:[^"\\]|\\.)*", "(?:[^"\\]|\\.)*", "[^"]*", (\d+), (\d+), ([\w| ]+), "([^"]*)", (-?\d+)\}', dbody, re.M):
        name, cost, ranks, flags, icon, choice = m.groups()
        fl = sum({'0': 0, 'kFlagTier': 1, 'kFlagAttr': 2, 'kFlagKey': 4, 'kFlagInfo': 8}[f.strip()] for f in flags.split('|'))
        defs.append(dict(name=name, flags=fl, icon=icon, choice=int(choice)))
    outer = list(map(lambda v: float(v.strip().rstrip('f')), re.search(r'kHeroOuter\[kHeroCount\] = \{([^}]*)\}', T).group(1).split(',')))
    return frm, slots, defs, outer


if __name__ == '__main__':
    frm, slots, defs, outer = load()
    print(len(slots), 'slots', len(defs), 'defs')
    h = int(sys.argv[1])
    ids = range(frm[h], frm[h + 1])
    kids = {i: [] for i in ids}
    for i in ids:
        for p in slots[i]['par']:
            kids[p].append(i)

    def show(i, dep):
        s = slots[i]
        print('  ' * dep + f'{i} {defs[i]["name"]} arm{s["arm"]} ({s["x"]:.0f},{s["y"]:.0f}) bus{s["bus"]:.0f} par{s["par"]} fl{defs[i]["flags"]} lab{s["label"]} ex{s["excl"]}')
        for k in kids[i]:
            if s and slots[k]['par'][0] == i:
                show(k, dep + 1)
    for i in ids:
        if not slots[i]['par']:
            show(i, 0)
