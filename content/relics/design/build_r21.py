# Run from content/relics:  py -I -X utf8 design/build_r21.py
import json, sys, hashlib
from fractions import Fraction
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import r21_data as D

R20 = HERE
P = json.loads((R20 / 'families.json').read_text(encoding='utf-8'))
BIND = json.loads((R20 / 'conditions.json').read_text(encoding='utf-8'))
FUNCS = json.loads((R20 / 'functions.json').read_text(encoding='utf-8'))
G = D.GRADES

design = {f['familyId']: f for f in P['native']['designFamilies']}
axis_rows = {}
for r in P['balance']['numericalRows']:
    axis_rows.setdefault(r['axisId'], {})[r['quality']] = r['value']
axis_name = {r['axisId']: r['name'] for r in P['balance']['numericalRows']}
summ = {}
for b in BIND['bindings']:
    for t in b['templates']:
        s = t.get('playerSummary')
        if s and s not in summ.setdefault(b['familyId'], []):
            summ[b['familyId']].append(s)
contract = {}
for c in FUNCS['candidates']:
    if c.get('functional_family'):
        contract[c['functional_family']] = c

def colour_of(fid):
    if fid in D.GREEN: return '绿'
    if fid in D.YELLOW: return '黄'
    if fid in D.BLUE: return '蓝'
    return '红'

def r20_budget(fid):
    ac = design.get(fid, {}).get('attackClass') or ''
    if ac.startswith('常驻攻击'): return '常驻攻击'
    if ac.startswith('条件攻击'): return '条件攻击'
    return '无'

def r20_values(fid, grades):
    x = design.get(fid, {})
    axes = [a for a in (x.get('balanceAxes') or []) if a in axis_rows]
    if axes:
        return {axis_name[a]: [axis_rows[a].get(G[q - 1]) if q in grades else None for q in range(1, 7)] for a in axes}, None
    if fid in summ:
        return None, '；'.join(summ[fid])
    if fid in contract:
        c = contract[fid]
        return None, (c.get('playerText') or '').replace('\n', ' ') + f'（合同 {c["id"]}）'
    return None, x.get('proposedEffect') or ''

lines = []
for f in P['family_index']:
    pe = f['poolEligibility']
    if pe.get('category') != 'ordinary_design_pool':
        continue
    fid = f['familyId']
    if fid in D.REMOVED:
        continue
    grades = list(pe['qualities'])
    vals, text = r20_values(fid, grades)
    row = dict(id=fid, colour=colour_of(fid), name=f['name'], slot=pe['slot'], grades=grades,
               budget=r20_budget(fid), values=vals, text=text, status='r20', source='r20')
    if fid in D.CHANGED:
        ch = D.CHANGED[fid]
        row.update(name=ch['name'], values=ch['values'], text=None, budget=ch['budget'], status='改',
                   mechanism=ch['mechanism'], source=ch['source'], r20_grades=grades, grades_note=ch.get('grades_note'))
        row['grades'] = ch['grades']
    lines.append(row)
for fid, n in D.NEW.items():
    lines.append(dict(id=fid, colour=n['colour'], name=n['name'], slot=n['slot'], grades=n['grades'],
                      budget=n['budget'], values=n['values'], text=None, status='新',
                      mechanism=n['mechanism'], balance=n.get('balance'), source=n['source']))

# values C (integers, every VI above vanilla) and the merged lines' names, over everything above
for l in lines:
    if l['id'] in D.V31_VALUES:
        old = l['values'] or {}
        l['values'] = {k: [None if old.get(k) and old[k][i] is None else v for i, v in enumerate(a)] for k, a in D.V31_VALUES[l['id']].items()}
        l['source'] = (l.get('source') or '') + '；' + D.V31_SOURCE + '：数值 C'
    if l['id'] in D.V31_NAMES:
        l['name'] = D.V31_NAMES[l['id']]
        l['source'] = (l.get('source') or '') + '；' + D.V31_SOURCE + '：合并'
# two more merges at the natives' own values; the absorbed line's value arrays ride along
_by = {l['id']: l for l in lines}
for l in lines:
    if l['id'] in D.V31B_TAKE_VALUES:
        l['values'] = dict(l['values'] or {}, **(_by[D.V31B_TAKE_VALUES[l['id']]]['values'] or {}))
    if l['id'] in D.V31B_NAMES:
        l['name'] = D.V31B_NAMES[l['id']]
        l['source'] = (l.get('source') or '') + '；' + D.V31B_SOURCE
# defence values (merged into the existing arrays), quest names, 低血 merge
for l in lines:
    if l['id'] in D.V31C_VALUES:
        l['values'] = {k: v for k, v in dict(l['values'] or {}, **D.V31C_VALUES[l['id']]).items() if k not in D.V31C_DROP.get(l['id'], ())}
        l['source'] = (l.get('source') or '') + '；' + D.V31C_SOURCE + '：防御／数值'
_by = {l['id']: l for l in lines}
for l in lines:
    if l['id'] in D.V31C_TAKE_VALUES:
        l['values'] = dict(l['values'] or {}, **(_by[D.V31C_TAKE_VALUES[l['id']]]['values'] or {}))
    if l['id'] in D.V31C_NAMES:
        l['name'] = D.V31C_NAMES[l['id']]
        l['source'] = (l.get('source') or '') + '；' + D.V31C_SOURCE + '：任务化／合并'
# 低血减伤 of the merged line: its own value (per copy, multiplied) instead of NF-7012300's
for l in lines:
    if l['id'] in getattr(D, 'V63_VALUES', {}):
        l['values'] = dict(l['values'] or {}, **D.V63_VALUES[l['id']])
        l['source'] = (l.get('source') or '') + '；' + D.V63_SOURCE
# the ailment line names its three ailments
for l in lines:
    if l['id'] in D.V31I_NAMES:
        l['name'] = D.V31I_NAMES[l['id']]
        l['source'] = (l.get('source') or '') + '；' + D.V31I_SOURCE + '：改名'
    if l['id'] in D.V31O_NAMES:
        l['name'] = D.V31O_NAMES[l['id']]
        l['source'] = (l.get('source') or '') + '；' + D.V31O_SOURCE
# split back into the game's three; 腐败 / 冻伤 right after 中毒 (saves keep fids, the order is free)
for _fid in ('NF-6260400', 'NF-6260300'):
    _row = lines.pop(next(k for k, l in enumerate(lines) if l['id'] == _fid))
    lines.insert(next(k for k, l in enumerate(lines) if l['id'] == 'NF-6260000') + 1, _row)
# 持续恢复血量 takes the low-HP regen as its second number; 血量偏低时，提升减伤率 (NF-7012300) shows 20 per copy
_by = {l['id']: l for l in lines}
for l in lines:
    hit = False
    if l['id'] in getattr(D, 'V65_TAKE_VALUES', {}):
        src, key, new = D.V65_TAKE_VALUES[l['id']]; assert new not in (l['values'] or {})
        l['values'] = dict(l['values'] or {}, **{new: list(_by[src]['values'][key])}); hit = True
    if l['id'] in getattr(D, 'V65_VALUES', {}):
        l['values'] = dict(l['values'] or {}, **D.V65_VALUES[l['id']]); hit = True
    if l['id'] in getattr(D, 'V65_NAMES', {}):
        l['name'] = D.V65_NAMES[l['id']]; hit = True
    if hit: l['source'] = (l.get('source') or '') + '；' + D.V65_SOURCE
# 〈武器大类〉攻击 also lowers stamina use while a weapon of the class is in hand (rows: build_catalog; Core RelicSystem.h)
for l in lines:
    if l['id'] in getattr(D, 'V67_NAMES', {}):
        l['name'] = D.V67_NAMES[l['id']]; l['source'] = (l.get('source') or '') + '；' + D.V67_SOURCE

# ---------------------------------------------------------------- checks
checks = []
def check(name, ok, detail=''):
    checks.append(dict(check=name, ok=bool(ok), detail=detail))

ids = [l['id'] for l in lines]
names = [l['name'] for l in lines]
check('家族 ID 不重复', len(ids) == len(set(ids)))
check('词条名不重复', len(names) == len(set(names)), [n for n in names if names.count(n) > 1])
r20_ord = {f['familyId'] for f in P['family_index'] if f['poolEligibility'].get('category') == 'ordinary_design_pool'}
check('删除项都在 r20 普通池里', set(D.REMOVED) <= r20_ord, sorted(set(D.REMOVED) - r20_ord))
check('删除项不在 r21', not (set(D.REMOVED) & set(ids)))
check('改动项都在 r20 普通池里', set(D.CHANGED) <= r20_ord, sorted(set(D.CHANGED) - r20_ord))
check('新增项不和 r20 重名／重 ID', not (set(D.NEW) & set(design)) and not ({n['name'] for n in D.NEW.values()} & {f['name'] for f in P['family_index']}))
check('颜色名单里没有不存在的家族', (set(D.GREEN) | set(D.YELLOW) | set(D.BLUE)) - set(D.REMOVED) <= set(ids),
      sorted((set(D.GREEN) | set(D.YELLOW) | set(D.BLUE)) - set(D.REMOVED) - set(ids)))
check('颜色名单不重叠', not (set(D.GREEN) & set(D.YELLOW) or set(D.GREEN) & set(D.BLUE) or set(D.YELLOW) & set(D.BLUE)))
check('每条都有颜色', all(l['colour'] in '红绿黄蓝' for l in lines))
check('槽位只有 function／numeric', all(l['slot'] in ('function', 'numeric') for l in lines))
check('攻击名额只有 常驻攻击／条件攻击／无', all(l['budget'] in ('常驻攻击', '条件攻击', '无') for l in lines))
check('攻击名额只在数值槽', all(l['budget'] == '无' or l['slot'] == 'numeric' for l in lines),
      [l['id'] for l in lines if l['budget'] != '无' and l['slot'] != 'numeric'])
bad = []
for l in lines:
    if l['status'] == 'r20':
        continue
    for k, arr in l['values'].items():
        if len(arr) != 6: bad.append((l['id'], k, '长度'))
        for q in range(1, 7):
            if (q in l['grades']) != (arr[q - 1] is not None): bad.append((l['id'], k, G[q - 1]))
        got = [v for v in arr if v is not None]
        if any(isinstance(v, (int, float)) and isinstance(w, (int, float)) and w < v for v, w in zip(got, got[1:])):
            if not k.startswith(('每几级', '间隔')): bad.append((l['id'], k, '品阶越高反而变差'))   # 这两种越小越好
check('新增／改动项每个可出品阶都有数值、其余为空、随品阶不变差', not bad, bad)
check('改动项品阶和 r20 一致，或写了原因', all(l['grades'] == l['r20_grades'] or l.get('grades_note') for l in lines if l['status'] == '改'),
      [(l['id'], l['r20_grades'], l['grades']) for l in lines if l['status'] == '改' and l['grades'] != l['r20_grades'] and not l.get('grades_note')])
check('新增／改动项都写了做法和来源', all(l.get('mechanism') and l.get('source') for l in lines if l['status'] != 'r20'))
gaps = []
for q in range(1, 7):
    for c in '红绿黄蓝':
        fn = sum(1 for l in lines if l['colour'] == c and l['slot'] == 'function' and q in l['grades'])
        nu = sum(1 for l in lines if l['colour'] == c and l['slot'] == 'numeric' and q in l['grades'])
        if fn < 1 or nu < 1: gaps.append((G[q - 1], c, fn, nu))
check('颜色规则可生成：每个品阶每种颜色至少 1 特色＋1 数值', not gaps, gaps)
eng = {}
for e, t, lo, hi, st, u, n in D.CORE_TUNINGS:
    eng.setdefault(e, []).append(t)
check('核心遗物每个引擎 5～8 条调律', all(5 <= len(v) <= 8 for v in eng.values()), {k: len(v) for k, v in eng.items()})   # 少年得志／苦行 8
check('核心遗物引擎都有固有说明', set(eng) == set(D.CORE_INHERENT))
badt = []
for e, t, lo, hi, st, u, n in D.CORE_TUNINGS:
    span = (Fraction(str(hi)) - Fraction(str(lo))) / Fraction(str(st))
    if hi < lo or span.denominator != 1: badt.append((e, t))
check('调律范围合法、两端落在步长上', not badt, badt)
check('调律同引擎不重名', all(len(v) == len(set(v)) for v in eng.values()))
missing = [(k, n) for k, v in D.NIGHTLORD_LINES.items() for n, _ in v if n not in names]
check('夜王特色词条都在词条池里', not missing, missing)
check('结算件数随打到哪一步不减少', all(list(r[3:]) == sorted(r[3:]) for r in D.SETTLEMENT), [r[0] for r in D.SETTLEMENT if list(r[3:]) != sorted(r[3:])])

# ---------------------------------------------------------------- outputs
def fmt(v):
    if v is None: return '—'
    return ('%g' % v) if isinstance(v, (int, float)) else str(v)

def value_text(l):
    if l['values']:
        parts = []
        for k, arr in l['values'].items():
            got = [a for a in arr if a is not None]
            if len(set(map(str, got))) == 1:
                parts.append(f'{k} {fmt(got[0])}')
            else:
                parts.append(f'{k} ' + '/'.join(fmt(a) for a in arr if a is not None))
        return '；'.join(parts)
    return (l['text'] or '').replace('|', '／')

out = HERE / 'r21-lines.json'
out.write_text(json.dumps(dict(revision='r21', base='families.json',
                               colourRule=D.COLOUR_RULE, lines=lines,
                               core=dict(rules=D.CORE_RULES, inherent=D.CORE_INHERENT,
                                         tunings=[dict(engine=e, text=t, lo=lo, hi=hi, step=st, unit=u, note=n)
                                                  for e, t, lo, hi, st, u, n in D.CORE_TUNINGS]),

                               settlement=[dict(run=r[0], nativeRow=r[1], tier=r[2], expected=list(r[3:])) for r in D.SETTLEMENT],
                               nightlordLines={k: [dict(name=n, param=p, id=next((l['id'] for l in lines if l['name'] == n), None))
                                                   for n, p in v] for k, v in D.NIGHTLORD_LINES.items()}),
                    ensure_ascii=False, indent=1), encoding='utf-8')


fail = [c for c in checks if not c['ok']]
src = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in
       [R20 / 'families.json', R20 / 'conditions.json',
        R20 / 'functions.json', HERE / 'r21_data.py']}
(HERE / 'r21-checks.json').write_text(json.dumps(dict(checks=checks, sources=src), ensure_ascii=False, indent=1), encoding='utf-8')
print(f'{len(checks) - len(fail)}/{len(checks)} checks ok')
for c in fail:
    print('FAIL', c['check'], json.dumps(c['detail'], ensure_ascii=False)[:400])
sys.exit(1 if fail else 0)
