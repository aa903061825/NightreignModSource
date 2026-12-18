"""Let
the game curse the weapon itself. ItemLotParam has one curse-mode byte per slot (unk_16 bytes 0..3 = slots 1..4, unk_17 = 5..8;
the reward entry +0x18 → 0xE74980 r9b): 0xFF = the depth's ChaosMatchingRankControlParam rate (blue 25 % / purple 40 %),
0 = never, 1 = always (deep-night runs only: 0xE74A10 skips it unless the mode byte [+0xDA] == 2). Native lots use all three.
Operations on an input with the old carrier rows:
  - remove EquipParamCustomWeapon 897970000.. and ItemTableParam 89797500.. (nothing else points at them)
  - ItemLotParam_enemy 89797410 / 420 / 430: remove the previous row and clone 21420012 / 22 / 32 again (the 命运轮盘 blue / purple / gold
    装备 choice 3, lotItemId01 = 2000002 / 3 / 4) with unk_16 = 0xFFFFFF01 (slot 1 always cursed), same row names.
usage: py -3 make_ops.py <export dir> <regulation.bin>"""
import hashlib, json, sys
from pathlib import Path
sys.stdout.reconfigure(encoding='utf-8')
W = Path(__file__).resolve().parent
D, reg = Path(sys.argv[1]), Path(sys.argv[2])
load = lambda p: json.loads((D / f'{p}.json').read_text('utf-8'))['rows']
CW0, CW1, T0, T1 = 897970000, 897970999, 89797500, 89797599
LOTS = {89797410: (21420012, 2000002, 89797500), 89797420: (21420022, 2000003, 89797535), 89797430: (21420032, 2000004, 89797569)}
FORCE_SLOT1 = -255   # 0xFFFFFF01
ops = []
cw = [r for r in load('EquipParamCustomWeapon') if CW0 <= r['id'] <= CW1]
for r in cw:
    ops.append(dict(type='removeRow', targetParam='EquipParamCustomWeapon', rowId=r['id'],
                    expectedFields={'targetWeaponId': r['fields']['targetWeaponId'], 'attachEffectTableId_1': r['fields']['attachEffectTableId_1']}))
groups = {}
for r in load('ItemTableParam'):
    if T0 <= r['id'] <= T1: groups.setdefault(r['id'], []).append(r)
n_it = 0
for tid, rows in sorted(groups.items()):
    for occ in reversed(range(len(rows))):   # last first: earlier occurrences keep their index
        f = rows[occ]['fields']
        ops.append(dict(type='removeRow', targetParam='ItemTableParam', rowId=tid, occurrence=occ,
                        expectedFields={'itemCategory': f['itemCategory'], 'itemId': f['itemId'], 'chanceWeight': f['chanceWeight']}))
        n_it += 1
lots = {r['id']: r for r in load('ItemLotParam_enemy') if r['id'] in LOTS or r['id'] in {v[0] for v in LOTS.values()}}
for lot, (src, root, v1root) in LOTS.items():
    old, s = lots[lot], lots[src]
    assert old['fields']['lotItemId01'] == v1root and s['fields']['lotItemId01'] == root and s['fields']['unk_16'] == -1, lot
    ops.append(dict(type='removeRow', targetParam='ItemLotParam_enemy', rowId=lot, expectedFields={'lotItemId01': v1root}))
    ops.append(dict(type='cloneMatchingRow', targetParam='ItemLotParam_enemy', sourceParam='ItemLotParam_enemy', sourceRowId=src,
                    sourceFieldMatches={'lotItemId01': root, 'lotItemCategory01': 7}, targetRowId=lot, targetRowName=old['name'],
                    insertion='after-target-id-group', fieldOverrides={'unk_16': FORCE_SLOT1}))
cfg = dict(schemaVersion=2, conflictPolicy='error', expectedInputSha256=hashlib.sha256(reg.read_bytes()).hexdigest(), operations=ops)
(W / 'ops.json').write_text(json.dumps(cfg, ensure_ascii=False, indent=1) + '\n', 'utf-8')
print('ops', len(ops), 'carriers', len(cw), 'table rows', n_it, 'tables', len(groups), 'lots', len(LOTS), 'input', cfg['expectedInputSha256'][:8])
