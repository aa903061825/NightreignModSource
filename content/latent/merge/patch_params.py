# 将隐士、基础效果和掉落三组互不重叠的改动应用到同一份参数表。
from pathlib import Path
import json, subprocess
work = Path(__file__).resolve().parent
base = work / 'before/regulation.bin'
dest = work / 'stage/first.bin'
for d in ('stage', 'data', 'logs'): (work / d).mkdir(exist_ok=True)
srcs = {x:work / f'data/{x}.json' for x in ('recluse','core','drops')}
patches, seen = [], set()
for name, p in srcs.items():
    d = json.loads(p.read_text(encoding='utf-8-sig'))
    assert d['input'] == 'before/regulation.bin'
    for x in d['patches']:
        k = (x['param'], x['rowId'], x['field'])
        assert k not in seen, k
        seen.add(k)
        patches.append({k2: x[k2] for k2 in ('param', 'rowId', 'field', 'expected', 'value')})
cfg = work / 'data/reg-edits.json'
report = work / 'logs/params.json'
cfg.write_text(json.dumps(dict(game='nr', input=str(base), output=str(dest),
    paramdefDir=str(Path(__file__).resolve().parents[3] / "tools/Nightreign-Regulation-CLI/dist/win-x64/schemas/NR/Defs"), patches=patches), indent=2), encoding='utf-8')
subprocess.run([str(Path(__file__).resolve().parents[3] / "tools/PatchParamCells/bin/Release/net8.0/PatchParamCells.exe"), str(cfg), str(report)], check=True)
r = json.loads(report.read_text(encoding='utf-8-sig'))
assert r['pass'] and r['readbackVerified'] and r['inputUnchanged'] and len(r['patches']) == len(patches), r
print('cells', len(patches), 'input', r['inputSha256'].lower(), 'output', r['outputSha256'].lower())

# The subsequent actions use the 348-byte Bullet schema from the CLI.
import hashlib
tools = work.parents[2] / 'tools'
defs = str(tools / 'Nightreign-Regulation-CLI/dist/win-x64/schemas/NR/Defs')
def apply_batch(adapter, tag, spec):
    command = tools / adapter / 'bin/Release/net8.0' / (adapter+'.exe')
    config = work / 'stage' / (tag+'.json')
    config.write_text(json.dumps(spec,indent=2),'utf8')
    args = ['--batch'] if adapter=='CrossCopyParamRow' else []
    subprocess.run([command,*args,config,work/'logs'/(tag+'.json')],check=True)

branch = json.loads((work/'data/branch.json').read_text('utf8'))
clones = [{k:v for k,v in x.items() if k!='_src'} for x in branch['copies']]
new = {(x['param'],x['newId']) for x in clones}
source = {(x['param'],x['sourceId']) for x in clones}
assert len(new)==len(clones)==8
assert not (new|source) & {(t,i) for t,i,_ in seen}
digest = hashlib.sha256(dest.read_bytes()).hexdigest()
cloned = work/'stage/cloned.bin'
apply_batch('CrossCopyParamRow','copies',dict(source=str(dest),input=str(dest),output=str(cloned),
            defs=defs,expectedSourceSha256=digest,expectedInputSha256=digest,copies=clones))

def patch(tag, data, before, after):
    rows = [{k:v for k,v in x.items() if k!='_src'} for x in data]
    keys = {(x['param'],x['rowId'],x['field']) for x in rows}
    assert len(keys)==len(rows) and not keys & seen
    seen.update(keys)
    apply_batch('PatchParamCells',tag,dict(game='nr',input=str(before),output=str(after),paramdefDir=defs,patches=rows))
    result = json.loads((work/'logs'/(tag+'.json')).read_bytes())
    assert result['pass'] and result['readbackVerified'] and result['inputUnchanged'] and len(result['patches'])==len(rows)

middle = work/'stage/branch.bin'
assert len(branch['patches'])==33
patch('branch',branch['patches'],cloned,middle)
moves = json.loads((work/'data/moves.json').read_text('utf8'))['patches']
assert len(moves)==804 and {x['param'] for x in moves}=={'EquipParamWeapon'}
assert {x['field'] for x in moves}=={'heroMovesetOverrideID','heroBehaviorVariationID'}
assert not (source|new) & {(x['param'],x['rowId']) for x in moves}
patch('moves',moves,middle,work/'stage/regulation.bin')
