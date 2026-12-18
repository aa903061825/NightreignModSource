"""Read-only weapon animation, clip and variable identity gates.

All cache keys bind the actual input bytes. Reports belong to the caller's Work.
"""
from __future__ import annotations
import hashlib
from functools import lru_cache
import importlib.util
import json
import marshal
import os
import re
import subprocess
import sys
import zlib
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[2]
BINDER = PROJECT / 'tools/BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe'
EXACT = PROJECT / 'tools/EldenNR-HavokExactCmsgRouteTool/bin/Release/net8.0/EldenNR-HavokExactCmsgRouteTool.exe'
HKCLI = PROJECT / 'tools/HKLib.CLI-0.13/HKLib.CLI.exe'
NRREG = PROJECT / 'tools/HKLib.CLI-0.13/Res/HavokTypeRegistry20180100_Nightreign.xml'
ERREG = PROJECT / 'tools/HKLib.CLI-0.13/Res/HavokTypeRegistry20180100.xml'
HAVOK_SEMANTIC = PROJECT / 'tools/HavokAnimationMirror/Bake-AnimationMirror.py'
SEMANTIC_CACHE = PROJECT / 'cache/AnimationSemanticCache-v1'
SEMANTIC_CACHE_DAYS = 7
HKCLI_CODE = ('HKLib.CLI.exe', 'HKLib.CLI.dll', 'HKLib.dll', 'HKLib.Reflection.dll', 'HKLib.Serialization.dll')

@lru_cache(maxsize=4096)
def _digest(path, size, ticks):
    with Path(path).open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()

def digest(path):
    path=Path(path).resolve();st=path.stat()
    return _digest(str(path),st.st_size,st.st_mtime_ns)

def read(path):
    return json.loads(Path(path).read_text(encoding='utf-8-sig'))

def save(path, data):
    path = Path(path); path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding='utf-8')

def run(args):
    r = subprocess.run([str(x) for x in args], capture_output=True, text=True, encoding='utf-8', errors='replace')
    if r.returncode:
        raise RuntimeError(f'{args[0]} ({r.returncode}): {r.stderr[-1600:]} {r.stdout[-800:]}')

@lru_cache(maxsize=256)
def _memberlist(binder, work, sha):
    Path(work).mkdir(parents=True, exist_ok=True)
    out = Path(work) / (sha + '-members.json')
    if not out.exists(): run([BINDER, 'memberlist', binder, out, 'shortname'])
    data = read(out)
    return {m['Name']: m for m in data['Members']}

def memberlist(binder, work):
    return _memberlist(str(binder),str(work),digest(binder))

def extract(binder, name, work):
    root = Path(work) / digest(binder)
    dest = root / name
    if not dest.exists():
        run([BINDER, 'extractmembers', binder, root, root / (name + '-extract.json'), name])
    return dest

@lru_cache(maxsize=4)
def _semantic_module(sha):
    spec = importlib.util.spec_from_file_location('portkit_havok_semantic', HAVOK_SEMANTIC)
    mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)
    return mod

def semantic_module():
    return _semantic_module(digest(HAVOK_SEMANTIC))

def semantic_key(member, compendium, registry):
    """Typed animation values are a pure function of the member bytes, the
    compendium bytes, the registry, HKLib.CLI and the semantic reader. Binder
    digests change on every rebase while most members stay byte-identical."""
    sha = (member or {}).get('Sha256', '').lower()
    comp = None if compendium is None else compendium.get('Sha256', '').lower()
    if not sha or comp == '': return None
    inputs = dict(member=sha, compendium=comp, registry=digest(registry),
                  converter={n: digest(HKCLI.parent / n) for n in HKCLI_CODE},
                  reader=digest(HAVOK_SEMANTIC), python=list(sys.version_info[:2]), marshal=marshal.version)
    return hashlib.sha256(json.dumps(inputs, sort_keys=True).encode()).hexdigest()

def _semantic_path(key):
    return SEMANTIC_CACHE / key[:2] / (key + '.marshal.z')

def load_semantic(key):
    path = _semantic_path(key)
    try: data = path.read_bytes()
    except FileNotFoundError: return None, False
    try: value = marshal.loads(zlib.decompress(data))
    except (zlib.error, EOFError, ValueError, TypeError): return None, False
    try: os.utime(path)  # retention counts from last use
    except OSError: pass
    return value, True

@lru_cache(maxsize=None)
def _prune_semantic_cache(root):
    """Same rule as PortKit/cache/assets: entries unused for 7 days go."""
    import time
    cutoff = time.time() - SEMANTIC_CACHE_DAYS * 86400
    for entry in Path(root).glob('*/*'):
        try:
            if entry.stat().st_mtime < cutoff: entry.unlink()
        except OSError: pass

def store_semantic(key, value):
    try: data = zlib.compress(marshal.dumps(value), 1)
    except ValueError: return
    _prune_semantic_cache(str(SEMANTIC_CACHE))
    path = _semantic_path(key); path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_name(f'{path.name}.{os.getpid()}.writing')
    temp.write_bytes(data); os.replace(temp, path)

def effective_file(roots, relative):
    return next((Path(r) / relative for r in roots if r and (Path(r) / relative).is_file()), None)

def native_animation_root(work, names=None, game_kind='nr'):
    """Selectively read native data3; archive inputs remain read-only."""
    cfg=read(PROJECT/'tools/ERR-Port-Catalog/comparison-sources.json')
    game=Path(cfg['nativeRoot']) if game_kind=='nr' else Path(read(PROJECT/'tools/ERR-Port-Catalog/sources.json')['contentSource']['officialGameRoot'])
    st=(game/'data3.bhd').stat()  # 目录名带 data3 的大小和时间：游戏更新后不复用旧提取（缓存全项目共用）
    root=Path(work)/(('native' if game_kind=='nr' else 'native-er')+f'-{st.st_size:x}-{st.st_mtime_ns:x}')
    keys=PROJECT/('tools/Nuxe-1.2.0/Nuxe 1.2.0/res/BinderKeys/'+('EldenRingNightreign_PC' if game_kind=='nr' else 'EldenRing_PC'))
    paths=[p.strip() for p in (keys/'Hash/data3.txt').read_text().splitlines()
           if re.fullmatch(r'/chr/c0000.*\.anibnd\.dcx',p.strip()) or
           (names is not None and Path(p.strip()).name in names)]
    if names is not None:paths=[p for p in paths if Path(p).name in names]
    missing=[p for p in paths if not (root/p.lstrip('/')).exists()]
    if missing:
        run([PROJECT/'tools/SelectiveBhdExtract/bin/Release/net8.0/SelectiveBhdExtract.exe',
             game/'data3.bhd',game/'data3.bdt',keys/'Key/data3.pem',root,*missing])
    return root

def graph_inventory(behbnd, work, tables=False, game='nr'):
    work = Path(work); work.mkdir(parents=True, exist_ok=True)
    root = work / digest(behbnd)
    graph = root / '7000500_c0000.hkx'
    if not graph.exists():
        listing = memberlist(behbnd, work)
        name = listing['c0000.hkx']['FullName']
        run([BINDER, 'extractmembersbyname', behbnd, root, root/'graph-extract.json', 'fullpath', name])
    registry=NRREG if game=='nr' else ERREG
    out = work / (digest(graph) + ('-inspect.json' if game=='nr' else '-er-inspect.json'))
    if not out.exists(): run([EXACT, 'inspect', registry, graph, out])
    data = read(out)
    if data.get('Schema') != 'EldenNR.HavokExactCmsgRouteTool.Inspect.v1':
        raise ValueError('Unexpected exact CMSG inspection schema')
    if tables:
        xml = graph.with_suffix('.xml')
        if not xml.exists(): run([HKCLI, graph, '--registry=' + str(registry)])
        tree = ET.parse(xml).getroot()
        types = {t.get('id'): t.find('name').get('value') for t in tree.findall('type')}
        objs = [o for o in tree.findall('object') if types[o.get('typeid')] == 'hkbBehaviorGraphStringData']
        if len(objs) != 1: raise ValueError('Ambiguous Behavior string table')
        record = objs[0].find('record')
        for field in ('eventNames', 'variableNames'):
            data[field] = [x.get('value', '') for x in record.find(f"field[@name='{field}']").iter('string')]
    return data

def resolve_physical(taes, cat, aid, depth=0):
    if depth >= 4: return None
    anim = (taes(cat) or {}).get(aid)
    if anim is None: return None
    imp = anim.get('PhysicalImport') or {}
    if imp.get('ImportsHKX'):
        c,i=divmod(imp['ImportHKXSourceAnimID'], 1000000)
        # Standard headers import the named HKX file directly. The referenced
        # TAE may itself import another HKX (including a valid reciprocal swap);
        # its TAE header is not followed. Shared ImportedAnimation headers below
        # import a TAE animation and therefore require recursive resolution.
        return c,i
    imported = anim.get('ImportedAnimation')
    if isinstance(imported, int) and imported > 0:
        c, i = divmod(imported, 1000000)
        if c==0:c=cat
        return resolve_physical(taes, c, i, depth + 1)
    return cat, aid

def clip_name(pair):
    return f'a{pair[0]:03d}_{pair[1]:06d}' if pair else None

def attack_event_signature(event):
    """Typed attack semantics, independent of cross-game IDs in effect payloads.

    Timing/visual/pose adaptation has separate contracts. Repeated hits and the
    StateInfo predicate are part of the attack, not optional visual metadata.
    """
    if event.get('Type') not in (1, 2):
        return None
    p = event.get('Parameters', {})
    return (event['Type'], p.get('AttackType', 0), p.get('Source', 0),
            p.get('BehaviorJudgeID'), p.get('StateInfo', 0))


def attack_event_issues(source, target, animation_id, adaptations=()):
    expected = Counter(filter(None, (attack_event_signature(e) for e in source.get('Events', []))))
    actual = Counter(filter(None, (attack_event_signature(e) for e in (target or {}).get('Events', []))))
    # Exact, reviewed per-event adaptations; never a blanket per-weapon skip.
    for entry in adaptations:
        before, after = tuple(entry['source']), entry.get('target')
        count = entry.get('count', 1)
        if not entry.get('reason') or not isinstance(count, int) or count < 1 or expected[before] < count:
            raise ValueError('Invalid/stale attack-event adaptation')
        expected[before] -= count
        if after is not None:
            if len(after) != 5 or after[0] not in (1, 2):
                raise ValueError('Invalid target attack-event signature')
            expected[tuple(after)] += count
    missing = expected - actual
    if not missing:
        return []
    return [dict(level='FAIL', check='attack-event-coverage', animationId=animation_id,
                 missing=[dict(signature=list(key), count=count) for key, count in sorted(missing.items(), key=str)],
                 message='源攻击事件、条件或重复段未完整进入目标逻辑动作；不能仅从目标残留事件反推检查范围')]


def compare_animations(source, target, source_sp, source_motion, target_sp, target_motion,
                       nodes, equivalent, dropped=(), selected_routes=None, source_exists=None,
                       selected_actions=None, event_adaptations=None, replaced=None):
    """Pure decision layer; physical equivalence is supplied by the byte-bound reader.

    replaced {logical action: source action}: a declared weaponport actionReplace (锁镰 NR's two-hand L1
    34000.. plays ER's W_AttackBothLeftSpecial 32100..); that logical stage is held to the replacing source action."""
    logical = {n['m_animId'] % 1000000 for n in nodes}
    out = []
    source_private = source(source_sp) or {} if source_sp > 0 else {}
    source_actions = dict(source(source_motion) or {})
    source_actions.update(source_private)
    replaced = {int(k): int(v) for k, v in (replaced or {}).items()}
    if any(v not in source_actions for v in replaced.values()):
        raise ValueError('Declared animation replacement has no source action')
    for aid, anim in sorted(source_actions.items()):
        from_aid = replaced.get(aid, aid)
        anim = source_actions[from_aid]
        source_stage_category = source_sp if from_aid in source_private else source_motion
        if 40000 <= aid < 50000 or aid in dropped: continue
        if selected_actions is not None and aid not in selected_actions: continue
        stage = dict(animationId=aid, name=anim.get('AnimFileName', ''), sourceCategory=source_stage_category,
                     targetCategory=target_sp)
        if from_aid != aid:
            stage['sourceAnimationId'] = from_aid
        if aid not in logical:
            out.append(dict(stage, level='INFO', check='anim-unreachable', message='NR Behavior 无该逻辑动作入口'))
            continue
        private = aid in (target(target_sp) or {})
        sp = resolve_physical(source, source_stage_category, from_aid)
        source_hkx_missing = sp is not None and source_exists is not None and not source_exists(sp)
        if source_hkx_missing:
            motion_physical = resolve_physical(source, source_motion, from_aid)
            if motion_physical is not None and source_exists(motion_physical):
                # A private TAE header with a null physical binding does not
                # suppress the engine's concrete equipment-motion fallback.
                # Only a present, exact logical-stage motion owner is used;
                # absence by itself still cannot waive a drift below.
                stage['sourceUnavailablePhysical'] = clip_name(sp)
                stage['sourceFallbackPhysical'] = clip_name(motion_physical)
                sp = motion_physical
                source_hkx_missing = False
        if selected_routes is not None:
            for category, action in sorted(selected_routes.get(aid, set())):
                out.extend(attack_event_issues(anim, (target(category) or {}).get(action), aid,
                    (event_adaptations or {}).get(str(aid), [])))
                tp = resolve_physical(target, category, action)
                routed = dict(stage, sourcePhysical=clip_name(sp), targetPhysical=clip_name(tp), privateEntry=True)
                if sp is None:
                    out.append(dict(routed, level='INFO', check='anim-source-unresolved', message='源导入链缺记录'))
                elif tp is None:
                    out.append(dict(routed, level='FAIL', check='anim-missing', message='已选择的私有路线缺目标有效动画'))
                elif sp != tp and (source_hkx_missing or not equivalent(sp, tp)):
                    out.append(dict(routed, level='FAIL', check='anim-physical-drift', message='已选择的私有路线物理与源及已验证转码不相等'))
                if source_hkx_missing:
                    out.append(dict(routed, level='INFO', check='anim-source-unresolved', message='源 TAE 直接引用的 HKX 不在有效源 Binder 集合，无法证明私有拷贝相等；仍执行缺失和漂移判定'))
            continue
        tp = resolve_physical(target, target_sp if private else target_motion, aid)
        out.extend(attack_event_issues(anim, (target(target_sp if private else target_motion) or {}).get(aid), aid,
            (event_adaptations or {}).get(str(aid), [])))
        stage.update(sourcePhysical=clip_name(sp), targetPhysical=clip_name(tp), privateEntry=private)
        if sp is None:
            out.append(dict(stage, level='INFO', check='anim-source-unresolved',
                            message='源导入链缺记录或超过4层，无法据此断言目标物理漂移'))
            continue
        if tp is None:
            out.append(dict(stage, level='FAIL', check='anim-missing', message='可达源阶段缺目标有效动画'))
        elif not private and sp and sp[0] != source_motion and tp != sp:
            out.append(dict(stage, level='FAIL', check='anim-fallback', message='源私有物理回退到普通动作'))
        elif private and sp != tp and not (not source_hkx_missing and equivalent(sp, tp)):
            # An event-group relocation may retain its accepted physical HKX
            # bank. The group number alone cannot reject a source-equivalent
            # clip; the byte-bound decoded physical comparison remains required.
            out.append(dict(stage, level='FAIL', check='anim-physical-drift', message='私有 TAE 物理与源及私有拷贝均不相等'))
        if source_hkx_missing:
            out.append(dict(stage, level='INFO', check='anim-source-unresolved', message='源 TAE 直接引用的 HKX 不在有效源 Binder 集合，无法证明私有拷贝相等；仍执行缺失和漂移判定'))
        # Without a private category (target_sp <= 0) these are the shared native selectors; their other-hero
        # clips are native routing, not a private route borrowing a foreign category.
        for node in (nodes if target_sp > 0 else ()):
            if node['m_animId'] != target_sp * 1000000 + aid: continue
            for child in node['Children']:
                table=child.get('AnimationTableValue') or ''
                name = Path(table.replace('\\','/')).stem if table else (child.get('m_animationName') or '')
                match = re.fullmatch(r'a(\d+)_(\d+)', name)
                if not match: continue
                cat = int(match[1])
                if cat not in (target_sp, target_motion) and cat >= 200 and (not sp or cat != sp[0]):
                    out.append(dict(stage, level='FAIL', check='anim-route-shared', node=node['Name'],
                                    clip=name, message='私有路线借用了其它私有类别的 clip'))
    return out

class AnimationReader:
    def __init__(self, pk, roots, work, game='nr'):
        self.pk, self.roots, self.work, self.game = pk, roots, Path(work), game
        self.cache = {}; self.physical_cache = {}
        self.physical_names = None
        self.binder = effective_file(roots, 'chr/c0000.anibnd.dcx')
        if self.binder is None: raise FileNotFoundError('Missing effective chr/c0000.anibnd.dcx')
    def tae(self, cat):
        if cat not in self.cache:
            import weapon_nr
            self.cache[cat] = weapon_nr.tae_animations(self.pk, self.binder, cat, self.work)
        return self.cache[cat]
    def has_physical(self, pair):
        """Test source membership without decoding unrelated complete animations."""
        if pair is None: return False
        if self.physical_names is None:
            binders = {}
            for root in reversed(self.roots):
                if root:
                    binders.update({b.name:b for b in (Path(root)/'chr').glob('c0000*.anibnd.dcx')})
            native = native_animation_root(self.work, None, self.game)
            # Match physical()'s existing explicit source/native lookup policy.
            banks = list(binders.values()) + list((native/'chr').glob('c0000*.anibnd.dcx'))
            self.physical_names = set().union(*(set(memberlist(b,self.work)) for b in banks))
        return clip_name(pair)+'.hkx' in self.physical_names
    def physical(self, pair):
        if pair is None: return None
        if pair in self.physical_cache: return self.physical_cache[pair]
        name = clip_name(pair) + '.hkx'
        binders = {}
        for root in reversed(self.roots):
            if root:
                binders.update({p.name:p for p in (Path(root) / 'chr').glob('c0000*.anibnd.dcx')})
        found = next((b for b in binders.values() if name in memberlist(b, self.work)), None)
        if found is None:
            # Banks are not category / 100: a1x contains native categories
            # 10..19, while DLC banks also own high special categories.
            native=native_animation_root(self.work,None,self.game)
            found=next((b for b in (native/'chr').glob('c0000*.anibnd.dcx') if name in memberlist(b,self.work)),None)
        if found is None: return None
        members = memberlist(found, self.work)
        comps = [n for n in members if n.endswith('.compendium')]
        registry = NRREG if self.game == 'nr' else ERREG
        key = semantic_key(members.get(name), members[comps[0]] if comps else None, registry)
        if key:
            result, hit = load_semantic(key)
            if hit:
                self.physical_cache[pair] = result
                return result
        clip = extract(found, name, self.work)
        xml = clip.with_suffix('.xml')
        if not xml.exists():
            args = [HKCLI, clip, '--registry=' + str(registry)]
            if comps: args.append(str(extract(found, comps[0], self.work)))
            run(args)
        result = semantic_module().semantic(xml); self.physical_cache[pair] = result
        if key: store_semantic(key, result)
        return result

def check_animation_coverage(pk, rep, cand, base, src, rev, objects, overrides, work, audit_all=False, route_profile=None):
    import weapon_nr
    audit_all = audit_all or bool(route_profile)
    if src is None:
        cfg = pk.load_json(pk.PROJECT / 'tools/ERR-Port-Catalog/sources.json')
        src = pk.Regulation('er', cfg['regulation']) if 'regulation' in cfg else None
    if src is None: raise ValueError('anim-coverage requires a source closure or ERR regulation')
    roots = [Path(cand.path).parent, Path(base.path).parent, pk.default_target_overlay()]
    target = AnimationReader(pk, roots, work)
    source = AnimationReader(pk, [Path(src.path).parent], Path(work) / 'source', 'er')
    before = AnimationReader(pk, roots[1:], Path(work) / 'base')
    bh = effective_file(roots, 'chr/c0000.behbnd.dcx')
    if bh is None: raise FileNotFoundError('anim-coverage missing effective Behavior')
    nodes = graph_inventory(bh, work)['Nodes']
    routes = None
    if route_profile:
        from constant_weapon_routes import BoundRoutes
        routes = BoundRoutes(pk, route_profile, cand, roots, src, nodes, work)
    for p, wid in objects:
        if p != 'EquipParamWeapon': continue
        sid = rev.get((p,wid), wid); src.fetch({p:{sid}}); cand.fetch({p:{wid}}); base.fetch({p:{wid}})
        c, s, b = cand.get(p,wid), src.get(p,sid), base.get(p,wid)
        if not c or not s: continue
        cc, sc = c['cells'], s['cells']; sp = cc['spAtkcategory']
        if sp < 0 or sc['spAtkcategory'] < 0: continue
        # Existing NR roots are still in scope when their selected actions change.
        # Compare semantic stages, not the whole shared Binder or weapon stats.
        selected_actions = None
        if not audit_all and b and all(b['cells'].get(k) == cc.get(k) for k in ('spAtkcategory', 'wepmotionCategory')):
            def effective(reader):
                result = dict(reader.tae(cc['wepmotionCategory']) or {})
                result.update(reader.tae(sp) or {})
                return result
            old_actions, new_actions = effective(before), effective(target)
            selected_actions = {aid for aid in old_actions.keys() | new_actions.keys()
                                if old_actions.get(aid) != new_actions.get(aid)}
            if not selected_actions:
                rep.add('INFO', 'anim-coverage-scope', f'{p}:{wid}',
                        'UNCHANGED：所选 TAE 阶段与基底相同；脚本及资源改动由 assets 独立检查')
                continue
        selected = routes.weapon(wid, cc) if routes else None
        selected_nodes, selected_routes = selected if selected else (nodes, None)
        issues = compare_animations(source.tae, target.tae, sc['spAtkcategory'], sc['wepmotionCategory'],
                                    sp, cc['wepmotionCategory'], selected_nodes,
                                    (routes.equivalent if selected else lambda a,b: source.physical(a) is not None and source.physical(a) == target.physical(b)),
                                    overrides.get(f'{p}:{wid}', {}).get('droppedAnimations', []), selected_routes,
                                    source_exists=source.has_physical, selected_actions=selected_actions,
                                    event_adaptations=overrides.get(f'{p}:{wid}', {}).get('attackEventAdaptations', {}),
                                    replaced=overrides.get(f'{p}:{wid}', {}).get('replacedAnimations'))
        for issue in issues:
            level, check, message = [issue.pop(k) for k in ('level','check','message')]
            rep.add(level, check, f'{p}:{wid}', message, **issue)

def nameid_pairs(text):
    if isinstance(text, bytes): text = text.decode('ascii', errors='replace')
    pairs=[]
    for line in text.splitlines():
        line=line.split('#')[0].strip()
        if not line or re.fullmatch(r'Num\s*=\s*\d+',line): continue
        match=re.fullmatch(r'(\d+)\s*=\s*"([^"]+)"',line)
        if match: pairs.append((match[2],int(match[1]))); continue
        line=line.replace('"','')
        match=re.match(r'^(\d+)\s*[,=: \t]\s*(\w+)\s*$', line)
        if match: pairs.append((match[2],int(match[1]))); continue
        match=re.match(r'^(\w+)\s*[,=: \t]\s*(\d+)\s*$', line)
        if match: pairs.append((match[1],int(match[2]))); continue
        raise ValueError('Unrecognized NameId line: '+line)
    return pairs

def check_nameids(pairs, base_pairs=(), variables=()):
    names={}; ids={}; items=[]; base=dict(base_pairs); maximum=max(base.values(),default=-1)
    for name, num in pairs:
        if name in names and names[name] != num:
            items.append(dict(level='FAIL',check='nameid-collision',name=name,ids=[names[name],num],message='同名对应两个 NameId'))
        if num in ids and ids[num] != name:
            items.append(dict(level='FAIL',check='nameid-collision',nameId=num,names=[ids[num],name],message='同一 NameId 对应两个名字'))
        if base and name not in base and num <= maximum:
            items.append(dict(level='FAIL',check='nameid-collision',name=name,nameId=num,baseMaximum=maximum,message='新增名字未追加到基底最大值之后'))
        if name in base and num != base[name]:
            items.append(dict(level='FAIL',check='nameid-collision',name=name,nameId=num,message='已有名字的 NameId 改变'))
        names[name]=num; ids[num]=name
    for name in set(variables):
        if variables.count(name)>1:
            items.append(dict(level='FAIL',check='nameid-collision',name=name,message='Behavior 变量表存在重复名字'))
    return items

def clip_pairs(nodes):
    return {(n['Name'],c['m_animationName']) for n in nodes for c in n['Children']
            if c.get('m_animationName')}


def clip_membership(nodes,members,base_nodes=(),base_members=(),strict_changed_nodes=False,
                    native_nodes=(),audit_all=False,resolve=None):
    # Native inheritance is the exact (node name, child animation name) pair.
    # In check mode only new pairs are owned, even when a shared core changed.
    inherited=clip_pairs(native_nodes)
    if not audit_all: inherited.update(clip_pairs(base_nodes))
    return [dict(level='FAIL',check='anim-clip-exists',object=node,animationName=name,
                 message='新增／非原生 CMSG 动画对缺少最终动画 Binder 成员')
            for node,name in sorted(clip_pairs(nodes)-inherited) if name+'.hkx' not in members
            # A logical CMSG name plays through its TAE header (ImportsHKX / ImportedAnimation).
            and not (resolve and (resolve(name) or '')+'.hkx' in members)]


def tae_category_identity_issues(categories,native_categories,rows,base_categories=None,
                                 base_rows=(),hks_identities=(),objects=(),audit_all=False):
    selected={i for table,i in objects if table=='EquipParamWeapon'}
    issues=[]
    for category in sorted(set(categories)-set(native_categories)):
        consumers=[r for r in rows if category in (r['cells']['spAtkcategory'],r['cells']['wepmotionCategory'])]
        # An inherited category unrelated to the requested weapons is outside
        # a scoped repair. New categories and explicitly selected consumers
        # still receive the full cross-consumer checks; audit_all is unchanged.
        if (not audit_all and base_categories is not None and category in base_categories
                and not any(r['id'] in selected for r in consumers)):
            continue
        motions={r['cells']['wepmotionCategory'] for r in consumers}
        if len(motions)>1:
            issues.append(dict(level='FAIL',check='tae-category-identity',object=f'a{category}.tae',
                category=category,weapons=[r['id'] for r in consumers],motionCategories=sorted(motions),
                message='非原生 TAE 类别被多种武器动作类型同时引用'))
        if not audit_all and base_categories is not None and category not in base_categories:
            others=[r for r in base_rows if r['id'] not in selected and category in
                    (r['cells']['spAtkcategory'],r['cells']['wepmotionCategory'])]
            if others or category in hks_identities:
                issues.append(dict(level='FAIL',check='tae-category-identity',object=f'a{category}.tae',
                    category=category,baseConsumers=[r['id'] for r in others],
                    hksIdentity=category in hks_identities,
                    message='新增 TAE 类别已被基底其它武器或 HKS 身份号占用'))
    return issues


def category_identity_scope(cand,base,objects):
    """Include affinity rows only through actual weapon origin links."""
    from sync import target_variants
    roots={i for table,i in objects if table=='EquipParamWeapon'}
    scope=set(objects)
    if roots:
        variants=target_variants(cand,roots)|target_variants(base,roots)
        scope.update(('EquipParamWeapon',i) for i in variants)
    return scope


def check_tae_category_identity(pk,rep,cand,base,objects,work,audit_all=False):
    import sys
    replay=pk.PROJECT/'tools/EldenNR-ComponentReplay'
    if str(replay) not in sys.path: sys.path.insert(0,str(replay))
    from hks_category_identity import category_identities
    roots=[Path(cand.path).parent,Path(base.path).parent,pk.default_target_overlay()]
    native=native_animation_root(work,{'c0000.anibnd.dcx'})
    def categories(path):
        return {int(m.group(1)) for name in memberlist(path,work) if (m:=re.fullmatch(r'a(\d+)\.tae',name))}
    current=categories(effective_file(roots,'chr/c0000.anibnd.dcx'))
    prior=categories(effective_file(roots[1:],'chr/c0000.anibnd.dcx'))
    original=categories(native/'chr/c0000.anibnd.dcx')
    fields=['spAtkcategory','wepmotionCategory']
    hks=effective_file(roots[1:],'action/script/c0000.hks')
    identities=category_identities(hks.read_text(encoding='utf-8-sig')) if hks else {}
    rep.items.extend(tae_category_identity_issues(current,original,cand.column('EquipParamWeapon',fields),
        prior,base.column('EquipParamWeapon',fields),identities,
        category_identity_scope(cand,base,objects),audit_all))

def animation_name_encoding(nodes, base_nodes=(), physical_import=None):
    """Audit clip names consumed by NR's fixed-position native decoder.

    The decoder reads digits at 1..3 and 5..10. A four-digit group exists
    in a binder but decodes to a different logical animation. Exact inherited
    occurrences are preserved using the unique core and full child semantics.
    A clip may bind a different physical animation only when its logical TAE
    record imports exactly that HKX (native a375_571020_hkx__ExecutorVariant_ExactRoute
    plays a999_020205); physical_import(logical) returns that name or None.
    """
    groups=defaultdict(list)
    for n in base_nodes:
        if n.get('CoreFingerprint'):
            groups[(n['Name'],n['CoreFingerprint'])].append(n)
    items=[]
    for n in nodes:
        previous=groups.get((n['Name'],n.get('CoreFingerprint')),[])
        inherited=Counter(c['SemanticFingerprint'] for c in previous[0]['Children']
                          if c.get('SemanticFingerprint')) if len(previous)==1 else Counter()
        for c in n['Children']:
            fingerprint=c.get('SemanticFingerprint')
            if fingerprint and inherited[fingerprint]>0:
                inherited[fingerprint]-=1
                continue
            name=c.get('m_animationName')
            if not name:
                continue
            clip=c.get('m_name','')
            logical=re.fullmatch(r'a\d{3}_\d{6}',name)
            physical=re.match(r'^a\d{3}_\d{6}(?:$|_|\.hkx)',clip)  # native also names clips aNNN_NNNNNN.hkx[NN]
            imported=clip[:11]!=name and logical and physical and physical_import and physical_import(clip[:11])==name
            if not logical or not physical or (clip[:11]!=name and not imported):
                items.append(dict(level='FAIL',check='anim-name-encoding',object=n['Name'],
                                  animationName=name,clipName=clip,
                                  message='新增／改变的动画名称不符合原生三位动作组＋六位动作号解码，或 clip 与逻辑编号不一致'))
    return items


def asset_gates(pk, candidate, base, work, skip=(),strict_changed_nodes=True,audit_all=False):
    roots=[Path(candidate)] + ([Path(base)] if base and base!='-' else []) + [pk.default_target_overlay()]
    beh=effective_file(roots,'chr/c0000.behbnd.dcx'); items=[]
    inv=graph_inventory(beh, work, tables=True) if beh else None
    if inv and any(g not in skip for g in ('anim-clip-exists','anim-name-encoding')):
        before=effective_file(roots[1:] if base!='-' else [],'chr/c0000.behbnd.dcx')
        if before is None:
            before=native_animation_root(work,{'c0000.behbnd.dcx'})/'chr/c0000.behbnd.dcx'
        old=graph_inventory(before,work)['Nodes'] if before else []
        fingerprints={n['FullFingerprint'] for n in old}
        changed=[n for n in inv['Nodes'] if n['FullFingerprint'] not in fingerprints]
        if 'anim-name-encoding' not in skip:
            anibnd=effective_file(roots,'chr/c0000.anibnd.dcx')
            def physical_import(logical):
                from weapon_nr import tae_animations
                if anibnd is None: return None
                group,number=int(logical[1:4]),int(logical[5:11])
                animations=tae_animations(pk,anibnd,group,Path(work)/'anim-name-imports') or {}
                imp=((animations.get(number) or {}).get('PhysicalImport') or {})
                source=imp.get('ImportHKXSourceAnimID')
                # Source 0 is a000_000000 (native a00 anim 4900 imports it); the ImportsHKX flag, not source>0, marks an import.
                return 'a%03d_%06d' % divmod(source,1000000) if imp.get('ImportsHKX') and isinstance(source,int) and source>=0 else None
            items.extend(animation_name_encoding(changed,old,physical_import))
    if inv and 'anim-clip-exists' not in skip:
        binders={}
        native=native_animation_root(work)
        binders.update({p.name:p for p in (native/'chr').glob('c0000*.anibnd.dcx')})
        before_binders=dict(binders)
        for root in reversed(roots[1:]):
            before_binders.update({p.name:p for p in (root/'chr').glob('c0000*.anibnd.dcx')})
        before_members=set().union(*(set(memberlist(b,work)) for b in before_binders.values()))
        for root in reversed(roots):
            binders.update({p.name:p for p in (root/'chr').glob('c0000*.anibnd.dcx')})
        members=set().union(*(set(memberlist(b,work)) for b in binders.values()))
        native_beh=native_animation_root(work,{'c0000.behbnd.dcx'})/'chr/c0000.behbnd.dcx'
        native_nodes=graph_inventory(native_beh,work)['Nodes']
        from weapon_nr import tae_animations
        anibnd=effective_file(roots,'chr/c0000.anibnd.dcx') or native/'chr/c0000.anibnd.dcx'
        cache={}
        def taes(cat):
            if cat not in cache:
                try: cache[cat]=tae_animations(pk,anibnd,cat,Path(work)/'events')
                except Exception: cache[cat]=None
            return cache[cat]
        def resolve(name):
            m=re.fullmatch(r'a(\d{3})_(\d{6})',name)
            return clip_name(resolve_physical(taes,int(m[1]),int(m[2]))) if m else None
        items.extend(clip_membership(inv['Nodes'],members,old,before_members,
            strict_changed_nodes=strict_changed_nodes,native_nodes=native_nodes,audit_all=audit_all or base=='-',
            resolve=resolve))
    if 'nameid-collision' not in skip:
        path=effective_file(roots,'action/variablenameid.txt')
        bp=effective_file(roots[1:] if base!='-' else [],'action/variablenameid.txt')
        if path:
            items.extend(check_nameids(nameid_pairs(path.read_bytes()),
                                      nameid_pairs(bp.read_bytes()) if bp else [],
                                      inv['variableNames'] if inv else []))
    return items
