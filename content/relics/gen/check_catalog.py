# 生成结果核对（）：
#   1. Core 会挂的每个 SpEffect（RelicCatalog.generated.h：kIds、轴行、触发、据点、核心遗物合计行）都有那一行：
#      遗物号段（89790000 起）查 out/reg-config.json 的新行，其余查底包导出；新行的来源行和指向的 SpEffect 也要在。
#   2. 原生行带 invocationConditionsStateChange（要角色身上有某个 stateInfo 才生效）的，列出提供该状态的行，
#      只靠某个英雄护具效果提供的＝只对那个英雄生效。
#   3. additionalCharacterSkillUse（技艺次数）：每条词条挂上的合计，和全部词条合计。
# 底包导出：InspectParamRows nr <regulation.bin> <NR Defs> SpEffectParam '*' <json>
#   "stateInfo,effectEndurance,spCategory,additionalCharacterSkillUse,invocationConditionsStateChange1,
#    invocationConditionsStateChange2,invocationConditionsStateChange3,isDisableNetSync"
# 用法：py -3 gen/check_catalog.py [底包导出.json]
import json, re, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
IMPL = HERE.parent
OUT = IMPL / 'out'
DUMP = Path(sys.argv[1]) if len(sys.argv) > 1 else IMPL / 'data/sp-ids.json'
LO, HI = 89790000, 89800000

base = {}
for r in json.load(open(DUMP, encoding='utf-8'))['rows']:
    base[r['id']] = dict(name=r['name'], **{c['internalName']: c['value'] for c in r['cells']})
ops = json.load(open(OUT / 'reg-config.json', encoding='utf-8'))['operations']
new = {}   # (param, id) -> op
for o in ops: new[(o['targetParam'], o['targetRowId'])] = o
def exists(i):
    if LO <= i < HI: return ('SpEffectParam', i) in new
    return i in base

h = (OUT / 'RelicCatalog.generated.h').read_text('utf-8')
def arr(name):
    m = re.search(r'%s\[\] = \{(.*?)\};' % name, h, re.S); return [int(x) for x in re.findall(r'-?\d+', m.group(1))]
put = {}   # id -> where
for i in arr('kIds'): put.setdefault(i, 'kIds')
for m in re.finditer(r' \{"(\w+)",(\d),(\d+),(\d+),(\d+),(-?\d+)\},', h):
    key, kind, b, off, n = m.group(1), int(m.group(2)), int(m.group(3)), int(m.group(4)), int(m.group(5))
    for i in range(n):
        if kind == 0: put.setdefault(b + i, f'axis {key}')
        else:
            for k in range(6): put.setdefault(b + i * 6 + k, f'axis {key}')
for t in re.findall(r'\{(\d+),(\d+),(\d+)\}', re.search(r'kTrig\[\] = \{(.*?)\};', h).group(1)):
    for x in t[:2]:
        if int(x): put.setdefault(int(x), 'kTrig')
for m in re.finditer(r'kEng(\w+) = \{(\d+)u,(\d+),(\d+)\}', h):
    b, lo, hi = int(m.group(2)), int(m.group(3)), int(m.group(4))
    for i in range(hi - lo + 1): put.setdefault(b + i, f'engine {m.group(1)}')
for b, n in re.findall(r'\{(\d+)u,(\d+)\}', re.search(r'kOutpost\[4\] = \{(.*?)\};', h).group(1)):
    for i in range(int(n)): put.setdefault(int(b) + i, 'outpost')

bad = []
missing = sorted(i for i in put if not exists(i))
for i in missing: bad.append(f'Core 会挂 {i}（{put[i]}）：没有这一行')
# new rows: their source row and the SpEffects they point at
REF = re.compile(r'(SpEffect|spEffect|Occurrence|replace|applyId|accumuOverFireId)')
for (p, t), o in new.items():
    src = o['sourceRowId']
    if p == 'SpEffectParam' and not (src in base if not LO <= src < HI else ('SpEffectParam', src) in new):
        bad.append(f'新行 {t} 的来源 {src} 不存在')
    for k, v in o['fieldOverrides'].items():
        if p in ('SpEffectParam', 'Bullet') and isinstance(v, int) and v > 0 and REF.search(k) and 'Text' not in k and 'vfx' not in k.lower():
            if not exists(v): bad.append(f'新行 {p} {t}.{k} = {v}：没有这一行')

cat = json.load(open(OUT / 'relic_catalog.json', encoding='utf-8'))
def line_ids(e):
    ef = e['effect']; s = set()
    if ef['type'] == 'native':
        for v in ef['variants']:
            for g in v['sp'].values(): s |= set(g)
    if ef['type'] == 'cond':
        s |= set(ef['roots'])
        for c in (ef.get('clones') or {}).values(): s |= set(c)
    for k in ('markers', 'payloads'): s |= set(ef.get(k) or ())
    if ef['type'] == 'core' and ef['mech'] == 'sortie2101': s |= {sp for _, sp in ef['variants']}
    return s
def fields(i):
    if LO <= i < HI:
        o = new.get(('SpEffectParam', i))
        if not o: return {}
        f = dict(fields(o['sourceRowId'])); f.update(o['fieldOverrides']); return f
    return base.get(i, {})

# 2. hero-gated rows
providers = {}
for i, f in base.items():
    if f.get('stateInfo'): providers.setdefault(f['stateInfo'], []).append(i)
gated = []
for e in cat['lines']:
    for i in sorted(line_ids(e)):
        f = fields(i)
        for k in ('invocationConditionsStateChange1', 'invocationConditionsStateChange2', 'invocationConditionsStateChange3'):
            st = f.get(k, 0)
            if st and st > 0:
                pv = providers.get(st, [])
                names = [base[p]['name'] for p in pv[:4]]
                hero = pv and all(re.match(r'\[Armor Effect\] \w+: Apply StateInfo', n or '') for n in names)
                gated.append((e['id'], i, st, hero, names))
# 3. skill uses
skill = []
for e in cat['lines']:
    ids = line_ids(e)
    n = sum(fields(i).get('additionalCharacterSkillUse', 0) or 0 for i in ids if fields(i).get('additionalCharacterSkillUse'))
    if n: skill.append((e['id'], e.get('pool', True), n, sorted(i for i in ids if fields(i).get('additionalCharacterSkillUse'))))

print(f'Core 会挂的行 {len(put)}，新行 {len(new)}，底包 {DUMP.name} {len(base)} 行')
for e in gated:
    print(f'条件行 {e[0]}: {e[1]} 要 stateInfo {e[2]}' + ('（只有英雄护具效果提供＝限一名英雄）' if e[3] else '') + f' 提供者 {e[4]}')
for fid, pool, n, ids in skill:
    print(f'技艺次数 {fid}{"" if pool else "（不进池）"}: 全部挂上 +{n}  {ids}')
for b in bad: print('错误', b)
hero_only = [e for e in gated if e[3]]
over = [s for s in skill if s[2] > 1]
print('结果', 'PASS' if not bad and not over and not hero_only else 'FAIL',
      f'缺行 {len(bad)}，限英雄的条件行 {len(hero_only)}，技艺次数超过 +1 的词条 {len(over)}')
sys.exit(1 if bad or over or hero_only else 0)
