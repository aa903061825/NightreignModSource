# 副本再设 itemLotId_enemy＝rewardItemLot_1 会让 13000000（英雄武器）和接着的 13000001（随机武器）直接掉在地上。
# 所以副本不再改 itemLotId_enemy（保持 -1），只留原生的球。
# Output: reg/sinner-on-t2.json.
import hashlib, json
from pathlib import Path
W = Path(__file__).resolve().parent.parent
base = W / 'reg' / 't2' / 'regulation.bin'
rows = json.load(open(W / 'sinner2' / 'scratch' / 'npc.json', encoding='utf-8'))['rows']
ops = []
for r in rows:
    if r['id'] == 600031014:
        continue
    c = {x['internalName']: x['value'] for x in r['cells']}
    lot = c['rewardItemLot_1']
    assert c['itemLotId_enemy'] == -1 and lot > 0, r['id']
    ops.append({'type': 'cloneMatchingRow', 'targetParam': 'NpcParam', 'sourceParam': 'NpcParam',
                'sourceRowId': r['id'], 'sourceFieldMatches': {'itemLotId_enemy': -1, 'rewardItemLot_1': lot},
                'targetRowId': r['id'] + 1000, 'targetRowName': (r['name'] or '') + ' [Drop]',
                'insertion': 'after-target-id-group', 'fieldOverrides': {'itemLotId_enemy': -1}})   # B1: only the native ball
assert len(ops) == 60

cfg = {'schemaVersion': 2, 'conflictPolicy': 'error',
       'expectedInputSha256': hashlib.sha256(base.read_bytes()).hexdigest(), 'operations': ops}
out = W / 'reg' / 'sinner-on-t2.json'
json.dump(cfg, open(out, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
print(out, len(ops))
