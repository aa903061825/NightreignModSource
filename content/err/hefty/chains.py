"""Bullet -> atk / SpEffect chains of each hefty pot (ER or ERR source) and its NR counterpart small pot (base)."""
import sys, json
from pathlib import Path
W = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(W / 'lib')); import pr

HEFTY = {2000300: 300, 2000310: 300, 2000320: 320, 2000330: 330, 2000340: 340, 2000350: 350, 2000360: 360,
         2000370: 370, 2000380: 300, 2000600: 600, 2000620: 620, 2000640: 640, 2000660: 660, 2000670: 670, 2000690: 320}
ERR_ONLY = {2000350, 2000640}
BREF = ['HitBulletID', 'intervalCreateBulletId']
SPF = ['spEffectId0', 'spEffectId1', 'spEffectId2', 'spEffectId3', 'spEffectId4']


def walk(tag, root):
    B = pr.table(tag, 'Bullet'); out, todo = {}, [root]
    while todo:
        i = todo.pop()
        if i in out or i <= 0 or i not in B:
            continue
        c = B[i]; out[i] = c
        todo += [c[k] for k in BREF if c.get(k, -1) > 0]
    return out


def chain(tag, goods, lv=''):
    G = pr.table(tag, 'EquipParamGoods')[goods]
    roots = [G['refId_default']] if not lv else [G[lv]]
    res = {}
    for r in roots:
        res.update(walk(tag, r))
    return res


if __name__ == '__main__':
    A = {t: pr.table(t, 'AtkParam_Pc') for t in ('base', 'er', 'err')}
    for h, cp in HEFTY.items():
        src = 'err' if h in ERR_ONLY else 'er'
        print('=' * 20, h, src, 'cp', cp)
        for label, tag, g, lv in [('H', src, h, ''), ('cpER', 'er', cp, ''), ('cpNR', 'base', cp, ''), ('cpL2', 'base', cp, 'level2RefId'), ('cpL3', 'base', cp, 'level3RefId')]:
            if cp == 620 and tag == 'er':
                continue
            for i, c in sorted(chain(tag, g, lv).items()):
                a = c['atkId_Bullet']
                ac = A['base'].get(a) if tag == 'base' else A[tag].get(a)
                dmg = {k: ac[k] for k in ('atkPhys', 'atkMag', 'atkFire', 'atkThun', 'atkDark') if ac and ac[k]} if ac else 'ABSENT' if a > 0 else ''
                print(f'  {label:5} {i:>10} atk {a:>10} {dmg} sp {[c[k] for k in SPF if c[k] > 0]} hit {c["HitBulletID"]} int {c["intervalCreateBulletId"]} r {c["hitRadius"]} life {c["life"]} n {c["numShoot"]}')
