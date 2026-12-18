"""Twist bone range gate for new/changed character behbnd or anibnd (character properties,
ER/compact tagfiles and compendium skeletons added ).

twist-bone-range  nightreign.exe+0x161db4f (hkbTwistModifier activation) walks the parent chain from the
                  twist start bone; an index past the animation skeleton reads garbage, the chain loops and
                  the game crashes. Two sources of twist bones are checked against the skeleton.hkx of the
                  character's anibnd:
  1. hkbTwistModifier startBoneIndex/endBoneIndex in Behaviors/*.hkx ( c8640,  c8300: the
     Fall_Twist_Neck/Head template 124/130 copied onto smaller skeletons). Out of range = FAIL;
     Fall_Twist_Neck/_Head on a bone with another name = WARN (the wrong bone twists when the enemy
     falls); indices driven by variable bindings = INFO.
  2. Character properties in Characters/*.hkx (hkbCharacterData) that the CustomLookAtTwistModifier
     nodes of the Behaviors/c9997.hkx core bind as start/end bones (c1310
     RefQuadrupedTwistRoot=210 on a 165-bone skeleton). RefTwistNeck*/RefTwistSpine* are read while
     RefTwistEnable or RefQuadrupedTwistEnable is set, RefQuadrupedTwistRoot while RefQuadrupedTwistEnable
     is set. Out of range and read = FAIL; out of range with its group off = WARN (crashes once enabled);
     read but on an implausible bone = WARN (Neck*: a neck/head bone; Spine*: an ancestor of Neck/Head;
     QuadRoot: TwistRoot or an ancestor of Neck/Head; start must be an ancestor of end). Other
     *BoneIndex properties out of range = WARN. -1 means unused.
Members are parsed by havok_tagfile from their embedded type info, so ER-format and compact tagfiles and
compendium skeletons are read as well; the .ps1 only copies member bytes out of the binders. A behbnd
member that still cannot be parsed is a WARN (the gate cannot see inside it); an unreadable skeleton is a FAIL.
"""
from __future__ import annotations

import json
import re
import shutil
import subprocess
from pathlib import Path

from havok_tagfile import Tagfile

CHR = re.compile(r'^(c\d{4})\.(behbnd|anibnd)\.dcx$', re.I)
CHECK = 'twist-bone-range'
NECK_PROPS = ('RefTwistNeckStart', 'RefTwistNeckEnd')
SPINE_PROPS = ('RefTwistSpineStart', 'RefTwistSpineEnd')
QUAD_ROOT = 'RefQuadrupedTwistRoot'
TWIST_PROPS = NECK_PROPS + SPINE_PROPS + (QUAD_ROOT,)


def _pwsh():
    import os
    return shutil.which('pwsh') or str(Path(os.environ.get('LOCALAPPDATA', '')) / 'Microsoft/WindowsApps/pwsh.exe')


def changed_characters(candidate: Path, base: Path | None, digest) -> list[str]:
    out = set()
    for p in sorted((candidate / 'chr').glob('c*.dcx')):
        m = CHR.match(p.name)
        if not m:
            continue
        b = base / 'chr' / p.name if base else None
        if b is not None and b.is_file() and digest(b) == digest(p):
            continue
        out.add(m.group(1).lower())
    return sorted(out)


# ---------------------------------------------------------------------------------------------------------
# reading (member bytes come from twist_bone_range.ps1)
# ---------------------------------------------------------------------------------------------------------

def _deref(tf, v):
    if isinstance(v, (list, tuple)) and len(v) == 2 and v[0] == 'ptr' and v[1]:
        return tf.obj(v[1])[1]
    return None


def _is_compendium(member):
    return member['member'].lower().endswith('.compendium')


def _open(member, compendia):
    data = Path(member['file']).read_bytes()
    try:
        return Tagfile(data)
    except ValueError as error:
        if 'TCRF' not in str(error) or not compendia:
            raise
    last = None
    for c in compendia:  # the type compendium this file references (TCRF id must be in its TCID)
        try:
            return Tagfile(data, Path(c['file']).read_bytes())
        except ValueError as error:
            last = error
    raise last


def _skeleton(members, cache):
    skel = [m for m in members if m['member'].lower().endswith('\\skeleton.hkx')]
    comps = [m for m in members if _is_compendium(m)]
    if not skel:
        raise ValueError('anibnd 里没有 skeleton.hkx')
    rigs = []
    for m in {m['sha256']: m for m in skel}.values():  # skeleton.hkx + Skeleton.hkx with identical bytes count once
        key = ('skeleton', m['sha256'])
        if key not in cache:
            tf = _open(m, comps)
            found = [tf.obj(i)[1] for i in tf.find_items('hkaSkeleton')]
            master = [s for s in found if s.get('name') == 'Master']
            if len(master) == 1:
                rig = master[0]
            elif len(found) == 1:
                rig = found[0]
            else:
                raise ValueError(f'{m["member"]} 里有 {len(found)} 个骨架，且没有唯一的 Master')
            cache[key] = dict(name=rig.get('name'), names=[b.get('name') for b in rig.get('bones') or []],
                              parents=list(rig.get('parentIndices') or []))
        rigs.append((m, cache[key]))
    m, rig = min(rigs, key=lambda r: len(r[1]['names']))
    out = dict(rig, member=m['member'], bones=len(rig['names']))
    if len(rigs) > 1:
        out['note'] = f'anibnd 里有 {len(rigs)} 个内容不同的 skeleton.hkx，按骨数最少的 {m["member"]}（{out["bones"]} 根）检查'
    return out


def _member(m, comps, cache):
    key = ('member', m['sha256'])
    if key in cache:
        return cache[key]
    tf = _open(m, comps)
    twists = []
    for i in tf.find_items('hkbTwistModifier', subclass=True):
        _, node = tf.obj(i)
        vbs = _deref(tf, node.get('variableBindingSet')) or {}
        bound = {b.get('memberPath') for b in vbs.get('bindings') or []} & {'startBoneIndex', 'endBoneIndex'}
        twists.append(dict(name=node.get('name'), start=node.get('startBoneIndex'), end=node.get('endBoneIndex'),
                           boundFields=sorted(bound)))
    characters = []
    for i in tf.find_items('hkbCharacterData'):
        _, cd = tf.obj(i)
        names = (_deref(tf, cd.get('stringData')) or {}).get('characterPropertyNames') or []
        infos = cd.get('characterPropertyInfos') or []
        words = (_deref(tf, cd.get('characterPropertyValues')) or {}).get('wordVariableValues') or []
        characters.append(dict(counts=dict(names=len(names), infos=len(infos), values=len(words)), props={
            nm: dict(type=infos[k].get('type') if k < len(infos) else None,
                     value=words[k].get('value') if k < len(words) else None) for k, nm in enumerate(names)}))
    cache[key] = dict(twists=twists, characterData=characters)
    return cache[key]


def summarize(entry: dict, cache: dict) -> dict:
    """Manifest entry of one character -> skeleton, twists, character data, unreadable members."""
    if entry.get('error'):
        return dict(error=entry['error'])
    try:
        skeleton = _skeleton(entry.get('aniMembers') or [], cache)
    except Exception as error:  # noqa: BLE001 - reported as a FAIL item
        return dict(error=f'骨架：{type(error).__name__}: {error}')
    out = dict(skeleton=skeleton, twists=[], characterData=[], unreadable=[])
    members = entry.get('behMembers') or []
    comps = [m for m in members if _is_compendium(m)]
    for m in members:
        if _is_compendium(m):
            continue
        try:
            data = _member(m, comps, cache)
        except Exception as error:  # noqa: BLE001 - reported as a WARN item
            out['unreadable'].append(dict(member=m['member'], error=f'{type(error).__name__}: {error}'))
            continue
        out['twists'] += [dict(t, member=m['member'], id=m['id']) for t in data['twists']]
        out['characterData'] += [dict(c, member=m['member'], id=m['id']) for c in data['characterData']]
    return out


# ---------------------------------------------------------------------------------------------------------
# verdicts
# ---------------------------------------------------------------------------------------------------------

def _bone(names, i):
    return names[i] if isinstance(i, int) and 0 <= i < len(names) else None


def _is_ancestor(parents, a, b):
    seen = 0
    while isinstance(b, int) and 0 <= b < len(parents) and seen < 4096:
        if b == a:
            return True
        b = parents[b]
        seen += 1
    return False


def _property_issues(obj, cd, skeleton):
    names, parents = skeleton['names'], skeleton['parents']
    n = len(names)
    props = cd['props']
    where = dict(check=CHECK, object=obj, member=cd['member'], skeletonBones=n)

    def value(k):
        return (props.get(k) or {}).get('value')

    twist_on, quad_on = value('RefTwistEnable'), value('RefQuadrupedTwistEnable')
    groups = f'RefTwistEnable={twist_on} RefQuadrupedTwistEnable={quad_on}'
    head = next((k for k, b in enumerate(names) if (b or '').lower() in ('neck', 'head')), None)
    items, ok_list = [], []
    for nm in TWIST_PROPS:
        if nm not in props:
            continue
        v = props[nm]['value']
        if v is None:
            items.append(dict(where, level='WARN', property=nm,
                              message=f'角色属性 {nm} 没有对应的值（属性名 {cd["counts"]["names"]} 个、值 {cd["counts"]["values"]} 个）'))
            continue
        if v == -1:
            continue
        live = bool(quad_on) if nm == QUAD_ROOT else bool(twist_on or quad_on)
        if not 0 <= v < n:
            if live:
                items.append(dict(where, level='FAIL', property=nm, value=v,
                                  message=f'角色属性 {nm}={v} 超出骨架（{n} 根），{groups}：核心图的扭转一激活就崩 exe+0x161db4f'))
            else:
                items.append(dict(where, level='WARN', property=nm, value=v,
                                  message=f'角色属性 {nm}={v} 超出骨架（{n} 根）；所在扭转组没开（{groups}），现在不崩，打开就崩'))
            continue
        if not live:
            continue
        bone = names[v]
        low = (bone or '').lower()
        if nm in NECK_PROPS:
            ok, want = ('neck' in low or 'head' in low), '脖子／头骨'
        elif nm in SPINE_PROPS:
            ok, want = (head is None or _is_ancestor(parents, v, head)), f'{names[head] if head is not None else ""} 的上级骨'
        else:
            ok, want = (low == 'twistroot' or head is None or _is_ancestor(parents, v, head)), 'TwistRoot 或脖子的上级骨'
        if ok:
            ok_list.append(f'{nm}={v} {bone}')
        else:
            items.append(dict(where, level='WARN', property=nm, value=v, bone=bone,
                              message=f'角色属性 {nm}={v} 指向 {bone}，不是{want}；不崩，但扭错骨头'))
    if twist_on or quad_on:
        for a, b in (NECK_PROPS, SPINE_PROPS):
            va, vb = value(a), value(b)
            if all(isinstance(x, int) and 0 <= x < n for x in (va, vb)) and not _is_ancestor(parents, va, vb):
                items.append(dict(where, level='WARN', property=f'{a}/{b}', value=[va, vb],
                                  message=f'{a}={va} {names[va]} 不是 {b}={vb} {names[vb]} 的上级骨，扭转链不成立'))
    for nm, p in props.items():
        v = p['value']
        if nm in TWIST_PROPS or not nm.endswith('BoneIndex') or not isinstance(v, int) or v == -1 or 0 <= v < n:
            continue
        items.append(dict(where, level='WARN', property=nm, value=v, message=f'角色属性 {nm}={v} 超出骨架（{n} 根）'))
    if not any(i['level'] in ('FAIL', 'WARN') for i in items):
        if ok_list:
            items.append(dict(where, level='PASS', message=f'角色属性扭转骨骼（{groups}）：{"、".join(ok_list)}，都在 {n} 根内'))
        else:
            items.append(dict(where, level='INFO', message=f'角色属性里没有生效的扭转骨骼（{groups}）'))
    return items


def issues(character: str, entry: dict) -> list[dict]:
    obj = f'chr/{character}.behbnd.dcx'
    if entry.get('error'):
        return [dict(level='FAIL', check=CHECK, object=obj, message=f'读取失败：{entry["error"]}')]
    skeleton = entry['skeleton']
    names = skeleton['names']
    bones = len(names)
    items = []
    if skeleton.get('note'):
        items.append(dict(level='INFO', check=CHECK, object=obj, message=skeleton['note']))
    for u in entry.get('unreadable') or []:
        items.append(dict(level='WARN', check=CHECK, object=obj, member=u['member'],
                          message=f'读不出这个文件，看不到里面的扭转骨骼：{u["error"][:200]}'))
    for t in entry.get('twists') or []:
        name = t['name'] or ''
        start_name, end_name = _bone(names, t['start']), _bone(names, t['end'])
        where = dict(check=CHECK, object=obj, member=t['member'], node=name, start=t['start'], end=t['end'],
                     skeletonBones=bones)
        bound = set(t.get('boundFields') or [])
        fixed = [(f, t[f.replace('BoneIndex', '')]) for f in ('startBoneIndex', 'endBoneIndex') if f not in bound]
        bad = [f'{f}={v}' for f, v in fixed if not (isinstance(v, int) and 0 <= v < bones)]
        if bad:
            items.append(dict(where, level='FAIL',
                              message=f'{name} 的 {"、".join(bad)} 超出骨架（{bones} 根），倒地扭转时会崩 exe+0x161db4f'))
            continue
        if bound:
            items.append(dict(where, level='INFO', message=f'{name} 的 {"、".join(sorted(bound))} 由变量绑定，运行时才定'))
        want = {'_neck': 'Neck', '_head': 'Head'}.get(name[-5:].lower())
        if want and name.lower().startswith('fall_twist') and not bound and (start_name != want or end_name != want):
            items.append(dict(where, level='WARN',
                              message=f'{name} 指向 {start_name}/{end_name}，不是 {want}；不崩，但倒地时扭错骨头'))
        elif not bound:
            items.append(dict(where, level='PASS', message=f'{name} → {start_name}/{end_name}（{bones} 根内）'))
    for cd in entry.get('characterData') or []:
        items.extend(_property_issues(obj, cd, skeleton))
    if not items:
        items.append(dict(level='INFO', check=CHECK, object=obj, message='没有 hkbTwistModifier，也没有角色属性'))
    return items


def audit(pk, candidate, base, work) -> list[dict]:
    import port_gates
    candidate = Path(candidate)
    base = None if base in (None, '-') else Path(base)
    characters = changed_characters(candidate, base, port_gates.digest)
    if not characters:
        return [dict(level='INFO', check=CHECK, object='chr', message='没有新增／改变的角色 behbnd／anibnd')]
    roots = [candidate] + ([base] if base else []) + [pk.default_target_overlay()]
    pairs, items = [], []
    for c in characters:
        beh = port_gates.effective_file(roots, f'chr/{c}.behbnd.dcx')
        ani = port_gates.effective_file(roots, f'chr/{c}.anibnd.dcx')
        if beh is None or ani is None:
            items.append(dict(level='INFO', check=CHECK, object=f'chr/{c}',
                              message='overlay 里缺 behbnd 或 anibnd，用的是游戏原文件，不检查'))
            continue
        pairs.append({'character': c, 'behbnd': str(beh.resolve()), 'anibnd': str(ani.resolve())})
    if not pairs:
        return items
    work = Path(work)
    work.mkdir(parents=True, exist_ok=True)
    request, manifest = work / 'twist-bone-request.json', work / 'twist-bone-members.json'
    request.write_text(json.dumps({'pairs': pairs}), encoding='utf-8')
    r = subprocess.run([_pwsh(), '-NoProfile', '-File', str(Path(__file__).with_suffix('.ps1')), '-RequestFile', str(request),
                        '-OutDir', str(work), '-Out', str(manifest)],
                       capture_output=True, text=True, encoding='utf-8', errors='replace')
    if r.returncode or not manifest.is_file():
        raise RuntimeError(f'twist_bone_range.ps1 failed: {r.stderr[-1200:]}')
    data = json.loads(manifest.read_text(encoding='utf-8-sig'))
    cache, summary = {}, {}
    for p in pairs:
        entry = summarize(data[p['character']], cache)
        items.extend(issues(p['character'], entry))
        summary[p['character']] = {k: ({x: y for x, y in v.items() if x not in ('names', 'parents')}
                                       if k == 'skeleton' else v) for k, v in entry.items()}
    (work / 'twist-bone-summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=1), encoding='utf-8')
    return items
