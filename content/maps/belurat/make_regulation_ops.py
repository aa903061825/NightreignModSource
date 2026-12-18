""" 贝瑞特 regulation：一份 schema-2 apply 配置（plan/ops-all.json），打在 Source Base 的 regulation 上。
- 抽签 7 张表：plan/ops-lottery.json 原样（已核对、已预留）。
- 其余作者相对原版新增的行（analysis/regulation-audit-vs-vanilla.json，跳过 AtkParam_Pc 的 166 行标签改动和抽签表）：
  同号导入；我们已有同号的行（c5960 树灵那批，MMV 留下的、包里没人用）先 removeRow 再导入作者的。
- 护符 7010 撞我们的「碎星的传说」：改用 9900100（作者文字表里本来就有这号的名字），accessoryGroup 7010 → 9900（Int16，没人用）；宝箱表 9900121 的 itemId 跟着改。
usage: py -3 -I scripts/make_regulation_ops.py <our regulation.bin>   → plan/ops-all.json, plan/regulation-rows.json（预留用的行清单）"""
import json, subprocess, sys
from pathlib import Path
W = Path(__file__).resolve().parent
(W / 'out').mkdir(exist_ok=True)
CLI = Path(__file__).resolve().parents[3] / "tools/Nightreign-Regulation-CLI/nr-regulation.cmd"
DEFS = str(Path(__file__).resolve().parents[3] / "tools/Nightreign-Regulation-CLI/dist/win-x64/schemas/NR/Defs")
SRC = W / 'src/Belurat_Tower_Settlement_v0.1.13_prerelease/regulation.bin'
ours = sys.argv[1]
LOTTERY = {'MapPatternSet', 'LotBaseMapPatternFlag', 'LotResultPlayAreaParam', 'LotResultMapPatternFlag', 'RareMapInfoMenuParam',
           'MapGdRegionDrawParam', 'WorldMapPointParam', 'LotResultSmallBaseAndSpot'}
SKIP = {'AtkParam_Pc'}
TALISMAN_OLD, TALISMAN_NEW, TALISMAN_GROUP = 7010, 9900100, 9900   # group: Int16; ours 7010 keeps group 7010
audit = json.loads((W / 'analysis/regulation-audit-vs-vanilla.json').read_text('utf-8'))
lottery = json.loads((W / 'plan/ops-lottery.json').read_text('utf-8'))
tmp = W / 'out/rows-tmp.json'

def our_ids(table):
    r = subprocess.run(['cmd', '/c', str(CLI), 'rows', '--input', ours, '--param', table, '--schema-dir', DEFS, '--report', str(tmp)], capture_output=True, text=True)
    if r.returncode: raise SystemExit(f'rows {table}: {r.stdout[-400:]} {r.stderr[-400:]}')
    rows = json.loads(tmp.read_text('utf-8-sig'))['rows']
    return {x['id'] if 'id' in x else x['rowId'] for x in rows}

ops, plan = [], []
for p in audit['paramDifferences']:
    t = p['memberName'].split(chr(92))[-1].replace('.param', '')
    if t in LOTTERY or t in SKIP: continue
    added = [r for r in p['rows'] if r['change'] == 'added']
    assert all(r['change'] == 'added' for r in p['rows']), (t, 'non-added rows')
    taken = our_ids(t)
    for r in added:
        rid, tid, over = r['rowId'], r['rowId'], {}
        if t == 'EquipParamAccessory' and rid == TALISMAN_OLD:
            tid = TALISMAN_NEW; over = {'accessoryGroup': TALISMAN_GROUP}
        if t == 'ItemTableParam':
            for f in r['fields']:
                if f['field'] == 'itemId' and f['after'] == TALISMAN_OLD: over['itemId'] = TALISMAN_NEW
        replace = tid in taken
        assert not (replace and tid != rid), (t, rid, 'renumbered target taken')
        if replace:
            ops.append({'type': 'removeRow', 'targetParam': t, 'rowId': tid, 'expectedFields': {}})
        ops.append({'type': 'importRow', 'targetParam': t, 'sourceRegulation': str(SRC), 'sourceParam': t, 'sourceRowId': rid,
                    'targetRowId': tid, 'targetRowName': r.get('afterName') or f'Belurat {t} {rid}', 'insertion': 'sorted-by-id', 'fieldOverrides': over})
        plan.append({'table': t, 'sourceRow': rid, 'row': tid, 'replacesOurs': replace, 'overrides': over, 'name': r.get('afterName')})
src_lot = [dict(o, sourceRegulation=str(SRC)) for o in lottery['operations']]
cfg = {'schemaVersion': 2, 'conflictPolicy': 'error', 'operations': src_lot + ops}
(W / 'plan/ops-all.json').write_text(json.dumps(cfg, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
(W / 'plan/regulation-rows.json').write_text(json.dumps(plan, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
by = {}
for x in plan: by.setdefault(x['table'], [0, 0]); by[x['table']][0 if not x['replacesOurs'] else 1] += 1
print(json.dumps({'lotteryOps': len(src_lot), 'otherOps': len(ops), 'tables (new, replaced)': by}, ensure_ascii=False))
