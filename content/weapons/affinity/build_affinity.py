"""Compute carrier changes and variant exclusions using supplied affinity metadata."""
import json, struct, subprocess, sys
from collections import Counter, defaultdict
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[3]
W = Path(__file__).resolve().parent
N = W / 'out'
N.mkdir(exist_ok=True)
for p in ('tools/EldenNR-PortKit/weaponport', 'tools/EldenNR-PortKit'):
    sys.path.insert(0, str(PROJECT / p))
import portkit as pk  # noqa: E402
from core import load, save, sha  # noqa: E402
ATTACK = ['attackBasePhysics', 'attackBaseMagic', 'attackBaseFire', 'attackBaseThunder', 'attackBaseDark']
AILMENT = ['poizonAttackPower', 'diseaseAttackPower', 'bloodAttackPower', 'curseAttackPower', 'freezeAttackPower',
           'sleepAttackPower', 'madnessAttackPower']
HITS = ['spEffectBehaviorId0', 'spEffectBehaviorId1', 'spEffectBehaviorId2']
SCOPE = [1110000, 2200000, 24050000, 32040000]

info = load(W / 'carriers.json')
source_sha = info['sourceSha256']
before = {int(i):row for i,row in info['carriers'].items()}
bex = {int(i):m for i,m in info['exclusions'].items()}
reg_path = W / 'regulation.bin'
reg = pk.Regulation('nr', str(reg_path))
CF = ['targetWeaponId', 'swordArtsTableId', 'weaponLevel', 'attachEffectTableId_1', 'attachEffectTableId_2', 'attachEffectTableId_3']
cw = {r['id']: r['cells'] for r in reg.column('EquipParamCustomWeapon', CF)}
wep = {r['id']: r['cells'] for r in reg.column('EquipParamWeapon', ['wepType'] + ATTACK + HITS +
                                                ['residentSpEffectId', 'residentSpEffectId1', 'residentSpEffectId2'])}
tab_ids = {r['id'] for r in reg.column('SwordArtsTableParam', ['swordArtsId'])}
fam = lambda i: i - i % 10000
sig = lambda c: (c['attachEffectTableId_1'], c['attachEffectTableId_2'], c['attachEffectTableId_3'])
by_sig = defaultdict(Counter)
for cid, r in before.items():
    if cid in cw and not r[4]:
        by_sig[sig(cw[cid])][r[3]] += 1

# carriers the drop tables hand out (ItemTableParam rows share ids, so iterate rows)
handed = set()
for r in reg.column('ItemTableParam', ['itemCategory', 'itemId', 'chanceWeight']):
    c = r['cells']
    if c['itemCategory'] == 6 and c['itemId'] in cw and (c.get('chanceWeight') or 0) > 0:
        handed.add(c['itemId'])

adds, profile_from = [], {}
for cid in sorted(handed):
    c = cw[cid]
    if fam(c['targetWeaponId']) not in SCOPE or cid in before:
        continue
    counts = by_sig.get(sig(c))
    if not counts:
        raise SystemExit(f'{cid}: no existing rule uses affix tables {sig(c)}')
    prof = counts.most_common(1)[0][0]
    profile_from[cid] = dict(sig=sig(c), counts=dict(counts), profile=prof)
    adds.append(dict(id=cid, weapon=c['targetWeaponId'], table=c['swordArtsTableId'], profile=prof, special=False))

updates, left = [], []
for rid, (_, weapon, table, profile, special) in sorted(before.items()):
    row = cw.get(rid)
    if not row or row['swordArtsTableId'] == table or special or fam(weapon) not in SCOPE:
        continue
    if row['targetWeaponId'] != weapon or row['swordArtsTableId'] not in tab_ids:
        left.append(dict(id=rid, weapon=weapon, table=table, live=row))
        continue
    pre = dict(id=rid, weapon=weapon, table=table, profile=profile)
    updates.append(dict(id=rid, before=pre, after=dict(pre, table=row['swordArtsTableId'])))

# exclusion masks for weapons that get their first rules here (weaponport native.masks, with the NR row as "own")
reg.fetch({'SpEffectParam': {w[k] for w in wep.values() for k in HITS + ['residentSpEffectId', 'residentSpEffectId1', 'residentSpEffectId2']
                             if (w.get(k) or -1) > 0}})


def ailments(ids):
    out = set()
    for i in ids:
        row = reg.get('SpEffectParam', i) if i and i > 0 else None
        if row:
            out |= {k for k in AILMENT if (row['cells'].get(k) or 0) > 0}
    return out


ruled = {r[1] for r in before.values()}
# offsets whose variant adds a hit effect (frost, poison, …) on nearly every ruled weapon: a variant there that adds none
# is a broken row (人偶兵弯刀 7160000: +900/+1000/+1400…+1800 carry only the base blood effect) and is not rolled either
added_at = defaultdict(lambda: [0, 0])
for w in ruled:
    if w % 10000 or w not in wep:
        continue
    for off in range(100, 3200, 100):
        v = wep.get(w + off)
        if v:
            added_at[off][1] += 1
            added_at[off][0] += any((v.get(k) or -1) > 0 and v[k] not in [wep[w].get(x) for x in HITS] for k in HITS)
effect_offsets = {off for off, (a, n) in added_at.items() if n >= 20 and a >= 0.9 * n}
masks, why = {}, {}
for w in sorted({a['weapon'] for a in adds} - ruled):
    if bex.get(w):
        continue
    base = wep[w]
    own_elem = {k for k in ATTACK[1:] if (base.get(k) or 0) > 0}
    own_ail = ailments([base.get(k) for k in HITS + ['residentSpEffectId', 'residentSpEffectId1', 'residentSpEffectId2']])
    mask, reasons = 0, []
    for off in range(100, 3200, 100):
        v = wep.get(w + off)
        if not v:
            continue
        elem = {k for k in ATTACK[1:] if (v.get(k) or 0) > (base.get(k) or 0)}
        added = [v[k] for k in HITS if (v.get(k) or -1) > 0 and v[k] != base.get(k)]
        hit = (ailments(added) & own_ail) if added else (elem & own_elem)
        if hit:
            mask |= 1 << (off // 100)
            reasons.append(f'+{off} {sorted(hit)}')
        elif off in effect_offsets and not added:
            mask |= 1 << (off // 100)
            reasons.append(f'+{off} variant row lacks its hit effect')
    masks[w], why[w] = mask, reasons
excs = [dict(weapon=w, before=0, after=m) for w, m in sorted(masks.items()) if m]

plan = dict(schema='EldenNR.AffinityTableExtension.v1', sourceSha256=source_sha,
            weaponScope=sorted({a['weapon'] for a in adds} | {u['before']['weapon'] for u in updates} | {e['weapon'] for e in excs}),
            additions=adds, updates=updates, profileUpdates=[], exclusions=excs)
save(N / 'plan.json', plan)
save(N / "masks.json", dict(masks=masks, reasons=why, effectOffsets=sorted(effect_offsets)))
save(N / 'profiles.json', profile_from)
save(N / 'stale-left.json', left)
