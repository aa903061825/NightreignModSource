"""Derive affinity table additions and exclusion masks from prior plans."""
from __future__ import annotations

import json
import re
import struct
import sys
from pathlib import Path

from core import P, load, save, sha
from reserve import donor_offsets

DLL = 'NightreignIndependentAffinity.dll'
ADAPTER = P / 'tools/EldenNR-NativeTableAdapter'
ATTACK = ['attackBasePhysics', 'attackBaseMagic', 'attackBaseFire', 'attackBaseThunder', 'attackBaseDark']
AILMENT = ['poizonAttackPower', 'diseaseAttackPower', 'bloodAttackPower', 'curseAttackPower', 'freezeAttackPower',
           'sleepAttackPower', 'madnessAttackPower']
HITS = ['spEffectBehaviorId0', 'spEffectBehaviorId1', 'spEffectBehaviorId2']
FLAGS = {'priorReport': '--prior-report', 'ledger': '--ledger', 'exclusionLedger': '--exclusion-ledger',
         'parentModule': '--parent-module', 'priorSource': '--prior-source'}


def ailments(reg, ids):
    out = set()
    for i in ids:
        row = reg.get('SpEffectParam', i) if i and i > 0 else None
        if row:
            out |= {k for k in AILMENT if (row['cells'].get(k) or 0) > 0}
    return out


def masks(b):
    """weapon -> exclusion mask, with the reason per bit."""
    import portkit as pk
    from core import ERR
    nrw = b.table('nr', 'EquipParamWeapon')
    src = b.table('err', 'EquipParamWeapon', ','.join(str(w['source']) for w in b.weapons))
    own_hits = {w['source']: [src[w['source']]['cells'].get(k) for k in HITS + ['residentSpEffectId', 'residentSpEffectId1', 'residentSpEffectId2']]
                for w in b.weapons}
    variant_hits = {w['donor'] + off: [nrw[w['donor'] + off]['cells'][k] for k in HITS]
                    for w in b.weapons for off in donor_offsets(b, w['donor'])[0] if w['donor'] + off in nrw}
    esp, nsp = pk.Regulation('er', ERR / 'regulation.bin'), pk.Regulation('nr', b.effective('regulation.bin'))
    esp.fetch({'SpEffectParam': {i for v in own_hits.values() for i in v if i and i > 0}})
    nsp.fetch({'SpEffectParam': {i for v in variant_hits.values() for i in v if i and i > 0}})
    out, why = {}, {}
    for w in b.weapons:
        s, base = src[w['source']]['cells'], nrw[w['donor']]['cells']
        own_elem = {k for k in ATTACK[1:] if (s.get(k) or 0) > 0}
        own_ail = ailments(esp, own_hits[w['source']])
        mask, reasons = 0, []
        for off in donor_offsets(b, w['donor'])[0]:
            if not off or w['donor'] + off not in nrw:
                continue
            dv = nrw[w['donor'] + off]['cells']
            elem = {k for k in ATTACK[1:] if dv[k] > base[k]}
            added = [dv[k] for k in HITS if dv[k] > 0 and dv[k] != base[k]]
            # A variant that adds a hit effect is named by it (cold = magic + frost, sleep = magic + sleep, magma =
            # fire + a special hit): native magic+sleep St. Trina excludes +800/+1400, fire weapons only +500.
            hit = (ailments(nsp, added) & own_ail) if added else (elem & own_elem)
            if hit and off % 100 == 0 and off // 100 < 32:
                mask |= 1 << (off // 100)
                reasons.append(f'+{off} {sorted(hit)}')
        if 'exclusionMask' in w:
            mask, reasons = int(w['exclusionMask']), ['batch.json exclusionMask']
        out[w.get('target') or w['source']] = mask
        why[w.get('target') or w['source']] = reasons
    return out, why


def native(b):
    N = b.work / 'native'
    N.mkdir(exist_ok=True)
    D = load(b.work / 'design.json')
    m, why = masks(b)
    prior = [load(b.work / p) for p in b.cfg.get('affinityPlans', [])]
    prior = [x if 'plan' in x else {'plan': x} for x in prior]
    if len({p['plan']['sourceSha256'] for p in prior}) > 1:
        raise ValueError('Prior plans must share the same source')
    profile_of = {}
    for p in prior:
        for r in p['plan']['additions']:
            profile_of.setdefault((r['id'] - r['weapon']) % 1000, r['profile'])
    cw_tables = {}
    pr_path = b.work / 'param-rows-final.json' if (b.work / 'param-rows-final.json').exists() else b.work / 'param-rows.json'
    if pr_path.exists():
        pr_rows = load(pr_path)
        if isinstance(pr_rows, dict):
            pr_rows = pr_rows.get('rows', [])
        for r in pr_rows:
            if r.get('table') == 'EquipParamCustomWeapon':
                for f in r.get('fields', []):
                    if f.get('field') == 'swordArtsTableId':
                        cw_tables[r['rowId']] = f['after']
        nr_cw = b.table('nr', 'EquipParamCustomWeapon')
        for r in pr_rows:
            if r.get('table') == 'EquipParamCustomWeapon' and r['rowId'] not in cw_tables:
                cw_tables[r['rowId']] = nr_cw[r['donorRowId']]['cells']['swordArtsTableId']
    adds = [dict(id=d['target'] + off, weapon=d['target'], table=cw_tables.get(d['target'] + off, d['target']),
                 profile=profile_of.get(off % 1000, {60: 11, 70: 12}.get(off % 1000, 0)),
                 special=False) for d in D for off in donor_offsets(b, d['donor'], d.get('rarity'))[1]]
    excs = [dict(weapon=w, before=0, after=v) for w, v in m.items() if v]
    if not prior:
        raise SystemExit('Provide affinityPlans in batch.json')
    source_sha = prior[0]['plan']['sourceSha256']
    plan = dict(schema='EldenNR.AffinityTableExtension.v1', sourceSha256=source_sha, weaponScope=sorted(m), additions=adds,
                updates=[], profileUpdates=[], exclusions=excs)
    save(N / 'plan.json', plan)
    save(N / 'masks.json', dict(masks=m, reasons=why))
