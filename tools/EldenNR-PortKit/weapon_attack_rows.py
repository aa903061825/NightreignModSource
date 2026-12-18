"""weapon_attack_rows.py — 按武器类 + 动作找实际打到的 AtkParam_Pc 行，可直接出按比例改数值的 PARAM_ROWS 计划。

用法（py -3）：
  weapon_attack_rows.py --types 5,7,41 --anims jump [--scale 1.12] [--out <dir>] [--no-reach]
  --types   EquipParamWeapon.wepType，逗号分隔（5 大剑 7 特大剑 41 特大武器 19 大斧 23 大锤 11 大曲剑 …）
  --anims   预设 jump（31030–31290 单手、33030–33290 双手、34530–34590 双持），或区间 30000-30090,32000-32090（步长 10）
  --scale   五项伤害动作值 atkPhys/Mag/Fire/Thun/DarkCorrection 的倍率；给了就写 <out>/param-plan.json（ComponentReplay PARAM_ROWS 行）
  --fields  要乘的字段，默认五项伤害动作值
  --no-reach 不做"别的武器会不会打到这些行"的全武器检查

检查步骤
- 基底 = 本地输入包，regulation 与 c0000*.anibnd 取各自最上层。
- 每把武器的 TAE 层：sp 组 + 单/双手动作组；英雄另算一套（heroMovesetOverrideID + heroBehaviorVariationID）。
- Type1 攻击事件（跳过 AttackType 62/64、StateInfo 32070 = 移植 TAE ≥3 m 那套，HKS 只给 32069）按游戏查表：
  英雄 V → 武器 V → V//100*100；四位数判定 = 表×1e8+V×1000+后三位 → 表×1e8+后三位。Type2（子弹）只列出不改。
- TAE 事件按成员 SHA-256 缓存在 cache/TaeJudgeEvents-v2：每个动作存 Type 1/2/307 的判定（没有就是空表，照样遮住下层同号动作），
  ImportOtherAnim 存引用目标（组×1e6+动作），读取时顺着引用取事件。基底换了也只重读变过的 TAE。
- reach：对候选行，扫全部武器的全部动作，列出范围外武器打到同一行的地方（全局表行、类基底回落、共用行）。
"""
import argparse, hashlib, json, subprocess, sys, tempfile
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import portkit as pk
import port_gates
import weapon_nr

PROJECT = pk.PROJECT
sys.path.insert(0, str(PROJECT / 'tools/EldenNR-ComponentReplay'))
import os

CACHE = PROJECT / 'cache/TaeJudgeEvents-v2'
BINDERS = ['c0000.anibnd.dcx', 'c0000_a9x.anibnd.dcx', 'c0000_a2x.anibnd.dcx', 'c0000_a3x.anibnd.dcx', 'c0000_a4x.anibnd.dcx',
           'c0000_a5x.anibnd.dcx', 'c0000_a6x.anibnd.dcx', 'c0000_a7x.anibnd.dcx', 'c0000_dlc01.anibnd.dcx']
PRESETS = {'jump': [(31030, 31290), (33030, 33290), (34530, 34590)]}
DMG = ['atkPhysCorrection', 'atkMagCorrection', 'atkFireCorrection', 'atkThunCorrection', 'atkDarkCorrection']
WEP_FIELDS = ['wepType', 'behaviorVariationId', 'wepmotionCategory', 'spAtkcategory', 'wepmotionOneHandId', 'wepmotionBothHandId',
              'heroID', 'heroBehaviorVariationID', 'heroMovesetOverrideID']
ATK_FIELDS = DMG + ['atkPhys', 'atkMag', 'atkFire', 'atkThun', 'atkDark', 'isAddBaseAtk'] + [f'subCategory{i}' for i in range(1, 6)]


def base_inputs():
    package = Path(os.environ.get('NR_PACKAGE', PROJECT / 'inputs/package'))
    src = dict(packageManifestProjectRelative=package / 'package.json', overlayProjectRelative=package / 'overlay', packageId=package.name)
    man = json.loads((PROJECT / src['packageManifestProjectRelative']).read_text('utf-8-sig'))
    layers = [PROJECT / src['overlayProjectRelative']] + [PROJECT / x['sourceProjectRelative'] for x in reversed(man.get('preloadPackages', []))]
    reg = next(d / 'regulation.bin' for d in layers if (d / 'regulation.bin').is_file())
    anis = [next(d / 'chr' / b for d in layers if (d / 'chr' / b).is_file()) for b in BINDERS
            if any((d / 'chr' / b).is_file() for d in layers)]
    return src, reg, anis


class Taes:
    """Category → {anim: [[type, judge, state, attackType], ...]} from the first binder holding a<cat>.tae, cached by member SHA.
    Every animation is kept (an empty list still shadows the same anim in lower layers); ImportOtherAnim stubs are followed."""

    def __init__(self, anis, work):
        self.work = Path(work); self.anis = anis
        self.members = [(a, port_gates.memberlist(a, self.work / 'members')) for a in anis]
        self.mem = {}

    def locate(self, cat):
        for a, members in self.members:
            name = weapon_nr.tae_member_name(cat, members) if 0 <= cat < 100 else f'a{cat:02d}.tae'
            if name in members:
                return a, name, members[name]['Sha256'].lower()
        return None

    def prefetch(self, cats):
        cats = set(cats)
        while True:
            self._fetch(cats)
            more = {v['import'] // 1000000 for c in cats if self.locate(c) for v in self.raw(c).values()
                    if isinstance(v, dict)} - cats
            if not more:
                return
            cats |= more

    def raw(self, cat):
        hit = self.locate(cat)
        return {} if hit is None else pk.load_json(CACHE / f'{hit[2]}.json')

    def _fetch(self, cats):
        todo = defaultdict(list)
        for c in set(cats):
            hit = self.locate(c)
            if hit and not (CACHE / f'{hit[2]}.json').is_file():
                todo[hit[0]].append(hit)
        if not todo:
            return
        CACHE.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=self.work) as tmp:
            jobs = []
            for a, hits in todo.items():
                out = Path(tmp) / hashlib.sha1(str(a).encode()).hexdigest()[:8]
                subprocess.run([str(PROJECT / weapon_nr.BINDER_TOOL), 'extractmembers', str(a), str(out), str(out / 'report.json')]
                               + sorted({h[1] for h in hits}), check=True, capture_output=True)
                jobs += [(out / h[1], h[2]) for h in hits]

            def one(job):
                tae, sha = job
                dump = tae.with_suffix('.json')
                subprocess.run([str(PROJECT / weapon_nr.TAE_TOOL), 'tae', str(tae), str(PROJECT / weapon_nr.TAE_TEMPLATE), str(dump)],
                               check=True, capture_output=True)
                ev = {}
                for an in pk.load_json(dump)['Tae']['Animations']:
                    rows = [[e['Type'], int(p['BehaviorJudgeID']), int(p.get('StateInfo') or 0), p.get('AttackType', p.get('PCBehaviorType'))]
                            for e in an['Events'] for p in [e.get('Parameters') or {}]
                            if e['Type'] in (1, 2, 307) and 'BehaviorJudgeID' in p]
                    imp = an.get('ImportedAnimation')
                    ev[str(an['ID'])] = {'import': int(imp)} if an.get('MiniHeader') == 'ImportOtherAnim' and imp else rows
                part = CACHE / f'{sha}.json.part'
                part.write_text(json.dumps(ev, separators=(',', ':')), 'utf-8')
                part.replace(CACHE / f'{sha}.json')
            with ThreadPoolExecutor(8) as ex:
                list(ex.map(one, jobs))

    def get(self, cat, depth=0):
        """{anim: events}; stubs resolved to the imported action's events ([] if the target is missing)."""
        if cat not in self.mem:
            self.prefetch([cat])
            raw = {int(k): v for k, v in self.raw(cat).items()}
            self.mem[cat] = raw
            for anim, v in raw.items():
                if isinstance(v, dict):
                    tc, ta = divmod(v['import'], 1000000)
                    raw[anim] = [] if depth > 4 or tc == cat and ta == anim else self.get(tc, depth + 1).get(ta, [])
        return self.mem[cat]


def anim_set(spec):
    rngs = PRESETS.get(spec) or [tuple(int(x) for x in r.split('-')) if '-' in r else (int(r), int(r)) for r in spec.split(',')]
    return {a for lo, hi in rngs for a in range(lo, hi + 1, 10)}


def wielders(c):
    """(who, TAE layers, hero V) per way of holding the weapon."""
    ok = lambda x: pk.is_id(x) and x >= 0
    motion, sp = c['wepmotionCategory'], c['spAtkcategory']
    mot = [motion + (c.get(h) or 0) for h in ('wepmotionOneHandId', 'wepmotionBothHandId')] if ok(motion) else []
    out = [('any', [x for x in [sp] + mot if ok(x)], -1)]
    if ok(c['heroID']) and c['heroID'] > 0:
        ov = c.get('heroMovesetOverrideID')
        out.append((f"hero{c['heroID']}", [x for x in ([ov] if ok(ov) and ov > 0 else [sp]) + mot if ok(x)], c['heroBehaviorVariationID']))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--types', required=True); ap.add_argument('--anims', default='jump')
    ap.add_argument('--scale', type=float); ap.add_argument('--fields', default=','.join(DMG))
    ap.add_argument('--out', default='.'); ap.add_argument('--no-reach', action='store_true')
    a = ap.parse_args()
    types = {int(x) for x in a.types.split(',')}; anims = anim_set(a.anims)
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    src, reg, anis = base_inputs()
    print('base', src['packageId'], reg, flush=True)
    R = pk.Regulation('nr', str(reg))
    WP = {r['id']: r['cells'] for r in R.column('EquipParamWeapon', WEP_FIELDS)}
    B = {r['id']: r['cells'] for r in R.column('BehaviorParam_PC', ['refType', 'refId'])}
    taes = Taes(anis, out / '.tae-work')

    def resolve(j, V, hv):
        order = ([hv] if pk.is_id(hv) and hv > 0 else []) + [V]
        if j < 1000:
            return next((b for v in order + [V // 100 * 100] for b in [100000000 + v * 1000 + j] if b in B), None)
        t = j // 1000
        return next((b for b in [t * 100000000 + v * 1000 + j % 1000 for v in order] + [t * 100000000 + j % 1000] if b in B), None)

    def hits(wset, anim_filter):
        seen = set()
        for wid, c in sorted(WP.items()):
            if not wset(c) or not pk.is_id(c['behaviorVariationId']) or c['behaviorVariationId'] <= 0:
                continue
            for who, layers, hv in wielders(c):
                key = (c['wepType'], c['behaviorVariationId'], tuple(layers), hv)
                if key in seen:
                    continue
                seen.add(key)
                done = set()
                for cat in dict.fromkeys(layers):
                    for anim, evs in taes.get(cat).items():
                        if (anim_filter and anim not in anim_filter) or anim in done:
                            continue
                        done.add(anim)
                        for typ, j, st, at in evs:
                            if typ == 307 or j < 0 or st == 32070 or (typ == 1 and at in (62, 64)):
                                continue
                            b = resolve(j, c['behaviorVariationId'], hv)
                            yield {'wid': wid, 'type': c['wepType'], 'V': c['behaviorVariationId'], 'who': who, 'cat': cat, 'anim': anim,
                                   'event': typ, 'judge': j, 'state': st, 'beh': b,
                                   'refType': None if b is None else B[b]['refType'], 'refId': None if b is None else B[b]['refId']}

    inscope = lambda c: c['wepType'] in types
    taes.prefetch(x for c in WP.values() if inscope(c) for _, ls, _ in wielders(c) for x in ls)
    rows, bullets, unresolved = {}, [], defaultdict(int)
    for h in hits(inscope, anims):
        if h['beh'] is None:
            unresolved[(h['type'], h['V'], h['judge'])] += 1
        elif h['event'] == 1 and h['refType'] == 0:
            u = rows.setdefault(h['refId'], {'types': set(), 'V': set(), 'judges': set(), 'anims': set(), 'states': set(), 'beh': set()})
            for k, v in (('types', h['type']), ('V', h['V']), ('judges', h['judge']), ('anims', h['anim']), ('states', h['state']), ('beh', h['beh'])):
                u[k].add(v)
        else:
            bullets.append(h)
    A = {r['id']: r['cells'] for r in R.column('AtkParam_Pc', ATK_FIELDS)}
    fields = a.fields.split(',')
    table = []
    for aid in sorted(rows):
        c, u = A[aid], rows[aid]
        tags = [c[f'subCategory{i}'] for i in range(1, 6) if c[f'subCategory{i}']]
        table.append({'atk': aid, 'types': sorted(u['types']), 'V': sorted(u['V']), 'judges': sorted(u['judges']), 'anims': sorted(u['anims']),
                      'states': sorted(u['states']), 'behaviors': sorted(u['beh']), 'tags': tags, 'values': {k: c[k] for k in fields},
                      'zeroDamage': not any(c[k] for k in DMG), 'flat': bool(c['isAddBaseAtk'] or any(c[k] for k in ('atkPhys', 'atkMag', 'atkFire', 'atkThun', 'atkDark')))})
    reach = {}
    if not a.no_reach and table:
        cand = {t['atk'] for t in table if not t['zeroDamage']}
        taes.prefetch(x for c in WP.values() if not inscope(c) for _, ls, _ in wielders(c) for x in ls)
        for h in hits(lambda c: not inscope(c), None):
            if h['refType'] == 0 and h['refId'] in cand and h['event'] == 1:
                reach.setdefault(str(h['refId']), set()).add((h['type'], h['V'], h['who'], h['cat'], h['anim'], h['judge']))
        reach = {k: sorted(v)[:20] for k, v in reach.items()}
    report = {'base': src['packageId'], 'regulation': str(reg), 'types': sorted(types), 'anims': a.anims, 'rows': table,
              'bullets': bullets[:200], 'unresolved': [list(k) + [n] for k, n in sorted(unresolved.items())], 'outOfScopeReach': reach}
    (out / 'attack-rows.json').write_text(json.dumps(report, ensure_ascii=False, indent=1) + '\n', 'utf-8')
    if a.scale:
        num = round(a.scale * 1000)
        sc = lambda x: (x * num * 2 + 1000) // 2000 if isinstance(x, int) else round(x * a.scale, 3)
        plan = [{'table': 'AtkParam_Pc', 'rowId': t['atk'], 'occurrence': 0, 'operation': 'modified',
                 'fields': [{'field': k, 'before': v, 'after': sc(v)} for k, v in t['values'].items() if sc(v) != v]}
                for t in table if not t['zeroDamage'] and str(t['atk']) not in reach]
        plan = [p for p in plan if p['fields']]
        (out / 'param-plan.json').write_text(json.dumps(plan, ensure_ascii=False, indent=1) + '\n', 'utf-8')
        print('plan rows', len(plan), 'cells', sum(len(p['fields']) for p in plan))
    print('rows', len(table), 'zero-damage', sum(t['zeroDamage'] for t in table), 'bullets', len(bullets),
          'unresolved judges', len(unresolved), 'out-of-scope reach', len(reach), '->', out / 'attack-rows.json')
    for k, v in reach.items():
        print('  REACH atk', k, v[:3])


if __name__ == '__main__':
    main()
