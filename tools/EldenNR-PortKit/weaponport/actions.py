"""actions: NR physical HKX for every chosen action (re-encoded once per source sha256 into the project cache) and
one private TAE per weapon group, events copied from the ERR source with SpEffect (66/67/302/331) and FXR (96/118) IDs
remapped. Writes actions/{hkx/,a<group>.tae,tae-request.json,carriers.json,adaptations.json,headers.json}.
"""
from __future__ import annotations

import math
import re
import struct
from pathlib import Path

from core import CACHE, ERR, FX_EVENTS, P, link, load, save, sha

HERE = Path(__file__).resolve().parent
TAE_BUILD = P / 'tools/EldenNR-TaeSourceAdapter/Invoke-TaePlannedBuild.ps1'
TAE_TOOL = P / 'tools/TaeMergeTool/bin/Release/net8.0/TaeMergeTool.exe'
NET = P / 'tools/BinderMergeTool/bin/Release/net8.0'


def reencode(b):
    plan = b.work / 'actions/conversion-plan.json'
    items = load(plan)['items']
    todo = [x for x in items if not Path(x['output']).exists()]
    if todo:
        Path(items[0]['output']).parent.mkdir(parents=True, exist_ok=True)
        save(plan, dict(load(plan), items=todo))
        b.run(['pwsh', '-NoProfile', '-File', HERE / 'reencode-motion.ps1', '-PlanPath', plan], 'actions/reencode')
        report = load(load(plan)['report'])
        bad = [x for x in (report if isinstance(report, list) else [report]) if x['status'] != 'PASS']
        for x in bad:
            Path(x['output']).unlink(missing_ok=True)
        if bad:
            raise SystemExit(f'{len(bad)} 个动作转 NR 失败：{[(Path(x["input"]).name, x.get("error")) for x in bad[:5]]}')
    print('REENCODE', len(todo), 'new of', len(items), flush=True)


def nr_action_rows(b, d):
    """{action: NR TAE row} of the weapon's NR-only actions (plan.py nrActions), from the base's effective anibnd."""
    ids = {int(k): a for k, a in d['actions'].items() if a.get('nr')}
    return {aid: nr_reader_tae(b, a['eventGroup'])[a['eventAction']] for aid, a in ids.items()}


def nr_reader_tae(b, category):
    import portkit as pk
    import port_gates as pg
    memo = b.__dict__.setdefault('_nr_reader', [])
    if not memo:
        memo.append(pg.AnimationReader(pk, [b.effective('chr/c0000.anibnd.dcx').parent.parent], b.work / 'source/nr-reader'))
    return memo[0].tae(category)


def nr_clip(b, name, compendium=False):
    """An NR clip as shipped: the base's loose anibnd banks first, then the game's (with its bank's compendium)."""
    import port_gates as pg
    work = b.work / 'source/nr-reader'
    root = b.effective('chr/c0000.anibnd.dcx').parent.parent
    if b.cfg.get('nativeAnimationLayers'):
        chosen = {}
        for layer in reversed(b.layers):
            for bank in sorted((layer / 'chr').glob('c0000*.anibnd.dcx')):
                chosen.setdefault(bank.name.lower(), bank)
        banks = list(chosen.values())
    else:
        banks = sorted((root / 'chr').glob('c0000*.anibnd.dcx'))
    banks += sorted((pg.native_animation_root(work, None, 'nr') / 'chr').glob('c0000*.anibnd.dcx'))
    bank = next((x for x in banks if name in pg.memberlist(x, work)), None)
    if bank is None:
        raise SystemExit('NR 里没有 ' + name)
    clip = pg.extract(bank, name, b.work / 'actions/nr-clips')
    if not compendium:
        return clip
    comp = next((m for m in pg.memberlist(bank, work) if m.endswith('.compendium')), None)
    return clip, comp and pg.extract(bank, comp, b.work / 'actions/nr-clips')


def path_bullets(d, row, templates, src, fxmap, scaled, any_attack=False, aid=None):
    """design.json pathBullets (params.py): like the weapon's own art (ERR 花蕾刀 a931_040000 drops 4 butterflies
    0.1 s apart from 0.133 s before its last swing), Type2 events at `points` times `step` apart from `lead` before
    the last (or each, `window`) attack window (Type1) of the clips whose name matches `clips`, cloned from the art's
    Type2 event (`template` judge; judge at +8 patched, dummy at +0 when `dummies` is given); `trail` clones the art's
    swing light (Type96 `ffx`) over every window of those clips (melee-a 花蕾圣女的庇佑). `toughness` adds a
    Type795 poise window to the clips of the skill group that have none (template: the first source 795).
    `actionIds` matches the action number (6 digits) instead of the clip name: ported ERR groups such as a630 have no clip
    names (melee catalysts, the fixed second spell on every heavy attack)."""
    import re
    pb = d.get('pathBullets')
    name = row.get('AnimFileName') or ''
    out = []
    bits = lambda t: struct.unpack('<i', struct.pack('<f', t))[0]
    windows = []
    for w in row['Events']:
        # NR's own clips count every attack type (Guardian's charged guard counter a271 030710: 3 thrusts, type 3)
        if w['Type'] != 1 or w['Parameters'].get('BehaviorJudgeID', -1) < 0 or w['Parameters'].get('AttackType', 0) != 0 and not any_attack:
            continue
        if (w['StartTime'], w['EndTime']) not in windows:  # one swing's paired hitboxes (jump attacks 160/162) share a window
            windows.append((w['StartTime'], w['EndTime']))
    windows.sort()

    def clone(key, start, end, patches):
        g, action, e = templates[d['source']][key]
        return dict(source=src(g), action=action, index=e['Index'], type=e['Type'], parameterSha256=e['RawParameterSha256'],
                    patches=patches, timeBits=dict(start=bits(max(start, 0)), end=bits(max(end, 0))))

    tough = d.get('toughness')
    if tough and windows and re.search(tough['clips'], name) and not any(e['Type'] == 795 for e in row['Events']):
        e = templates[d['source']]['toughness'][2]
        before = struct.unpack_from('<i', bytes.fromhex(e['RawParameterHex']))[0]
        out.append(clone('toughness', tough['start'], windows[-1][1], [dict(offset=0, before=before, after=before & ~0xff | tough['id'])]))
    if not pb or not windows:
        return out
    if 'actionIds' in pb:
        if aid is None or not re.search(pb['actionIds'], f'{aid:06d}'):
            return out
    elif not re.search(pb['clips'], name) or (pb.get('exclude') and re.search(pb['exclude'], name)):
        return out
    e = templates[d['source']]['bullet'][2]
    p = e['Parameters']
    k = 0
    sc = (pb.get('trail') or {}).get('scaled') or {}
    dummies = sc['dummies'] if sc.get('dummies') and re.search(sc['clips'], name) else pb.get('dummies')
    for ws, we in (windows if pb.get('window') == 'each' else windows[-1:]):
        for j in range(pb.get('points', 4)):
            # `step` apart from `lead` before the window, or (no step) spread evenly from there to the window's end
            n = pb.get('points', 4)
            t = ws - pb.get('lead', 0) + (j * pb['step'] if 'step' in pb else (we - ws + pb.get('lead', 0)) * j / max(n - 1, 1))
            patches = [dict(offset=8, before=p['BehaviorJudgeID'], after=pb['judge'])]
            if dummies:
                patches.append(dict(offset=0, before=p['DummyPolyID'], after=dummies[k % len(dummies)]))
            if 'attachment' in pb:  # +12 int: AttachmentType byte, Enable byte (ERR a969 art: 10100 on the weapon = 2)
                raw = bytes.fromhex(e['RawParameterHex'])
                before = struct.unpack_from('<i', raw, 12)[0]
                patches.append(dict(offset=12, before=before, after=before & ~0xff | pb['attachment']))
            k += 1
            out.append(clone('bullet', t, t + e['EndTime'] - e['StartTime'], patches))
    if pb.get('trail'):
        e = templates[d['source']]['trail'][2]
        value = e['Parameters']['FFXID']
        spans = []  # one light per swing: windows whose lights would overlap (30620's 1.033-1.267-1.467) merge
        for ws, we in windows:
            a, z = ws - pb['trail']['before'], we + pb['trail']['after']
            if spans and a <= spans[-1][1]:
                spans[-1][1] = max(spans[-1][1], z)
            else:
                spans.append([a, z])
        sc = pb['trail'].get('scaled')
        target = scaled[value] if sc and re.search(sc['clips'], name) else fxmap.get(str(value), value)
        for a, z in spans:
            out.append(clone('trail', a, z, [dict(offset=0, before=value, after=target)]))
    return out


def hit_span(d, row, e, start, end, any_attack=False):
    """pathBullets trail.hits ( the light touched a target and dealt nothing; the light shows from
    `before` ahead of a swing to `after` past it, the attack only inside): an attack window of the trail's clips lasts
    as long as its light. None when the event keeps its times."""
    import re
    pb = d.get('pathBullets') or {}
    tr = pb.get('trail') or {}
    name = row.get('AnimFileName') or ''
    if not tr.get('hits') or e['Type'] != 1 or e['Parameters'].get('BehaviorJudgeID', -1) < 0 \
            or e['Parameters'].get('AttackType', 0) != 0 and not any_attack \
            or not re.search(pb['clips'], name) or pb.get('exclude') and re.search(pb['exclude'], name):
        return None
    return max(start - tr['before'], 0), end + tr['after']


def actions(b):
    import portkit as pk
    import port_gates as pg
    reencode(b)
    A = b.work / 'actions'
    D = load(b.work / 'design.json')
    im = load(b.work / 'idmap.json')
    fxmap = load(b.work / 'fxr/mapping.json')
    variants = load(b.work / 'fxr/scaled.json') if (b.work / 'fxr/scaled.json').exists() else []
    scaled = {x['source']: x['targetId'] for x in variants if not x.get('span')}
    spanned = {x['source']: x['targetId'] for x in variants if x.get('span')}
    loose = load(A / 'loose.json')
    reader = pg.AnimationReader(pk, [ERR], b.work / 'source/reader', 'er')
    header = pg.extract(b.effective('chr/c0000.anibnd.dcx'), 'a00.tae', A / 'header')
    sources, added, adapt, carriers, outputs = [dict(id='nr-header', path=str(header), sha256=sha(header))], set(), [], [], []

    def src(g):
        key = 'err-' + str(g)
        if key not in added:
            p = pg.extract(reader.binder, f'a{g:02d}.tae', A / 'tae-source' / str(g))
            sources.append(dict(id=key, path=str(p), sha256=sha(p)))
            added.add(key)
        return key

    spmap = im['params'].get('SpEffectParam', {})
    templates = {}
    if any(d.get('pathBullets') or d.get('toughness') for d in D):
        events_by_group = load(b.work / 'events.json')

        def find(test, what):
            hit = next(((int(g), a['ID'], e) for g, rows in sorted(events_by_group.items()) for a in rows for e in a['Events'] if test(e)), None)
            if hit is None:
                raise SystemExit(f'{what} 需要一个源事件作模板，本批源动作里没有')
            return hit
        for d in D:
            pb, t = d.get('pathBullets'), templates.setdefault(d['source'], {})
            if pb:
                t['bullet'] = find(lambda e: e['Type'] == 2 and e['Parameters'].get('BehaviorJudgeID') == pb['template']['judge'], 'pathBullets')
                if pb.get('trail'):
                    t['trail'] = find(lambda e: e['Type'] == 96 and e['Parameters'].get('FFXID') == pb['trail']['ffx'], 'pathBullets trail')
            if d.get('toughness'):
                t['toughness'] = find(lambda e: e['Type'] == 795, 'toughness')
    nrsrc = {}
    cfg = {w['source']: w for w in b.weapons}
    bits = lambda t: struct.unpack('<i', struct.pack('<f', t))[0]
    # source FXRs whose trails all run base-to-tip, and each source weapon's default trace slots (err_ref, Type 118)
    two_point = {x['id'] for x in load(b.work / 'fxr/analysis.json')
                 if x.get('tracerEnds') and all(t == '-2/-2' for t in x['tracerEnds'])}
    traces = {r['id']: r['cells'] for r in load(b.work / 'closure-complete.json')['rows']
              if r['param'] == 'EquipParamWeapon' and r['id'] in cfg}

    def err_ref(d, aid, ga, e):
        """An ERR source event as copied: SpEffect / FXR IDs remapped, NR pose events converted (None = dropped)."""
        ref = dict(source=src(ga['eventGroup']), action=ga['eventAction'], index=e['Index'], type=e['Type'],
                   parameterSha256=e['RawParameterSha256'])
        # batch.json weapons[].dropEvents [{type, field, value, reason}]: a source event naming a row neither game has
        # (Friede scythe Type795 ToughnessParamID 204, absent from ER and from the mod's own regulation)
        for rule in cfg[d['source']].get('dropEvents', []):
            if e['Type'] == rule['type'] and e['Parameters'].get(rule['field']) == rule['value']:
                adapt.append(dict(group=d['group'], action=aid, event=e['Index'], source=rule['value'], decision='DROP ' + rule['reason']))
                return None
        if e['Type'] in (66, 67, 302):
            value = struct.unpack_from('<i', bytes.fromhex(e['RawParameterHex']))[0]
            target = spmap.get(str(value), value)
            if target < 0:
                adapt.append(dict(group=d['group'], action=aid, event=e['Index'], source=value,
                                  decision='DROP PERFECT-TIMING / REMOVED SOURCE EFFECT'))
                return None
            if target != value:
                ref['patches'] = [dict(offset=0, before=value, after=target)]
        if e['Type'] == 331:  # AddSpEffect_WeaponArts: enough-FP effect at 0, not-enough-FP effect at 4 (plan.py)
            raw = bytes.fromhex(e['RawParameterHex'])
            for offset in (0, 4):
                value = struct.unpack_from('<i', raw, offset)[0]
                target = spmap.get(str(value), value) if value >= 0 else value
                if target != value:
                    ref.setdefault('patches', []).append(dict(offset=offset, before=value, after=max(target, -1)))
        if e['Type'] in FX_EVENTS:
            value = e['Parameters']['FFXID']
            target = fxmap.get(str(value), value)
            if target != value:
                ref['patches'] = [dict(offset=0, before=value, after=target)]
        # 118 swing lights keep the source's dummy form. A round-4 rule rewrote "source 2 / <n>" to "source 0 / 10000+n"
        # while 712 had moved the second right model; the real cause was the second model's container dummies shadowing
        # the main model (models.ps1 prunes them), and the rewritten lights still never showed (ERTE Friede).
        # A light whose FXR only has base-to-tip trails (all -2/-2, fxr.mjs tracerEnds) needs a tip dummy; ER fills a
        # tip -1 from the weapon's own trace pair, NR draws nothing (the art's 450060 on 300, tip -1).
        # The tip comes from the source weapon's traceSfxId/traceDmyIdHead/Tail slot of that FXR and base.
        p = e['Parameters']
        if e['Type'] == 118 and p.get('DummyPolyBladeTipID', -1) == -1 and p['FFXID'] in two_point:
            base = p['DummyPolyBladeBaseID']
            prefix, local = (base // 1000 * 1000, base % 1000) if base >= 10000 else (0, base)
            w = traces.get(d['source'], {})
            k = next((k for k in range(8) if w.get(f'traceSfxId{k}') == p['FFXID'] and w.get(f'traceDmyIdHead{k}') == local), None)
            if k is None:
                raise SystemExit(f"a{d['group']}/{aid} 事件 {e['Index']}：FXR {p['FFXID']} 只有两点拖尾，尖端 -1 在 NR 不画；"
                                 f"源武器 {d['source']} 没有以 {local} 起头的同号默认拖尾可取尖端，需在 batch eventPatches 指定")
            tip = prefix + w[f'traceDmyIdTail{k}']
            raw = bytes.fromhex(e['RawParameterHex'])
            before = struct.unpack_from('<i', raw, 8)[0]
            after = struct.unpack('<i', struct.pack('<hh', tip, struct.unpack_from('<h', raw, 10)[0]))[0]
            ref.setdefault('patches', []).append(dict(offset=8, before=before, after=after))
            adapt.append(dict(group=d['group'], action=aid, event=e['Index'], source=p['FFXID'],
                              decision=f'BLADE TIP -1 -> {tip} (trace slot {k} of {d["source"]})'))
        for rule in cfg[d['source']].get('eventPatches', []):
            if e['Type'] != rule['type']:
                continue
            raw = bytes.fromhex(e['RawParameterHex'])
            value = struct.unpack_from('<i', raw, rule['offset'])[0]
            if 'before' in rule and value != rule['before']:
                continue
            if value != rule['after']:
                ref.setdefault('patches', []).append(dict(offset=rule['offset'], before=value, after=rule['after']))
        if e['Type'] == 605 and struct.unpack_from('<i', bytes.fromhex(e['RawParameterHex']), 4)[0] in (0, 28, 29):
            ref['nrPose605'] = True
        if e['Type'] == 118:
            ref['_blade'] = (e['RawParameterHex'], e['StartTime'], e['EndTime'])
        return ref

    held_templates = {}

    def held(rule, e):
        p = e['Parameters']
        return e['Type'] == 118 and p.get('FFXID') == rule['fx'] and p.get('DummyPolyBladeBaseID') == rule['dummy']

    def replaced(rule, e):
        # with `at` the held light is another copy of the template (the source's own lights stay)
        return 'at' not in rule and held(rule, e)

    def held_lights(d, aid, a, row, rule):
        """batch weapons[].persistentBlades [{fx, dummy, at?, tip?, span?, during?, clips?, reason}]: a swing light that runs for as long as a 712
        holds the second right model in the other hand (RHModel1 condition > 0, change type 0-2). Template: the first
        source 118 of `fx` on `dummy`. Without `at` it replaces the source's short lights of fx on dummy; with `at` (one
        body dummy or a list; the template's slot must be -1 so copies don't replace each other) a copy goes on each
        (source 0) and the source's own lights stay.  the small
        scythe's frost light on the great scythe stays on while the small scythe is out and leaves with it;  wider; copies on 10301/10303 then showed only now and then, turned sideways (single-point trails spread along
        the dummy's local Z). `span` uses fxr.py's base-to-tip copy of fx and `tip` sets the tip dummy: one ribbon from
        root to tip that follows the blade.  the held copy piled 2 s of motion into a thick band, unlike the
        small scythe's 0.2 s faint arc; `during: hits` puts it only on hit frames (Type 1, widened to the main weapon's
        own overlapping light), `clips` limits it to matching action numbers."""
        key = (rule['fx'], rule['dummy'])
        if key not in held_templates:
            ev = load(b.work / 'events.json')
            held_templates[key] = next(((int(g), r['ID'], e) for g, rows in sorted(ev.items()) for r in rows for e in r['Events']
                                        if held(rule, e)), None)
            if held_templates[key] is None:
                raise SystemExit(f"persistentBlades：源动作里没有 FXR {rule['fx']} 挂 {rule['dummy']} 的 118 可作模板")
        g, tid, te = held_templates[key]
        spots = rule['at'] if isinstance(rule.get('at'), list) else [rule.get('at')]
        if len(spots) > 1 and struct.unpack_from('<h', bytes.fromhex(te['RawParameterHex']), 10)[0] != -1:
            raise SystemExit(f"persistentBlades：模板 118 的 SlotID 不是 -1，多个挂点会互相顶掉")
        # overlapping 712 windows (ERTE 40051/40052 add a second one at 2-3 s) merge, or the light draws twice
        windows = []
        if 'clips' in rule and not re.search(rule['clips'], str(aid)):
            return []
        for e in sorted(row['Events'], key=lambda e: e['StartTime']):
            p = e['Parameters']
            if rule.get('during') == 'hits':
                #  only on hit frames. Window = the hit, widened to the main weapon's own swing light that
                # overlaps it (src 2 / <1000 or src 0 / 10xxx), which starts a little before the hit
                if e['Type'] != 1 or p.get('BehaviorJudgeID', -1) < 0:
                    continue
                start, end = e['StartTime'], e['EndTime']
                for x in row['Events']:
                    q = x['Parameters']
                    own = x['Type'] == 118 and ((q.get('DummyPolySource') == 2 and 0 <= q.get('DummyPolyBladeBaseID', -1) < 1000)
                                                or (q.get('DummyPolySource') == 0 and 10000 <= q.get('DummyPolyBladeBaseID', -1) < 11000))
                    if own and x['StartTime'] < end and start < x['EndTime']:
                        start, end = min(start, x['StartTime']), max(end, x['EndTime'])
                start = max(start, 0.0)
            else:
                if e['Type'] != 712 or not (p.get('RHModel1AbsorpPosParamCondition') or 0) > 0 or p.get('RHModel1ChangeType') not in (0, 1, 2):
                    continue
                start, end = max(e['StartTime'], 0.0), e['EndTime']
            if windows and start <= windows[-1][1]:
                windows[-1][1] = max(windows[-1][1], end)
                windows[-1][2].append(e['Index'])
            else:
                windows.append([start, end, [e['Index']]])
        out = []
        for start, end, indices in windows:
            for at in spots:
                ref = dict(source=src(g), action=tid, index=te['Index'], type=118, parameterSha256=te['RawParameterSha256'],
                           timeBits=dict(start=bits(start), end=bits(end)))
                target = spanned[rule['fx']] if rule.get('span') else fxmap.get(str(rule['fx']), rule['fx'])
                if target != rule['fx']:
                    ref['patches'] = [dict(offset=0, before=rule['fx'], after=int(target))]
                if 'tip' in rule:
                    raw = bytes.fromhex(te['RawParameterHex'])
                    word = struct.unpack_from('<i', raw, 8)[0]
                    ref.setdefault('patches', []).append(dict(offset=8, before=word, after=struct.unpack('<i', struct.pack(
                        '<hh', rule['tip'], struct.unpack_from('<h', raw, 10)[0]))[0]))
                if at is not None:
                    raw = bytes.fromhex(te['RawParameterHex'])
                    ref.setdefault('patches', []).append(dict(offset=4, before=struct.unpack_from('<i', raw, 4)[0],
                                                              after=struct.unpack('<i', struct.pack('<hh', 0, at))[0]))
                ref['_blade'] = (te['RawParameterHex'], start, end)
                out.append(ref)
                adapt.append(dict(group=d['group'], action=aid, event=indices[0], source=rule['fx'],
                                  decision=f"BLADE HELD {start:.2f}-{end:.2f} on {at or rule['dummy']} ({'hit' if rule.get('during') == 'hits' else '712'} events {indices}): {rule.get('reason', '')}"))
        return out

    def companions(d, aid, e, ref):
        """batch weapons[].bladeCompanions [{fx, with, reason}]: next to each Type 118 of source FXR `fx`, the same event
        with FXR `with` (already ported, single-point trails) and tip -1 on the same base dummy. the
        art's 450060 stayed invisible on 300->303 like NR's own two-point lights; the small scythe's 450521 shows."""
        out = []
        if ref is None or e['Type'] != 118:
            return out
        for rule in cfg[d['source']].get('bladeCompanions', []):
            if e['Parameters']['FFXID'] != rule['fx']:
                continue
            target = fxmap.get(str(rule['with']))
            if target is None:
                raise SystemExit(f"bladeCompanions：{rule['with']} 没有私有化（fxr/mapping.json），先让它被某个事件引用")
            raw = bytes.fromhex(e['RawParameterHex'])
            extra = dict(ref, patches=[dict(offset=0, before=rule['fx'], after=int(target))])
            tip = struct.unpack_from('<i', raw, 8)[0]
            single = struct.unpack('<i', struct.pack('<hh', -1, struct.unpack_from('<h', raw, 10)[0]))[0]
            if tip != single:
                extra['patches'].append(dict(offset=8, before=tip, after=single))
            # on the body's 10xxx copy of a right-weapon dummy, the form the lights that showed in game use (the small
            # scythe's 11410, 401002 on 10300 in the R1 follow-ups)
            src_base = struct.unpack_from('<i', raw, 4)[0]
            source, base = struct.unpack_from('<hh', raw, 4)
            if source == 2 and 0 <= base < 1000:
                extra['patches'].append(dict(offset=4, before=src_base, after=struct.unpack('<i', struct.pack('<hh', 0, 10000 + base))[0]))
            adapt.append(dict(group=d['group'], action=aid, event=e['Index'], source=rule['fx'],
                              decision=f"BLADE COMPANION {rule['with']} -> {target}: {rule.get('reason', '')}"))
            out.append(extra)
        return out

    def blade_slots(d, aid, events):
        """Every Type 118 gets a SlotID >= 0. NR's own 892 TAEs: ~4000 swing lights, all but ~80 on a slot >= 0, and
        every base-to-tip one has one; ERTE Friede's skill lights (450060, 450521, 401002) all carried -1 and none
        showed in NR while the same weapon's 401002 on slot 0 did. A -1 takes the lowest slot that no other light
        of the clip holds within 2 s (lights linger and a new light on a held slot replaces it)."""
        held, free = {}, []
        for ref in events:
            if '_blade' not in ref:
                continue
            raw, t0, t1 = ref.pop('_blade')
            if 'timeBits' in ref:
                t0, t1 = (struct.unpack('<f', struct.pack('<i', ref['timeBits'][k]))[0] for k in ('start', 'end'))
            patch = next((x for x in ref.get('patches', []) if x['offset'] == 8), None)
            word = patch['after'] if patch else struct.unpack_from('<i', bytes.fromhex(raw), 8)[0]
            tip, slot = struct.unpack('<hh', struct.pack('<i', word))
            if slot >= 0:
                held.setdefault(slot, []).append((t0, t1))
            else:
                free.append((t0, t1, tip, word, patch, ref))
        for t0, t1, tip, word, patch, ref in sorted(free, key=lambda x: x[:2]):
            slot = next(k for k in range(64) if all(t1 + 2.0 <= a or b + 2.0 <= t0 for a, b in held.get(k, [])))
            held.setdefault(slot, []).append((t0, t1))
            after = struct.unpack('<i', struct.pack('<hh', tip, slot))[0]
            if patch:
                patch['after'] = after
            else:
                ref.setdefault('patches', []).append(dict(offset=8, before=word, after=after))
            adapt.append(dict(group=d['group'], action=aid, event=ref.get('index'), source=None,
                              decision=f'BLADE SLOT -1 -> {slot} ({t0:.2f}-{t1:.2f})'))
    skeleton = []
    def extra_events(d, aid, a, row):
        """batch weapons[].extraEvents [{actions, type, match: {offset, value|float}, set: {offset: int},
        setFloat: {offset: float}, start, end, from?: {nrGroup, action}, reason}]: a copy of the action's own source
        event of `type` (the first whose value at `match.offset` is `match.value`/`match.float`) with those values and
        times (weapon-fixes 瞬雷 turns toward the stick at the start of each dash and chains on held L2 in a
        window after its hit). `from` takes the template from an NR native action instead (黑夜盾 parry window =
        the events of NR's own parry a692/40000)."""
        out = []
        for rule in cfg[d['source']].get('extraEvents', []):
            if aid not in rule['actions']:
                continue
            m = rule.get('match') or {}
            fr = rule.get('from')
            if fr:
                trow = nr_reader_tae(b, fr['nrGroup'])[fr['action']]
                tsrc, tact = ensure_nr_src(fr['nrGroup']), fr['action']
            else:
                trow, tsrc, tact = row, src(a['eventGroup']), a['eventAction']

            def value(e, off, flt):
                return struct.unpack_from('<f' if flt else '<i', bytes.fromhex(e['RawParameterHex']), off)[0]
            hit = [e for e in trow['Events'] if e['Type'] == rule['type'] and (
                not m or ('float' in m and abs(value(e, m['offset'], True) - m['float']) < 1e-3)
                or ('value' in m and value(e, m['offset'], False) == m['value']))]
            if not hit:
                where = f"NR a{fr['nrGroup']}/{fr['action']}" if fr else f"a{d['group']}/{aid}"
                raise SystemExit(f"extraEvents：{where} 没有可作模板的 Type{rule['type']} {m}")
            e = hit[0]
            patches = [dict(offset=int(k), before=value(e, int(k), False), after=int(v)) for k, v in (rule.get('set') or {}).items()]
            patches += [dict(offset=int(k), before=value(e, int(k), False), after=bits(float(v)))
                        for k, v in (rule.get('setFloat') or {}).items()]
            out.append(dict(source=tsrc, action=tact, index=e['Index'], type=e['Type'],
                            parameterSha256=e['RawParameterSha256'], patches=patches,
                            timeBits=dict(start=bits(rule['start']), end=bits(rule['end']))))
            adapt.append(dict(group=d['group'], action=aid, event=e['Index'], source=rule['type'],
                              decision=f"EXTRA EVENT {rule['start']}-{rule['end']} {patches}: {rule.get('reason', '')}"))
        return out

    def ensure_nr_src(g):
        if g not in nrsrc:
            nrsrc[g] = 'nr-' + str(g)
            p = pg.extract(b.effective('chr/c0000.anibnd.dcx'), f'a{g:02d}.tae', A / 'tae-source' / f'nr-{g}')
            sources.append(dict(id=nrsrc[g], path=str(p), sha256=sha(p)))
        return nrsrc[g]

    # Charged-attack affix donor: NR native a25.tae 30500 (18 conditional Type2 events for 8 melee charged affixes)
    CHARGED_STATES = {2211, 2213, 2214, 2216, 2218, 2221, 2224, 2228}
    def t2_sig(e):
        raw = bytes.fromhex(e['RawParameterHex'])
        return struct.unpack_from('<i', raw, 8)[0], struct.unpack_from('<h', raw, 14)[0]
    def is_charged_hook(e):
        return e['Type'] == 2 and len(e['RawParameterHex']) >= 32 and 9000 <= t2_sig(e)[0] <= 9085 and t2_sig(e)[1] in CHARGED_STATES
    def is_direct_t1(e):
        raw = bytes.fromhex(e['RawParameterHex'])
        return e['Type'] == 1 and len(raw) >= 16 and struct.unpack_from('<h', raw, 14)[0] == 0 and struct.unpack_from('<i', raw, 8)[0] >= 0
    def is_bullet_t2(e):
        if e['Type'] != 2 or len(e['RawParameterHex']) < 32:
            return False
        j, st = t2_sig(e)
        return st == 0 and j >= 0 and not (8000 <= j < 10000)
    def has_full_charge_100280(evs):
        return any(e['Type'] in (66, 67) and len(e['RawParameterHex']) >= 8 and struct.unpack_from('<i', bytes.fromhex(e['RawParameterHex']), 0)[0] == 100280 for e in evs)

    nr_a25_30500 = nr_reader_tae(b, 25)[30500]
    nr_a25_src = ensure_nr_src(25)
    charged_donor_hit = min(e['StartTime'] for e in nr_a25_30500['Events'] if is_direct_t1(e))
    charged_donor_events = [e for e in nr_a25_30500['Events'] if is_charged_hook(e)]
    charged_donor_bf = next(e for e in charged_donor_events if t2_sig(e) == (9010, 2213))
    assert len(charged_donor_events) >= 16, f'Unexpected charged donor event count in a25 30500: {len(charged_donor_events)}'

    stub_count, jump530_count, charged_act_count, charged_ev_count = 0, 0, 0, 0
    for d in D:
        if d.get('noPrivateTae'):
            continue
        acts, owner = [], {}
        nr_rows = nr_action_rows(b, d)
        nr_base_rows = nr_reader_tae(b, d['baseGroup']) or {}
        nr_spec_rows = (nr_reader_tae(b, d['specialGroup']) or {}) if d['specialGroup'] else {}
        splices = {s['action']: s for s in cfg[d['source']].get('splices', [])}
        # Claim each logical action's own clip slot before assigning preferred
        # source physical numbers. Otherwise an earlier imported clip can take
        # 39900, leaving the actual 39900 action no fallback slot (melee-c).
        # This uses only existing selected action IDs, not an unreserved alias.
        for claim_id, claim in d['actions'].items():
            resolver = (lambda c: nr_reader_tae(b, c)) if claim.get('nr') else reader.tae
            cp = pg.resolve_physical(resolver, claim['group'], claim['action'])
            cname = f'a{cp[0]:03d}_{cp[1]:06d}.hkx'
            csplice = splices.get(int(claim_id)) if claim.get('nr') else None
            if csplice:
                into = d['actions'][str(csplice['into'])]
                tp = pg.resolve_physical(reader.tae, into['group'], into['action'])
                cname += f'+a{tp[0]:03d}_{tp[1]:06d}.hkx'
            owner[int(claim_id)] = cname
        for aidstr, a in sorted(d['actions'].items(), key=lambda x: int(x[0])):
            aid = int(aidstr)
            if a.get('nr'):
                # NR's own action (plan.py nrActions): NR's clip (already NR, same a9x bank and compendium as the
                # private clips) and NR's events as they are, plus the weapon's extra events
                row = nr_rows[aid]
                pair = pg.resolve_physical(lambda c: nr_reader_tae(b, c), a['group'], a['action'])
                name = f'a{pair[0]:03d}_{pair[1]:06d}.hkx'
                converted, comp = nr_clip(b, name, compendium=True)
                sp = splices.get(aid)
                if sp:
                    # batch.json splices (splice.py): this NR clip up to `at`, then the weapon's own `into` action
                    from splice import spliced_clip
                    into = d['actions'][str(sp['into'])]
                    tp = pg.resolve_physical(reader.tae, into['group'], into['action'])
                    tname = f'a{tp[0]:03d}_{tp[1]:06d}.hkx'
                    if not skeleton:
                        skeleton.append(pg.extract(b.effective('chr/c0000.anibnd.dcx'), 'Skeleton.hkx', A / 'splice-skeleton'))
                    t = loose[tname.lower()]
                    converted = spliced_clip(converted, comp, t['path'], t['compendium'], skeleton[0], sp)
                    name = name + '+' + tname
            else:
                pair = pg.resolve_physical(reader.tae, a['group'], a['action'])
                name = f'a{pair[0]:03d}_{pair[1]:06d}.hkx'
                converted = CACHE / 'converted' / (loose[name.lower()]['sha256'] + '.hkx')
                if not converted.exists():
                    raise SystemExit('缺 NR 转换结果 ' + str(converted))
            # actions sharing one source clip share it here too, under the source's action number: ERR 31240/31250 play
            # a241_031230, and a private copy named 031240 is compared (and differs) as a re-encoded clip
            # (anim-physical-drift, melee-b ). A number already holding another clip keeps the action's own.
            phys = pair[1] if owner.setdefault(pair[1], name) == name else aid
            if owner.setdefault(phys, name) != name:
                raise SystemExit(f'a{d["group"]}_{phys:06d} 同时要放两个不同的源 clip')
            dest = A / 'hkx' / f'a{d["group"]:03d}_{phys:06d}.hkx'
            link(converted, dest)
            # preserve native ImportOtherAnim stubs (repelled 319xx/339xx/359xx, crits 317xx, dual 34xxx)
            # when both NR baseGroup and ERR baseGroup define the action as an ImportOtherAnim stub and specialGroup
            # did not override it.
            if (not a.get('nr') and a['group'] == d['baseGroup'] and aid in nr_base_rows
                    and nr_base_rows[aid].get('MiniHeader') == 'ImportOtherAnim'
                    and reader.tae(a['group'])[a['action']].get('MiniHeader') == 'ImportOtherAnim'):
                nr_stub = nr_base_rows[aid]
                nr_imp = int(nr_stub['ImportedAnimation'])
                sid_nr = ensure_nr_src(d['baseGroup'])
                own_evs = [dict(source=sid_nr, action=aid, index=e['Index'], type=e['Type'],
                                parameterSha256=e['RawParameterSha256']) for e in nr_stub['Events']]
                acts.append(dict(id=aid, animationFileName=nr_stub['AnimFileName'],
                                 importMiniFrom=dict(source=sid_nr, action=aid, expectedImportFromAnimId=nr_imp,
                                                     importFromAnimId=nr_imp),
                                 events=own_evs))
                carriers.append(dict(weapon=d['target'], sourceGroup=a['group'], sourceAction=a['action'], sourcePhysical=name,
                                     targetGroup=d['group'], targetAction=aid, path=str(dest), sha256=sha(dest)))
                stub_count += 1
                continue
            if a.get('nr'):
                g = a['eventGroup']
                ensure_nr_src(g)
                nr_ref = lambda e: dict(source=nrsrc[g], action=a['eventAction'], index=e['Index'], type=e['Type'],
                                        parameterSha256=e['RawParameterSha256'],
                                        **({'_blade': (e['RawParameterHex'], e['StartTime'], e['EndTime'])} if e['Type'] == 118 else {}))
                if sp:
                    from splice import splice_events
                    trow = reader.tae(into['eventGroup'])[into['eventAction']]
                    events, kept = [], []
                    for which, e, t0, t1 in splice_events(row, trow, sp):
                        ref = nr_ref(e) if which == 'first' else err_ref(d, aid, into, e)
                        if ref is None:
                            continue
                        h0, h1 = hit_span(d, row, e, t0, t1, any_attack=True) or (t0, t1)
                        ref['timeBits'] = dict(start=bits(h0), end=bits(h1))
                        events.append(ref)
                        if which != 'first':
                            events += companions(d, aid, e, ref)
                        kept.append(dict(e, StartTime=t0, EndTime=t1))
                    row = dict(row, Events=kept)
                else:
                    events = []
                    for e in row['Events']:
                        ref, span = nr_ref(e), hit_span(d, row, e, e['StartTime'], e['EndTime'], any_attack=True)
                        if span:
                            ref['timeBits'] = dict(start=bits(span[0]), end=bits(span[1]))
                        events.append(ref)
                events += path_bullets(d, row, templates, src, fxmap, scaled, any_attack=True, aid=aid)
            else:
                row = reader.tae(a['eventGroup'])[a['eventAction']]
                events = []
            persistent = cfg[d['source']].get('persistentBlades', []) if not a.get('nr') else []
            # batch.json weapons[].cancelAfterHit [{actions, flags?, reason}]: the action's cancel windows (ChrActionFlag
            # FlagType and their Type300 early activations, default 4/16/26/29/103/104/107) that open before the last
            # Type1/2 hit ends start at that hit end instead (Type300 keeps its length); later windows stay as they are.
            # ERR 恶兵锁镰's left whip 35000-35030 open the combo window at or before the hit (35030: JT4 0.533, hit
            # 0.767-0.867); NR takes the next L1 there and the swing never
            # lands (every mashed swing left at 0.3-0.6 s, no sound, no damage). NR's own
            # left attacks open JT4 0.27-0.47 s after the hit (a030 35000: hit 0.467-0.567, JT4 0.833).
            cah = None if a.get('nr') else next((r for r in cfg[d['source']].get('cancelAfterHit', []) if aid in r['actions']), None)
            cah_end = None
            if cah:
                cah_flags = set(cah.get('flags', [4, 16, 26, 29, 103, 104, 107]))

                def cancel_id(x):
                    p = x.get('Parameters') or {}
                    return p.get('FlagType') if x['Type'] == 0 else p.get('JumpTableID_ToActivateEarly') if x['Type'] == 300 else None
                hit_ends = [x['EndTime'] for x in row['Events'] if x['Type'] in (1, 2)]
                if not hit_ends or not any(cancel_id(x) in cah_flags for x in row['Events']):
                    raise SystemExit(f"cancelAfterHit：a{d['group']}/{aid} 没有判定或没有 {sorted(cah_flags)} 的取消窗口")
                cah_end = max(hit_ends)
            for e in row['Events'] if not a.get('nr') else []:
                if any(replaced(rule, e) for rule in persistent):
                    continue  # replaced by one light over the whole second-model window (persistentBlades)
                ref, span = err_ref(d, aid, a, e), hit_span(d, row, e, e['StartTime'], e['EndTime'])
                if ref is not None:
                    if span:
                        ref['timeBits'] = dict(start=bits(span[0]), end=bits(span[1]))
                    if cah_end is not None and cancel_id(e) in cah_flags and e['StartTime'] < cah_end - 1e-4:
                        s0 = cah_end
                        s1 = e['EndTime'] + s0 - e['StartTime'] if e['Type'] == 300 else max(e['EndTime'], s0 + 1 / 30)
                        ref['timeBits'] = dict(start=bits(s0), end=bits(s1))
                        adapt.append(dict(group=d['group'], action=aid, event=e['Index'], source=cancel_id(e),
                                          decision=f"CANCEL AFTER HIT {e['StartTime']:.3f}-{e['EndTime']:.3f} -> {s0:.3f}-{s1:.3f}: {cah.get('reason', '')}"))
                    events.append(ref)
                    events += companions(d, aid, e, ref)
            for rule in persistent:
                events += held_lights(d, aid, a, row, rule)
            if not a.get('nr') and (d.get('pathBullets') or d.get('toughness')):
                events += path_bullets(d, row, templates, src, fxmap, scaled, aid=aid)
            if not a.get('nr'):
                events += extra_events(d, aid, a, row)
            blade_slots(d, aid, events)
            # append NR native jump-attack downward push (Type 530 InvokeChrPhysicsVelocity RowID 10000)
            # at the end of events, aligned to this action's own first attack start time.
            if not any(ev.get('type') == 530 for ev in events):
                def _find_530(g, rows):
                    jr = rows.get(aid)
                    if not jr:
                        return None
                    es = [e for e in jr['Events'] if e['Type'] == 530 and e['RawParameterHex'].lower() == '10270000000000000000000000000000']
                    return (g, jr, es) if es else None
                nr_jump = _find_530(d['specialGroup'], nr_spec_rows) or _find_530(d['baseGroup'], nr_base_rows)
                if nr_jump:
                    jg, jrow, e530s = nr_jump
                    if e530s:
                        our_hits = [e['StartTime'] for e in row['Events'] if e['Type'] == 1 and e['Parameters'].get('BehaviorJudgeID', -1) >= 0]
                        nr_hits = [e['StartTime'] for e in jrow['Events'] if e['Type'] == 1 and e['Parameters'].get('BehaviorJudgeID', -1) >= 0]
                        shift = (min(our_hits) - min(nr_hits)) if (our_hits and nr_hits) else 0.0
                        jsrc = ensure_nr_src(jg)
                        for e530 in e530s:
                            ev530 = dict(source=jsrc, action=aid, index=e530['Index'], type=530, parameterSha256=e530['RawParameterSha256'])
                            if abs(shift) > 1e-4:
                                ev530['timeBits'] = dict(start=bits(max(0.0, e530['StartTime'] + shift)),
                                                         end=bits(max(0.0, e530['EndTime'] + shift)))
                            events.append(ev530)
                            jump530_count += 1
            # Charged-attack affix triggers: clone native a25 30500 Type2
            # 9000-9085 events into every full-charge (100280) action lacking them, plus 30 Hz blackflame 9010.
            if not a.get('nr') and has_full_charge_100280(row['Events']) and not any(is_charged_hook(e) for e in row['Events']):
                hits = sorted((e for e in row['Events'] if is_direct_t1(e)), key=lambda e: e['StartTime'])
                if not hits:
                    hits = sorted((e for e in row['Events'] if is_bullet_t2(e)), key=lambda e: e['StartTime'])
                if hits:
                    first_hit = hits[0]['StartTime']
                    scale_t = lambda x: max(0.0, x / charged_donor_hit * first_hit) if x < charged_donor_hit else first_hit + x - charged_donor_hit
                    for ce in charged_donor_events:
                        if t2_sig(ce) == (9010, 2213):
                            continue
                        s_t, e_t = scale_t(ce['StartTime']), scale_t(ce['EndTime'])
                        events.append(dict(source=nr_a25_src, action=30500, index=ce['Index'], type=2,
                                           parameterSha256=ce['RawParameterSha256'],
                                           timeBits=dict(start=bits(s_t), end=bits(e_t))))
                        charged_ev_count += 1
                    windows = []
                    for h in hits:
                        hs, he = h['StartTime'], h['EndTime']
                        if he <= hs:
                            continue
                        if windows and hs <= windows[-1][1] + 1e-5:
                            windows[-1][1] = max(windows[-1][1], he)
                        else:
                            windows.append([hs, he])
                    for ws, we in windows:
                        n_slices = math.ceil((we - ws) * 30 - 1e-4)
                        for idx in range(n_slices):
                            ts = ws + idx / 30.0
                            te = min(ts + 1.0 / 30.0, we)
                            events.append(dict(source=nr_a25_src, action=30500, index=charged_donor_bf['Index'], type=2,
                                               parameterSha256=charged_donor_bf['RawParameterSha256'],
                                               timeBits=dict(start=bits(ts), end=bits(te))))
                            charged_ev_count += 1
                    charged_act_count += 1
            acts.append(dict(id=aid, animationFileName=row['AnimFileName'], physicalAnimationId=d['group'] * 1000000 + phys,
                             importsHKX=phys != aid, loop=bool((row.get('PhysicalImport') or {}).get('IsLoopByDefault', False)), events=events))
            carriers.append(dict(weapon=d['target'], sourceGroup=a['group'], sourceAction=a['action'], sourcePhysical=name,
                                 targetGroup=d['group'], targetAction=aid, path=str(dest), sha256=sha(dest)))
        outputs.append(dict(path=str(A / f'a{d["group"]}.tae'), headerSource='nr-header', internalId=d['group'] * 1000000, actions=acts))
    print('ACTIONS_ENHANCED', 'STUBS', stub_count, 'JUMP530', jump530_count, 'CHARGED_ACTS', charged_act_count, 'CHARGED_EVS', charged_ev_count, flush=True)
    save(A / 'tae-request.json', dict(schemaVersion=1, soulsFormatsAssembly=str(NET / 'SoulsFormats.dll'),
                                      oodlePath=str(NET / 'oo2core_9_win64.dll'), reportPath=str(A / 'tae-build-report.json'),
                                      sources=sources, outputs=outputs))
    kept = {Path(c['path']).name for c in carriers}
    for f in (A / 'hkx').glob('*.hkx'):
        if f.name not in kept:
            f.unlink()  # an earlier run's per-action copy assemble would otherwise still ship
    save(A / 'carriers.json', carriers)
    save(A / 'adaptations.json', adapt)
    for o in outputs:
        Path(o['path']).unlink(missing_ok=True)
    b.run(['pwsh', '-NoProfile', '-File', TAE_BUILD, '-RequestPath', A / 'tae-request.json'], 'actions/build-tae')
    for o in outputs:
        b.run([TAE_TOOL, 'inventory', o['path'], Path(o['path']).with_suffix('.inventory.json')], 'actions/inventory-' + Path(o['path']).stem)
    b.run(['pwsh', '-NoProfile', '-File', HERE / 'tae-headers.ps1', '-Dir', A], 'actions/headers')
    print('TAE', len(outputs), 'ACTIONS', len(carriers), 'REMOVED_EVENTS', len(adapt), flush=True)
