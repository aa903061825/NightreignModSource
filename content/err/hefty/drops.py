"""Hefty pots in the drop tables (ItemTableParam repeats IDs: entries are added / patched by selector).

1000000 (common pool): weight 25, as the integrated hefty rancor pot.
1000003 (rare pool): weight 10 (15 pots at 25 would double the rare share).
21420100 (命运轮盘 consumables): group shares kept. Groups by weight: plain 385, 3000/3011 1800, ported rare 450,
10100-10102. The 15 pots join the ported-rare group; every weight x6 (u16 room) and the rare group's 6300x6 split
over its 29 entries. Writes hefty/drop-rows.json and prints shares before/after.
"""
import json, sys
from pathlib import Path
W = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(W / 'lib')); import pr

REG = pr.BASE_REG
goods = [int(g) for g in json.load(open(W / 'hefty/design.json', encoding='utf-8'))]
R = pr.rows_all('base', 'ItemTableParam')
group = lambda t: [(o, c) for i, o, c in R if i == t]
rows = []


def add(table_id, g, weight, qty, donor_occ):
    # appended slot (occurrence > 0): the table ID stays the existing pool's, only the new slot is owned
    occ = len(group(table_id)) + sum(r['rowId'] == table_id and r['operation'] == 'added' for r in rows)
    rows.append(dict(table='ItemTableParam', rowId=table_id, operation='added', occurrence=occ, selector=dict(itemCategory=1, itemId=g),
                     donor=REG, donorRowId=table_id, donorOccurrence=donor_occ,
                     fields=[dict(field='itemId', after=g), dict(field='chanceWeight', after=weight), dict(field='quantity', after=qty)]))


for t, w in ((1000000, 25), (1000003, 10)):
    entries = group(t)
    donor = next(o for o, c in entries if c['itemId'] == 2000650)
    assert not any(c['itemId'] in goods for o, c in entries)
    for g in goods:
        add(t, g, w, 1, donor)

K = 6
entries = group(21420100)
assert len({c['itemId'] for o, c in entries}) == len(entries)
rare = [c['itemId'] for o, c in entries if c['chanceWeight'] == 450]
assert len(rare) == 14 and 2000650 in rare
n = len(rare) + len(goods)
unit = round(450 * len(rare) * K / n)
before = {c['itemId']: c['chanceWeight'] for o, c in entries}
after = {}
for o, c in entries:
    new = unit if c['chanceWeight'] == 450 else c['chanceWeight'] * K
    assert 0 < new <= 65535
    after[c['itemId']] = new
    rows.append(dict(table='ItemTableParam', rowId=21420100, operation='modified', selector=dict(itemCategory=1, itemId=c['itemId']),
                     fields=[dict(field='chanceWeight', before=c['chanceWeight'], after=new)]))
donor = next(o for o, c in entries if c['itemId'] == 2000650)
for g in goods:
    add(21420100, g, unit, 2, donor)
    after[g] = unit


def shares(w, rare_ids):
    tot = sum(w.values())
    cls = lambda i: 'rare' if i in rare_ids else 'plain' if before.get(i) == 385 else 'shard' if before.get(i) == 1800 else 'top'
    out = {}
    for i, v in w.items():
        out[cls(i)] = out.get(cls(i), 0) + v
    return {k: round(100 * v / tot, 3) for k, v in sorted(out.items())}


print('21420100 before', shares(before, set(rare)), 'after', shares(after, set(rare) | set(goods)), 'unit', unit)
(W / 'hefty/drop-rows.json').write_text(json.dumps(rows, ensure_ascii=False, indent=1), encoding='utf-8')
print('DROP ROWS', len(rows))
