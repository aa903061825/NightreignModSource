"""Hefty pots in the rare merchant families (ShopLineupParam 30000/35000/40000/45000).

The existing hefty rows (equipType 3, goods 2000650 / 2000680) are re-pointed so the 17 hefty pots share them evenly.
Price, stock count, stock/release flags stay; no rows added. No set (same eventFlag_forRelease) sells one pot twice.
Writes hefty/shop-rows.json and prints per-family counts.
"""
import json, sys
from pathlib import Path
W = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(W / 'lib')); import pr

OLD = (2000650, 2000680)
goods = [int(g) for g in json.load(open(W / 'hefty/design.json', encoding='utf-8'))]
POTS = sorted(set(OLD) | set(goods))
assert len(POTS) == 17
S = pr.table('base', 'ShopLineupParam')
rows, report = [], {}
for n, base in enumerate((30000, 35000, 40000, 45000)):
    fam = sorted(i for i, r in S.items() if base <= i < base + 5000 and r['equipType'] == 3 and r['equipId'] in OLD)
    assert all(S[i]['eventFlag_forRelease'] >= 90000 for i in fam), 'hefty row outside the sets'
    order = POTS[n * 4 % 17:] + POTS[:n * 4 % 17]
    count = dict.fromkeys(POTS, 0)
    in_set = {}
    for i in fam:
        r = S[i]
        taken = in_set.setdefault(r['eventFlag_forRelease'], set())
        others = {S[j]['equipId'] for j in S if j != i and base <= j < base + 5000 and S[j]['equipType'] == 3
                  and S[j]['eventFlag_forRelease'] == r['eventFlag_forRelease'] and j not in fam}
        pick = min((p for p in order if p not in taken and p not in others), key=lambda p: (count[p], order.index(p)))
        count[pick] += 1
        taken.add(pick)
        if pick != r['equipId']:
            rows.append(dict(table='ShopLineupParam', rowId=i, operation='modified',
                             fields=[dict(field='equipId', before=r['equipId'], after=pick)]))
    report[base] = (len(fam), count)
for base, (n, c) in report.items():
    print(base, n, 'rows', 'min', min(c.values()), 'max', max(c.values()), c)
(W / 'hefty/shop-rows.json').write_text(json.dumps(rows, ensure_ascii=False, indent=1), encoding='utf-8')
print('SHOP ROWS', len(rows))
