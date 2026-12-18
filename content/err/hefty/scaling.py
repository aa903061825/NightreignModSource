"""ER stat scaling the NR pots lost, as a hefty-vs-small ratio on NR's fixed damage.

NR zeroed pot stat scaling (VW correct* = 0) and runs pots on fixed damage. The hefty L1 damage params.py derives
(ER hefty where NR kept the small pot, NR x hefty / small where NR rescaled it) is multiplied by the ER hefty pot's
scaling multiplier over the small pot's, m = 1 + sum(correct_stat / 100 x CalcCorrectGraph(stat) / 100) at REF_STAT,
so the hefty keeps ER's hefty-to-small strength on top of NR's fixed small-pot damage (~1.9x).


py -3 -X utf8 hefty/scaling.py [stat]  prints the factors per pot.
"""
import json, sys
from pathlib import Path

W = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(W / 'lib'))
import pr

REF_STAT = 50  # NR Lv15 heroes' main stat runs ~45-68 (HeroStatusParam xx0003); pots don't scale in NR, so one fixed point
ELEM = {'atkPhys': 'Physics', 'atkMag': 'Magic', 'atkFire': 'Fire', 'atkThun': 'Thunder', 'atkDark': 'Dark'}
STATS = {'Strength': 'correctStrength', 'Dexterity': 'correctAgility', 'Magic': 'correctMagic', 'Faith': 'correctFaith', 'Luck': 'correctLuck'}
SMALL = {2000310: 300, 2000380: 300, 2000620: 300, 2000690: 320}  # no ER small counterpart: the small pot params.py compares with
CTYPE = {'Physics': 'correctType_Physics', 'Magic': 'correctType_Magic', 'Fire': 'correctType_Fire', 'Thunder': 'correctType_Thunder', 'Dark': 'correctType_Dark'}


def graph(g, x):
    s = [g[f'stageMaxVal{i}'] for i in range(5)]
    v = [g[f'stageMaxGrowVal{i}'] for i in range(5)]
    a = [g[f'adjPt_maxGrowVal{i}'] for i in range(5)]
    if x <= s[0]:
        return v[0]
    for i in range(4):
        if x <= s[i + 1]:
            r = (x - s[i]) / (s[i + 1] - s[i])
            r = r ** a[i] if a[i] > 0 else 1 - (1 - r) ** (-a[i])
            return v[i] + (v[i + 1] - v[i]) * r
    return v[4]


def mult(tag, vw, elem, stat=REF_STAT):
    if vw <= 0:
        return 1.0
    W_ = pr.table(tag, 'EquipParamWeapon')[vw]
    AE = pr.table(tag, 'AttackElementCorrectParam')[W_['attackElementCorrectId']]
    CG = pr.table(tag, 'CalcCorrectGraph')
    g = graph(CG[W_[CTYPE[elem]]], stat) / 100
    return 1 + sum(W_[f] / 100 * g for s, f in STATS.items() if AE[f'is{s}Correct_by{elem}'])


def factors(tag, goods, small_dmg, stat=REF_STAT):
    """{damage field: ER multiplier of the hefty / of the small pot}; an element the small pot lacks compares with its
    main element. Never below 1."""
    G = pr.table(tag, 'EquipParamGoods')
    small = SMALL.get(goods, goods - 2000000)
    h, s = G[goods]['refVirtualWepId'], G[small]['refVirtualWepId']
    main = max(ELEM, key=lambda f: small_dmg.get(f, 0))
    return {f: max(1.0, mult(tag, h, e, stat) / mult(tag, s, ELEM[f if small_dmg.get(f, 0) > 1 else main], stat))
            for f, e in ELEM.items()}


if __name__ == '__main__':
    stat = int(sys.argv[1]) if len(sys.argv) > 1 else REF_STAT
    design = json.load(open(W / 'hefty/design.json', encoding='utf-8'))
    for g, d in design.items():
        sc = {f: v['k'] for x in d.get('scale', {}).values() for f, v in x.items()}
        print(g, d['key'], sc)
