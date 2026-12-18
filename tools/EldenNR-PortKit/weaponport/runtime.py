"""runtime: private behavior routes + HKS producers.

CMSG: every NR attack node (right/left/both 30000-39999, skill 40000-40030) whose clips play a source group gets a
constant-route switch on the hand's route variable (an unused native DebugNN reserved by reserve.py; selector = weapon slot) to the weapon's private HKX; nodes without the
source action keep the original branch (runtime/route-gaps.json).
HKS: <prefix>Groups (slot -> weapon group) feeds the four route variables from ExecEvent*/NRCurvedRouteUpdate;
the weapon's own skill uses ERR's SwordArtsOneShot_onUpdate (category from the weapon, ERRHook_Arts removed).

Optional batch.json "speed" (ERR HKS playback-speed logic of a weapon, melee-a  灵魂剑刃戟):
    {"variable": "NRCurvedSpiritSpeed", "weapons": [18500000],
     "lua": "if env(GetSpEffectID, {sp:5075001}) == TRUE and env(GetStateChangeType, 30080) == TRUE then\\n    speed = 1.1\\n    act(AddSpEffect, {sp:5075010})\\nend"}
{sp:N} is the source SpEffect N (plan adds it to the closure, here it becomes the private ID). "variable" is an
existing real behavior variable (default NRCurvedSpiritSpeed, melee-a ).
Writes runtime/{selection,recipe,behavior-spec,hks-spec,variables,route-gaps,template-adaptations}.json.
"""
from __future__ import annotations

import collections
import copy
import re
import sys
from pathlib import Path

from core import P, load, save, sha
from assemble import physical_binder
from hks_source import readable

ROUTE_TOOL = P / 'tools/EldenNR-HavokExactCmsgRouteTool/bin/Release/net8.0/EldenNR-HavokExactCmsgRouteTool.exe'
GRAPH = P / 'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe'
HANDS = ['right', 'left', 'both', 'skill']
RANGED = ('Arrow', 'Bow', 'Bolt', 'Magic', 'Crossbow')
WRAPPED = ['NRCurvedRouteUpdate', 'ExecEvent', 'ExecEventSync', 'ExecEventNoReset', 'ExecEventSyncNoReset', 'ExecEventAllBody']


def speed_lua(b, spmap):
    cfg = b.cfg.get('speed')
    if not cfg:
        return None, set(), ''
    lua = re.sub(r'\{sp:(\d+)\}', lambda m: str(spmap[m[1]]), cfg['lua'])
    # an existing real variable of the base graph: retype-unused-variables only makes ints (melee-a )
    return cfg.get('variable', 'NRCurvedSpiritSpeed'), set(cfg['weapons']), lua


def runtime(b):
    sys.path[:0] = [str(P / 'tools/HksSemanticAdapter')]
    import port_gates as pg
    import SourceFunctionPatch as sf
    R = b.work / 'runtime'
    R.mkdir(exist_ok=True)
    A = b.work / 'actions'
    D = load(b.work / 'design.json')
    im = load(b.work / 'idmap.json')
    graph = load(b.work / 'source/base-graph.json')['path']
    full = b.work / 'base-cmsg-full.json'
    if not full.exists():
        b.run([ROUTE_TOOL, 'inspect', pg.NRREG, graph, full], 'runtime/inspect-cmsg')
    G = load(full)
    vars_ = {h: load(b.work / 'variables.json')['roles'][h] for h in HANDS}  # reserved unused DebugNN (reserve.py)
    speed, speed_weapons, speed_body = speed_lua(b, im['params'].get('SpEffectParam', {}))
    suffix = '_' + (b.prefix[2:] if b.prefix.startswith('NR') else b.prefix)
    policies, gaps, adaptations = {h: [] for h in HANDS}, [], []
    unique = collections.Counter(n['Name'] for n in G['Nodes'])

    def core(c, ignored=('m_name', 'm_animationName', 'AnimationTableValue')):
        return {k: v for k, v in c['ClipSemantics'].items() if k not in ignored}

    def template(n, clips):
        counts = collections.Counter(c['m_name'] for c in n['Children'])
        for c in clips:
            if counts[c['m_name']] == 1:
                return c
        for c in n['Children']:
            if counts[c['m_name']] == 1 and core(c) == core(clips[0]):
                return c
        raise SystemExit('没有唯一的播放模板 ' + n['Name'])

    def unbound(node, clip):
        # A speed-routed private clip must not inherit the old weapon's dynamic binding set.
        if not clip['HasVariableBindings']:
            return node, clip
        ignored = ('m_name', 'm_animationName', 'AnimationTableValue', 'VariableBindings')
        for other in G['Nodes']:
            if unique[other['Name']] != 1:
                continue
            counts = collections.Counter(c['m_name'] for c in other['Children'])
            for c in other['Children']:
                if counts[c['m_name']] == 1 and not c.get('HasVariableBindings', True) and core(c, ignored) == core(clip, ignored):
                    adaptations.append(dict(sourceNode=node['Name'], sourceClip=clip['m_name'],
                                            sourceSpeedBindings=clip['ClipSemantics']['VariableBindings']['Bindings'],
                                            templateNode=other['Name'], templateClip=c['m_name'],
                                            proof='All non-name, non-speed-binding ClipSemantics are identical'))
                    return other, c
        raise SystemExit('没有等价的无绑定模板 ' + node['Name'])

    # actions.py stores actions that share one source clip under that clip's number (a241_031240 plays a241_031230)
    clip_of = {(x['targetGroup'], x['targetAction']): Path(x['path']) for x in load(A / 'carriers.json')}
    # Preserved native ImportOtherAnim stubs () inherit NR's baseGroup action verbatim; keep their native
    # CMSG branches instead of emitting ExactRoutes whose LogicalAnimation != PhysicalAnimation (anim-name-encoding).
    stubs = {(o['internalId'] // 1000000, a['id'])
             for o in load(A / 'tae-request.json')['outputs']
             for a in o['actions'] if 'importMiniFrom' in a}

    def mapped_action(d, tn_name, aid):
        by_node = b.cfg.get('routeActionOverrides', {}).get(tn_name, {}).get(str(d['source']))
        if by_node is not None:
            return int(by_node)
        by_aid = b.cfg.get('routeActionByAnimId', {}).get(str(d['source']), {}).get(str(aid))
        return int(by_aid) if by_aid is not None else aid

    def route(d, aid, tn, clip):
        f = clip_of[d['group'], aid]
        rt = dict(Selector=d['slot'], LogicalAnimation=f'a{d["group"]:03d}_{aid:06d}', PhysicalAnimation=f.stem, TemplateNode=tn['Name'],
                  TemplateClip=clip['m_name'], PhysicalPath='asset:' + sha(f), PhysicalSha256=sha(f))
        return rt

    for n in G['Nodes']:
        aid, off, hand, routes = n['m_animId'], n['OffsetType'], None, []
        if off in (13, 14, 16) and 30000 <= aid < 40000 and not any(k in n['Name'] for k in RANGED):
            hand = 'left' if off == 14 or n['Name'].startswith('AttackLeft') else 'both' if 'Both' in n['Name'] else 'right'
            for d in D:
                if d.get('noPrivateTae'):
                    continue
                # NR-only actions (plan.py nrActions) are routed from their NR group's clip (Guardian's a271)
                nr = d['actions'].get(str(aid), {}).get('nr') and d['actions'][str(aid)]['group']
                prefixes = tuple(f'a{g:03d}_' for g in (d['baseGroup'], d['specialGroup'], nr) if g)
                clips = [c for c in n['Children'] if c.get('m_animationName', '').startswith(prefixes)]
                if not clips:
                    continue
                if str(aid) not in d['actions']:
                    gaps.append(dict(weapon=d['source'], node=n['Name'], action=aid, reason='No physical source action; original branch remains'))
                    continue
                if (d['group'], aid) in stubs:
                    gaps.append(dict(weapon=d['source'], node=n['Name'], action=aid, reason='Preserved native ImportOtherAnim stub; original branch remains'))
                    continue
                clip, tn = template(n, clips), n
                if d['source'] in speed_weapons:
                    tn, clip = unbound(n, clip)
                rt = route(d, mapped_action(d, tn['Name'], aid), tn, clip)
                if d['source'] in speed_weapons:
                    rt['PlaybackSpeedVariable'] = speed
                routes.append(rt)
        elif off == 0 and not any(k in n['Name'] for k in RANGED):
            # an exact-ID node of an NR group the weapon copies with an offset (plan.py nrActions `offset`, the FIA
            # Guardian halberd a687) plays the private copy
            hand = 'left' if n['Name'].startswith('AttackLeft') else 'both' if 'Both' in n['Name'] else 'right'
            for d in D:
                if d.get('noPrivateTae'):
                    continue
                own = [int(k) for k, a in d['actions'].items() if a.get('routeAnim') == aid]
                clips = [c for c in n['Children'] if c.get('m_animationName')]
                if own and clips:
                    routes.append(route(d, mapped_action(d, n['Name'], own[0]), n, template(n, clips)))
        elif off == 18 and 40000 <= aid <= b.cfg.get('artActionMax', 40030):
            hand = 'skill'
            clips = [c for c in n['Children'] if c.get('m_animationName', '').startswith('a600_')] or \
                    [c for c in n['Children'] if c.get('m_animationName')]
            if not clips:
                continue
            clip = template(n, clips)
            for d in D:
                if d.get('noPrivateTae'):
                    continue
                target_aid = mapped_action(d, n['Name'], aid)
                if str(target_aid) not in d['actions']:
                    # ERR's kusarigama (spAtk 224) plays its rolling art's whip version 40580..40588 when held left (ERR
                    # HKS SwordArtsRolling, SwordArtsRollingCategory 1); NR's category-1 nodes are 40280..40288 (special-grip )
                    if d.get('sourceSpecialCategory') == 224 and 40280 <= aid <= 40288 and str(aid + 300) in d['actions']:
                        target_aid = aid + 300
                    else:
                        continue
                elif ('NoMP' in n['Name'] and aid in (40033, 40034, 40043, 40044) and str(aid + 5) in d['actions']
                      and 'IsHalfBlendArts' in (d.get('sourceArtSemantics') or {}).get('lists', [])):
                    target_aid = aid + 5  # a half-blend art's out-of-FP clips (Nanaya's Torch 40038/39/48/49)
                preferred = b.cfg.get('artTemplateGroups', {}).get(str(d['source']), [])
                matches = [c for g in preferred for c in n['Children'] if c.get('m_animationName', '').startswith(f'a{g:03d}_')]
                rt = route(d, target_aid, n, template(n, matches) if matches else clip)
                routes.append(rt)
        if routes:
            # an exact-ID node's 687030710 becomes 217730710: the action number changes with the copy
            policies[hand].append(dict(Name=n['Name'], ExpectedOffsetType=off, ExpectedAnimationId=aid, Routes=routes,
                                       **({'PermitStageRemap': True} if off == 0 or any(int(r['LogicalAnimation'].split('_')[1]) != aid for r in routes) else {})))
    # the unused native symbols take the route (int) / playback-speed (real) variable shape first
    steps = [dict(kind='retypeUnusedVariables', policy=dict(Schema='EldenNR.RetypeUnusedVariables.v1', ExpectedRegistrySha256=sha(pg.NRREG),
                                                             Template='NRCurvedArtRoute', Variables=list(vars_.values())))]
    names = []
    for hand, nodes in policies.items():
        if not nodes:
            continue
        p = dict(Schema='EldenNR.CmsgConstantRoutes.v1', ExpectedRegistrySha256=sha(pg.NRREG), ExpectedInputSha256=G['Graph']['Sha256'],
                 VariableName=vars_[hand], VariableTemplate='NRCurvedArtRoute', ManualTemplate='SwordArtsOneShot Selector',
                 SelectorCount=len(D), NameSuffix=suffix, Nodes=nodes, ReuseExistingVariable=True)
        if hand != 'skill' and speed:
            p['PlaybackSpeedVariables'] = [dict(Name=speed, Template='NRCurvedSpiritSpeed', InitialValue=1.0)]
        steps.append(dict(kind='constant', policy=p))
        for n in nodes:
            names += [n['Name'], n['Name'] + suffix + '_ExactRouteSwitch'] + [n['Name'] + suffix + '_ExactRoute_' + str(rt['Selector']) for rt in n['Routes']]
    names += [r['templateNode'] for r in adaptations]
    amb = set(G['DuplicateNames'])
    selection = dict(Nodes=sorted(set(names) - amb), NodeGroups=sorted(set(names) & amb),
                     Variables=list(vars_.values()) + ([speed] if speed else []), States=[], IncomingNodes=[])
    if (R / 'selection.json').exists() and load(R / 'selection.json') != selection:
        (R / 'before.json').unlink(missing_ok=True)
    save(R / 'selection.json', selection)
    save(R / 'route-gaps.json', gaps)
    save(R / 'template-adaptations.json', adaptations)
    assets = {sha(f): str(f) for f in (A / 'hkx').glob('*.hkx')}
    current = Path(G['Graph']['Path'])
    if not (R / 'before.json').exists():
        b.run([GRAPH, 'inspect-route-contract', pg.NRREG, current, R / 'selection.json', R / 'before.json'], 'runtime/before')
    for i, stage in enumerate(steps):
        p = copy.deepcopy(stage['policy'])
        p['ExpectedInputSha256'] = sha(current)
        for n in p.get('Nodes', []):
            for rt in n['Routes']:
                rt['PhysicalPath'] = assets[rt['PhysicalSha256']]
        policy, out = R / f'stage-{i}.json', R / f'stage-{i}.hkx'
        if out.exists() and (not policy.exists() or load(policy) != p):
            out.unlink()
        save(policy, p)
        if not out.exists():
            if stage['kind'] == 'retypeUnusedVariables':
                b.run([GRAPH, 'retype-unused-variables', pg.NRREG, current, p['Template'], ','.join(p['Variables']), out], f'runtime/route-{i}')
            else:
                b.run([GRAPH, 'constant-cmsg-routes', pg.NRREG, current, policy, out, R / f'stage-{i}-report.json'], f'runtime/route-{i}')
        current = out
    (R / 'after.json').unlink(missing_ok=True)
    b.run([GRAPH, 'inspect-route-contract', pg.NRREG, current, R / 'selection.json', R / 'after.json'], 'runtime/after')
    save(R / 'recipe.json', dict(schema='EldenNR.BehaviorRouteRecipe.v1', carriers=[], selection=selection,
                                 before=load(R / 'before.json'), after=load(R / 'after.json'), steps=steps))
    save(R / 'behavior-spec.json', dict(memberId=7000500, payload=str(R / 'recipe.json'), externalOwnerPaths=sorted({physical_binder(b, d['group']) for d in D if not d.get('noPrivateTae')}),
                                        stagePhysicalAssets=[dict(sha256=h, payload=p) for h, p in sorted(assets.items())]))
    hks(b, sf, D, vars_, speed, speed_body, speed_weapons)
    print('RUNTIME', [(h, len(n), sum(len(x['Routes']) for x in n)) for h, n in policies.items()], 'GAPS', len(gaps),
          'SPEED_TEMPLATES', len(adaptations), flush=True)


def hks(b, sf, D, vars_, speed, speed_body, speed_weapons):
    R, X = b.work / 'runtime', b.prefix
    base = b.effective('action/script/c0000.hks').read_text('utf-8-sig')
    _, decl = sf.parse(base)
    decl = [d for d in decl if d['parentFunctionId'] is None]
    units, required = [], {}

    def unit(kind, name, source):
        units.append(dict(kind=kind, name=name, source=source))

    def capture(name):
        ds = [d for d in decl if d['name'] == name]
        if not ds:
            raise SystemExit('基底 HKS 没有函数 ' + name)
        required[name] = base[ds[-1]['start']:ds[-1]['end']]
        alias = X + 'Original' + name
        # private globals, not locals: Lua 5.1 allows 200 main-chunk locals and the weapon tails had used them up
        # (combo: 205, HKS never loaded, T-pose). hks_source_tail / call-graph gates accept this form.
        unit('global', alias, f'{alias} = {name}')
        return alias

    # slot -> weapon group, searched by slot: indexing a table with the special category number makes PortKit's
    # category reader treat every slot number as a special category (hks-param-binding, melee-b )
    routed = [d for d in D if not d.get('noPrivateTae')]
    groups = ', '.join(f'[{d["slot"]}]={d["group"]}' for d in routed)
    # an NR art (plan.py nrArt) is NR's own skill: no owner, NR's SwordArtsOneShot and a6xx nodes play it
    arts = ', '.join(f'[{d["slot"]}]={-1 if d.get("nrArt") else d["artType"]}' for d in routed)
    unit('global', X + 'Groups', f'{X}Groups = {{{groups}}}')
    unit('global', X + 'Arts', f'{X}Arts = {{{arts}}}')
    unit('function', X + 'HandRoute', f'''function {X}HandRoute(hand)
    local category = env(GetEquipWeaponSpecialCategoryNumber, hand)
    for owner = 1, {max(d["slot"] for d in D)} do
        if {X}Groups[owner] == category then return owner end
    end
    return 0
end''')
    unit('function', X + 'SkillOwner', f'''function {X}SkillOwner()
    if c_SwordArtsHand ~= HAND_RIGHT and c_SwordArtsHand ~= HAND_LEFT then return 0 end
    local owner = {X}HandRoute(c_SwordArtsHand)
    if owner > 0 and {X}Arts[owner] == c_SwordArtsID then return owner end
    return 0
end''')
    speed_lines = ''
    if speed:
        body = '\n'.join('    ' + line for line in speed_body.splitlines())
        # the speed variable is shared with its native owner: write it only while one of our speed weapons is held
        held = ' or '.join(f'{X}HandRoute(HAND_{h}) == {d["slot"]}' for d in D if d['source'] in speed_weapons for h in ('RIGHT', 'LEFT'))
        speed_lines = f'\n    local speed = 1\n{body}\n    if {held} then\n        SetVariable("{speed}", speed)\n    end'
    # a renumbered art (plan.art_types) gets ERR's table entries of its source type; the base tables have none for it
    tables = ''
    for d in D:
        sem = d.get('sourceArtSemantics') or {}
        if d['artType'] == d.get('sourceArtType', d['artType']):
            continue
        # Renumbered list memberships are installed below, not silently lost.
        for table, value in sorted(sem.get('tables', {}).items()):
            tables += f"\n    if {table}[{d['artType']}] == nil then {table}[{d['artType']}] = {{{value}}} end"
    # Source skill predicates are keyed by swordArtsType. Extend only private
    # newly assigned numbers and delegate every existing type to the base.
    # ERR Thiollier's type 322 belongs to IsShieldArts; its private type must too.
    memberships = {}
    half_blend_ids = set()
    for d in D:
        if d.get('nrArt') or d['artType'] == d.get('sourceArtType', d['artType']):
            continue
        for name in (d.get('sourceArtSemantics') or {}).get('lists', []):
            if name == 'IsHalfBlendArts':
                half_blend_ids.add(d['artType'])
                continue
            if name in WRAPPED:
                raise SystemExit(f'{name}: source classification requires a dedicated wrapper')
            memberships.setdefault(name, set()).add(d['artType'])
    for name, ids in sorted(memberships.items()):
        alias = capture(name)
        condition = ' or '.join(f'arts_id == {i}' for i in sorted(ids))
        unit('function', name, f'function {name}(arts_id)\n    if {condition} then return TRUE end\n    return {alias}(arts_id)\nend')
    # batch.json weapons[].attackChain: a source mod's own follow-up (Friede scythe FriedeStanceChainAttack in its
    # ExecAttack): while one of `spEffects` is on and the right hand holds the weapon, light (r1/b1) or heavy (r2/b2)
    # requests play `anim`, or `fallback` below `fp` FP; first matching entry per input wins, as in the source.
    # `arts`: the follow-up is a skill state (ERTE stance chain 100054/100055 -> ComboEnd/_2): ExecAttack gets
    # artsr1/artsr2 so SetSwordArtsPointInfo picks the native MP/NoMP selector, as SwordArtsOneShotComboEnd_onUpdate does
    chained = [(d, w['attackChain']) for d in D for w in b.cfg['weapons'] if w['source'] == d['source'] and w.get('attackChain')]
    if chained:
        def lua(s):
            if not re.fullmatch(r'\w+', s):
                raise SystemExit('attackChain 动作名只能是 behavior 事件名：' + s)
            return '"' + s + '"'
        body = ''
        for d, chain in chained:
            for c in chain:
                on = ' or '.join(f'env(GetSpEffectID, {int(s)}) == TRUE' for s in c['spEffects'])
                pick = lua(c['anim'])
                if c.get('fp') is not None:
                    pick = f'(env(GetFP) >= {int(c["fp"])} and {pick} or {lua(c.get("fallback", c["anim"]))})'
                arts = f'\n        a{c["input"][1]} = TRUE' if c.get('arts') else ''
                body += (f'\n    if {c["input"]} == nil and {X}HandRoute(HAND_RIGHT) == {d["slot"]} and ({on}) then'
                         f'\n        {c["input"]} = {pick}{arts}\n    end')
        if not body:
            raise SystemExit('attackChain 为空')
        unit('function', X + 'AttackChain', f'''function {X}AttackChain()
    if env(GetStamina) <= 0 then return nil, nil end
    local r1, r2, a1, a2 = nil, nil, nil, nil{body}
    return r1, r2, a1, a2
end''')
        alias = capture('ExecAttack')
        unit('function', 'ExecAttack', f'''function ExecAttack(r1, r2, l1, l2, b1, b2, is_guard, blend_type, artsr1, artsr2, ...)
    local c1, c2, a1, a2 = {X}AttackChain()
    if c1 ~= nil then r1 = c1; b1 = c1 end
    if c2 ~= nil then r2 = c2; b2 = c2 end
    if a1 == TRUE then artsr1 = TRUE end
    if a2 == TRUE then artsr2 = TRUE end
    return {alias}(r1, r2, l1, l2, b1, b2, is_guard, blend_type, artsr1, artsr2, ...)
end''')
    # Left-hand priority is separate from skill animation classification. Keep
    # the latter intact for already-tested two-handed/paired skill requests.
    no_left_priority = {w['source'] for w in b.cfg['weapons'] if w.get('leftHandSkillPriority') is False}
    if no_left_priority:
        scoped = [d for d in D if d['source'] in no_left_priority]
        condition = ' or '.join(f'(art_id == {d["artType"]} and {X}HandRoute(HAND_LEFT) == {d["slot"]})' for d in scoped)
        alias = capture('GetSwordArtInfo')
        unit('function', 'GetSwordArtInfo', f'''function GetSwordArtInfo()
    local art_id, art_hand = {alias}()
    if c_Style < HAND_LEFT_BOTH and art_hand == HAND_LEFT and ({condition}) then
        return NRColossalSemanticArt(env(GetSwordArtID, HAND_RIGHT)), HAND_RIGHT
    end
    return art_id, art_hand
end''')
    # Special-grip extra hooks:
    # 1) Kusarigama (sourceSpecialCategory 224): Rolling art whip vs axe variant via SwordArtsRollingCategory
    kusarigama = [d for d in D if d.get('sourceSpecialCategory') == 224]
    rolling_cat_lines = ''
    if kusarigama:
        kslot = kusarigama[0]['slot']
        rolling_cat_lines = f'''
    if {X}SkillOwner() == {kslot} then
        if c_Style == HAND_LEFT or c_Style == HAND_LEFT_BOTH or (c_Style == HAND_RIGHT and c_SwordArtsHand == HAND_LEFT) then
            SetVariable("SwordArtsRollingCategory", 1)
        else
            SetVariable("SwordArtsRollingCategory", 0)
        end
    end'''
    unit('function', X + 'RefreshRoutes', f'''function {X}RefreshRoutes(){tables}
    SetVariable("{vars_['right']}", {X}HandRoute(HAND_RIGHT))
    SetVariable("{vars_['left']}", {X}HandRoute(HAND_LEFT))
    local hand = HAND_RIGHT
    if c_Style == HAND_LEFT_BOTH then hand = HAND_LEFT end
    SetVariable("{vars_['both']}", {X}HandRoute(hand))
    SetVariable("{vars_['skill']}", {X}SkillOwner()){rolling_cat_lines}{speed_lines}
end''')
    # 2) Lamenting Visage (sourceSpecialCategory 289): apply native SpEffect 19860 while guarding
    lamenting = [d for d in D if d.get('sourceSpecialCategory') == 289]
    if lamenting:
        lslot = lamenting[0]['slot']
        alias = capture('Guard_Update')
        unit('function', 'Guard_Update', f'''function Guard_Update()
    local hand = HAND_LEFT
    if c_Style == HAND_RIGHT_BOTH then hand = HAND_RIGHT end
    if {X}HandRoute(hand) == {lslot} then
        act(AddSpEffect, 19860)
    end
    return {alias}()
end''')
    # 3) Kusarigama (sourceSpecialCategory 224): power stance exactly as ERR's ERRHook_IsEnableDualWielding — right
    # kusarigama pairs only with a left axe/hammer that is not another kusarigama, left kusarigama only under a right
    # whip; every other pairing is no power stance, so L1 is the left hand's own whip chain (a224 0350xx). The kusarigama
    # is an NR axe, so NR's own same-category rule would pair it with any axe (two kusarigama too) and play the axe's
    # paired 034xxx with the whip in hand: no chain animation, axe hit boxes.
    # 4) Kusarigama left-hand chain is 4 long (ERR ERRHook_GetAttackMaxNumber: HAND_LEFT 224 -> 4, HAND_LEFT_BOTH -> 5);
    # NR counts the axe's 5, and the 5th (35040) is the plain axe's left attack.
    if kusarigama:
        kslot = kusarigama[0]['slot']
        alias = capture('IsEnableDualWielding')
        unit('function', 'IsEnableDualWielding', f'''function IsEnableDualWielding()
    if c_Style ~= HAND_RIGHT_BOTH and c_Style ~= HAND_LEFT_BOTH then
        local r = {X}HandRoute(HAND_RIGHT)
        local l = {X}HandRoute(HAND_LEFT)
        if r == {kslot} then
            local lc = env(GetEquipWeaponCategory, HAND_LEFT)
            if l ~= {kslot} and (lc == WEAPON_CATEGORY_AX or lc == WEAPON_CATEGORY_HAMMER) then return HAND_RIGHT end
            return -1
        elseif l == {kslot} then
            if env(GetEquipWeaponCategory, HAND_RIGHT) == WEAPON_CATEGORY_WHIP then return HAND_RIGHT end
            return -1
        end
    end
    return {alias}()
end''')
        alias = capture('GetAttackMaxNumber')
        unit('function', 'GetAttackMaxNumber', f'''function GetAttackMaxNumber(hand)
    if hand == HAND_LEFT and c_Style ~= HAND_RIGHT_BOTH and c_Style ~= HAND_LEFT_BOTH and {X}HandRoute(HAND_LEFT) == {kslot} then
        return 4
    end
    return {alias}(hand)
end''')
    # batch weapons[].bothLeftSpecial: two-handed L1 is ER's AttackBothLeftSpecial. NR has no such states and answers
    # two-handed L1 with attacks only for a fixed spAtk list (627/249/635… inside GetAttackRequest), so the request is
    # answered here: ATTACK_REQUEST_BOTH_LEFT -> W_AttackBothLeft1-3 / Dash, routed to the source's 32100.. by batch
    # routeActionOverrides. Not by
    # actionReplace of 34000-34020: AttackDualRight1-3 play those numbers too, so power stance went chain x3 then axe.
    both_left = [d for d in D for w in b.cfg['weapons'] if w['source'] == d['source'] and w.get('bothLeftSpecial')]
    if both_left:
        if chained:
            raise SystemExit('bothLeftSpecial 和 attackChain 都包 ExecAttack，同一批只能用一个')
        held = ' or '.join(f'{X}HandRoute(HAND_RIGHT) == {d["slot"]}' for d in both_left)
        alias = capture('GetAttackRequest')
        unit('function', 'GetAttackRequest', f'''function GetAttackRequest(is_guard, blend_type)
    if c_Style == HAND_RIGHT_BOTH and ({held}) and env(ActionRequest, ACTION_ARM_L1) == TRUE
        and env(GetSpEffectID, 140) == FALSE and env(GetSpEffectID, 145) == FALSE then
        if env(GetStamina) <= 0 then
            return ATTACK_REQUEST_INVALID
        end
        return ATTACK_REQUEST_BOTH_LEFT
    end
    return {alias}(is_guard, blend_type)
end''')
        # The chain itself as ERR's AttackBothLeftSpecial1-4 (GetBothLeftSpecialAttackMaxNumber 224 = 4, ExecAttack
        # BOTH_LEFT): only a both-left state continues it (1->2->3->4->1); from anything else L1 starts at 1, after a run
        # it is the two-handed dash attack, after a roll the two-handed roll attack, after a backstep the two-handed
        # backstep attack; R1 out of the chain is the first two-handed light. NR's states pass other names (1->2->3->2,
        # R1 states hand over BothLeft2/3, run/roll go to BothLeftDash/BothLeftStep), so ExecEventAllBody renames them.
        # NR has three both-left states plus Dash; Dash is free once a run gives the dash attack, so it carries the 4th
        # (batch routeActionOverrides AttackBothLeftDash_CMSG -> 32130). The stage is set only while a both-left state's
        # own update runs; r1 is the ExecAttack call that raised the request.
        # an unset c0000.hks global reads as the truthy `dummy`: start at 0 / false, never nil
        unit('global', X + 'BothLeftStage', f'{X}BothLeftStage = 0')
        unit('global', X + 'AttackR1', f'{X}AttackR1 = false')
        for stage, state in enumerate(('AttackBothLeft1', 'AttackBothLeft2', 'AttackBothLeft3', 'AttackBothLeftDash'), 1):
            st_alias = capture(state + '_onUpdate')
            unit('function', state + '_onUpdate', f'''function {state}_onUpdate()
    {X}BothLeftStage = {stage}
    local result = {st_alias}()
    {X}BothLeftStage = 0
    return result
end''')
        ea_alias = capture('ExecAttack')
        unit('function', 'ExecAttack', f'''function ExecAttack(r1, ...)
    {X}AttackR1 = r1
    return {ea_alias}(r1, ...)
end''')
        unit('function', X + 'BothLeftEvent', f'''function {X}BothLeftEvent(event)
    if c_Style ~= HAND_RIGHT_BOTH or not ({held}) then return event end
    local stage = {X}BothLeftStage
    if event ~= "W_AttackBothLeft1" and event ~= "W_AttackBothLeft2" and event ~= "W_AttackBothLeft3"
        and event ~= "W_AttackBothLeftDash" and event ~= "W_AttackBothLeftStep" then
        if stage > 0 and (event == "W_AttackBothLight2" or event == "W_AttackBothLight3" or event == "W_AttackBothLight4"
            or event == "W_AttackBothLight5" or event == "W_AttackBothLight6") then
            return "W_AttackBothLight1"
        end
        return event
    end
    if stage == 1 then return "W_AttackBothLeft2" end
    if stage == 2 then return "W_AttackBothLeft3" end
    if stage == 3 then return "W_AttackBothLeftDash" end
    if stage == 4 then return "W_AttackBothLeft1" end
    local r1 = {X}AttackR1
    if r1 == "W_AttackRightLightDash" then return "W_AttackBothDash" end
    if r1 == "W_AttackRightLightStep" then return "W_AttackBothLightStep" end
    if r1 == "W_AttackRightBackstep" then return "W_AttackBothBackstep" end
    return "W_AttackBothLeft1"
end''')
    gc_arts = b.cfg.get('guardCounterArts', [])
    if gc_arts:
        gc_body = ''
        # In-art window: the art is a one-shot, the L2 tap
        # is long released when the hit lands. While the art's own guard/parry window runs (SpEffect 175/176; NR's a000
        # guard reactions carry only 173/174) {X}GuardCounterArm keeps a 0.3 s grace; a block (TO_GUARDON) or parry inside
        # it releases the counter with no button. The ERR path (block with L1, then L2) stays as it was. Arm runs every
        # frame from the FourHeroesTrackerShieldNightParry wrapper (Update), not from a state updater: a one-handed left
        # shield art (IsShieldArts) plays in SwordArtsOneShotShieldLeft, two-handed in the Both states, so the previous arm
        # inside SwordArtsOneShot_onUpdate never ran.
        unit('global', X + 'GuardCounterGrace', f'{X}GuardCounterGrace = 0')
        arm = ''.join(f'\n    if c_SwordArtsID == {dm["artType"]} and (c_SwordArtsHand == HAND_LEFT or c_Style == HAND_RIGHT_BOTH)\n'
                      f'        and (env(GetSpEffectID, 175) == TRUE or env(GetSpEffectID, 176) == TRUE) then\n'
                      f'        {X}GuardCounterGrace = 0.3\n'
                      f'    end'
                      for dm in (next((x for x in D if x['source'] == g['source']), None) for g in gc_arts) if dm)
        unit('function', X + 'GuardCounterArm', f'function {X}GuardCounterArm(){arm}\nend')
        # "blocked": ERR adds 173 in HKS the moment a hit is guarded (BlockLevel). NR has no such add: its guard
        # reactions (a000_019xxx) carry 174 then 173 from TAE, 0.07-0.8 s in, so ERR's 173-only test fired late or
        # never. TO_GUARDON is what only the GuardDamage* states pass in.
        for g in gc_arts:
            dm = next((x for x in D if x['source'] == g['source']), None)
            if not dm:
                continue
            be, le = g['bothEvent'], g['leftEvent']
            gc_body += (f'\n    if c_SwordArtsID == {dm["artType"]} and ((c_SwordArtsHand == HAND_LEFT or c_Style == HAND_RIGHT_BOTH) '
                        f'and (((guardcondition == TO_GUARDON or env(GetSpEffectID, 173) == TRUE or env(GetSpEffectID, 174) == TRUE) '
                        f'and env(ActionDuration, ACTION_ARM_L2) > 0) or (guardcondition == TO_GUARDON and {X}GuardCounterGrace > 0))) then\n'
                        f'        {X}GuardCounterGrace = 0\n'
                        f'        if c_Style == HAND_RIGHT_BOTH or c_Style == HAND_LEFT_BOTH then\n'
                        f'            SetSwordArtsPointInfo(ACTION_ARM_L2, TRUE, "{be}")\n'
                        f'            ExecEventAllBody("{be}")\n'
                        f'            return TRUE\n'
                        f'        else\n'
                        f'            SetSwordArtsPointInfo(ACTION_ARM_L2, TRUE, "{le}")\n'
                        f'            ExecEventAllBody("{le}")\n'
                        f'            return TRUE\n'
                        f'        end\n'
                        f'    end')
        # guardCounterArts[].parry ( 黑夜盾): a parry made in the art's own parry window (batch extraEvents copy NR's
        # a692 parry events) also releases the counter while L2 is held. Parry success never reaches HKS natively: the GF
        # `parry` module adds token 76140032 and its one reader, FourHeroesTrackerShieldNightParry (in Update), clears
        # it, so the check runs in front of that reader and takes the token only for this art.
        pr_body = ''
        for g in gc_arts:
            dm = next((x for x in D if x['source'] == g['source']), None)
            if not dm or not g.get('parry'):
                continue
            be, le = g['bothEvent'], g['leftEvent']
            pr_body += (f'\n    if c_SwordArtsID == {dm["artType"]} and (c_SwordArtsHand == HAND_LEFT or c_Style == HAND_RIGHT_BOTH)\n'
                        f'        and env(GetSpEffectID, 76140032) == TRUE and {X}GuardCounterGrace > 0 then\n'
                        f'        {X}GuardCounterGrace = 0\n'
                        f'        act(ClearSpEffect, 76140032)\n'
                        f'        if c_Style == HAND_RIGHT_BOTH or c_Style == HAND_LEFT_BOTH then\n'
                        f'            SetSwordArtsPointInfo(ACTION_ARM_L2, TRUE, "{be}")\n'
                        f'            ExecEventAllBody("{be}")\n'
                        f'        else\n'
                        f'            SetSwordArtsPointInfo(ACTION_ARM_L2, TRUE, "{le}")\n'
                        f'            ExecEventAllBody("{le}")\n'
                        f'        end\n'
                        f'        return\n'
                        f'    end')
        # FourHeroesTrackerShieldNightParry runs once per frame from Update: it ages and re-arms the in-art grace.
        alias = capture('FourHeroesTrackerShieldNightParry')
        unit('function', 'FourHeroesTrackerShieldNightParry', f'''function FourHeroesTrackerShieldNightParry()
    if {X}GuardCounterGrace > 0 then
        local dt = GetDeltaTime()
        if dt ~= dt or dt < 0 or dt > 1 then dt = 0 end
        {X}GuardCounterGrace = {X}GuardCounterGrace - dt
    end
    {X}GuardCounterArm(){pr_body}
    return {alias}()
end''')
        if gc_body:
            alias = capture('DamageCommonFunction')
            unit('function', 'DamageCommonFunction', f'''function DamageCommonFunction(guardcondition, estep, fall_type){gc_body}
    return {alias}(guardcondition, estep, fall_type)
end''')
    for name in WRAPPED:
        alias = capture(name)
        if name == 'ExecEventAllBody' and both_left:  # ExecAttack's BOTH_LEFT / BOTH_LIGHT branches fire through it
            unit('function', name, f'function {name}(event, ...)\n    {X}RefreshRoutes()\n    return {alias}({X}BothLeftEvent(event), ...)\nend')
            continue
        body = (f'local result = {alias}(...)\n    {X}RefreshRoutes()\n    return result' if name == 'NRCurvedRouteUpdate'
                else f'{X}RefreshRoutes()\n    return {alias}(...)')
        unit('function', name, f'function {name}(...)\n    {body}\nend')
    alias = capture('IsHalfBlendArts')
    if half_blend_ids:
        hb_cond = ' or '.join(f'arts_id == {i}' for i in sorted(half_blend_ids))
        unit('function', 'IsHalfBlendArts', f'''function IsHalfBlendArts(arts_id)
    if {X}SkillOwner() > 0 then
        if {hb_cond} then return TRUE end
        return FALSE
    end
    return {alias}(arts_id)
end''')
        # Wrap NR's half-blend OneShot/ShieldLeft updaters so DoesAnimExist checks the private weapon group instead of c_SwordArtsID+600
        own = {d['artType'] for d in D if not d.get('nrArt')}
        for fn_name, helper_suffix in [('SwordArtsHalfOneShot_Upper_onUpdate', 'HalfOneShotSource'),
                                       ('SwordArtsHalfOneShotShieldLeft_Upper_onUpdate', 'HalfOneShotShieldLeftSource')]:
            ds = [x for x in decl if x['name'] == fn_name]
            if not ds:
                raise SystemExit('基底 HKS 没有函数 ' + fn_name)
            src_fn = base[ds[-1]['start']:ds[-1]['end']]
            src_fn = src_fn.replace(f'function {fn_name}()', f'function {X}{helper_suffix}()', 1)
            src_fn = src_fn.replace('local arts_category = c_SwordArtsID + 600',
                                    f'local arts_category = env(GetEquipWeaponSpecialCategoryNumber, c_SwordArtsHand)', 1)
            src_fn = re.sub(r'\bc_SwordArtsID\s*(==|~=)\s*(\d+)\b',
                            lambda m: m[0] if int(m[2]) in own else ('false' if m[1] == '==' else 'true'), src_fn)
            unit('function', X + helper_suffix, src_fn)
            fn_alias = capture(fn_name)
            unit('function', fn_name, f'''function {fn_name}()
    {X}RefreshRoutes()
    if {X}SkillOwner() > 0 then return {X}{helper_suffix}() end
    return {fn_alias}()
end''')
        # Update FP availability during right/both-hand sustained half-blend loop (Nanaya's Torch)
        loop_alias = capture('SwordArtsHalfLoopLoop_Upper_onUpdate')
        unit('function', 'SwordArtsHalfLoopLoop_Upper_onUpdate', f'''function SwordArtsHalfLoopLoop_Upper_onUpdate()
    if {X}SkillOwner() > 0 then
        SetSwordArtsPointInfo(ACTION_ARM_L2, TRUE)
    end
    return {loop_alias}()
end''')
    else:
        unit('function', 'IsHalfBlendArts', f'function IsHalfBlendArts(arts_id)\n    if {X}SkillOwner() > 0 then return FALSE end\n    return {alias}(arts_id)\nend')
    cats = [d['group'] for d in D for w in b.cfg['weapons'] if w['source'] == d['source'] and w.get('catalyst')]
    if cats:
        if any(not c for c in cats):
            raise SystemExit('catalyst 武器要有自己的 spAtkcategory（私有组）')
        # Melee catalysts: R1/R2 are the weapon's own light and heavy attacks; holding guard (L1 is
        # guard: a shield on the left or two-handed, never dual wielding) + R1 casts, as ERR's IsUsingWeaponCatalyst
        # with IsHoldingGuard. NR's own route stays: ExecMagic reads the R2 cast request (second slot = the carrier's
        # rolled spell), so for that one call it sees R2 instead of R1, and IsWeaponCatalyst is TRUE only inside it
        # (outside it these weapons are melee weapons everywhere, R2 included).
        cond = ' or '.join(f'sp_kind == {c}' for c in sorted(set(cats)))
        unit('global', X + 'Casting', f'{X}Casting = false')  # unset globals read as `dummy`: never nil
        unit('function', X + 'IsCatalystKind', f'function {X}IsCatalystKind(sp_kind)\n    if {cond} then return TRUE end\n    return FALSE\nend')
        unit('function', X + 'GuardCast', f'''function {X}GuardCast()
    if env(ActionRequest, ACTION_ARM_R1) ~= TRUE or env(ActionDuration, ACTION_ARM_L1) <= 0 then return FALSE end
    if env(IsOnMount) == TRUE or IsEnableGuard() == FALSE or EldenNRSameTypeDualControl() == TRUE then return FALSE end
    local hand = HAND_RIGHT
    if c_Style == HAND_LEFT_BOTH then hand = HAND_LEFT end
    return {X}IsCatalystKind(env(GetEquipWeaponSpecialCategoryNumber, hand))
end''')
        alias = capture('GetAttackRequest')
        unit('function', 'GetAttackRequest', f'''function GetAttackRequest(...)
    if {X}GuardCast() == TRUE then return ATTACK_REQUEST_INVALID end
    return {alias}(...)
end''')
        # never name a shim parameter `arg`: Lua 5.1 vararg functions declare an implicit local `arg`
        # after the parameters, which shadows it (nil once the body uses ...).
        alias = capture('ExecMagic')
        unit('function', 'ExecMagic', f'''function ExecMagic(...)
    if {X}GuardCast() == FALSE then return {alias}(...) end
    local raw = env
    env = function(key, id, ...)
        if key == ActionRequest then
            if id == ACTION_ARM_MAGIC_R_HEAVY then return TRUE end
            if id == ACTION_ARM_MAGIC_R or id == ACTION_ARM_MAGIC_L or id == ACTION_ARM_MAGIC_L_HEAVY then return FALSE end
        end
        return raw(key, id, ...)
    end
    {X}Casting = TRUE
    local ok, result = pcall({alias}, ...)
    env = raw
    {X}Casting = FALSE
    if not ok then error(result, 0) end
    return result
end''')
        alias = capture('IsWeaponCatalyst')
        unit('function', 'IsWeaponCatalyst', f'''function IsWeaponCatalyst(sp_kind)
    if {X}IsCatalystKind(sp_kind) == TRUE then
        if {X}Casting == TRUE and env(GetSpEffectID, 8995000) ~= TRUE then return TRUE end
        return FALSE
    end
    return {alias}(sp_kind)
end''')
        # holding: NR's right-hand magic states
        # keep a second-slot spell going while R2 is held (loop, charge and hold windows 100610/100611). R2 never
        # casts on these weapons, so a second-slot cast with one in the casting hand is a guard cast: R2 reads R1.
        unit('function', X + 'HeldCast', f'''function {X}HeldCast()
    if GetVariable("IndexMagicSlot") ~= MAGIC_SLOT_SECOND then return FALSE end
    local hand = HAND_RIGHT
    if c_Style == HAND_LEFT_BOTH then hand = HAND_LEFT end
    return {X}IsCatalystKind(env(GetEquipWeaponSpecialCategoryNumber, hand))
end''')
        for state in ('MagicLoopRight_Upper_onUpdate', 'MagicFireRight_Upper_onUpdate',
                      'MagicFireRight2_Upper_onUpdate', 'MagicFireRight3_Upper_onUpdate'):
            alias = capture(state)
            unit('function', state, f'''function {state}(...)
    if {X}HeldCast() == FALSE then return {alias}(...) end
    local raw = env
    env = function(key, id, ...)
        if key == ActionDuration and id == ACTION_ARM_R2 then return raw(ActionDuration, ACTION_ARM_R1) end
        return raw(key, id, ...)
    end
    local ok, result = pcall({alias}, ...)
    env = raw
    if not ok then error(result, 0) end
    return result
end''')
    source = (readable() / 'source-readable.hks').read_text('utf-8')
    _, sdecl = sf.parse(source)
    d = next(x for x in sdecl if x['parentFunctionId'] is None and x['name'] == 'SwordArtsOneShot_onUpdate')
    one = source[d['start']:d['end']].replace('function SwordArtsOneShot_onUpdate()', f'function {X}OneShotSource()', 1)
    one = '\n'.join(line for line in one.splitlines() if 'ERRHook_Arts(' not in line)
    # ERR writes `local m = c_SwordArtsID + 600` / `env(DoesAnimExist, m, w)`; a vanilla-HKS source mod (Friede scythe
    # ividyon's decompile) `local arts_category = ...` / `env(DoesAnimExist, arts_category, loop_animID)`
    cat = re.findall(r'local (\w+) = c_SwordArtsID \+ 600', one)
    if len(cat) != 1:
        raise SystemExit('源 SwordArtsOneShot_onUpdate 结构变了：找不到唯一的 local <名> = c_SwordArtsID + 600')
    # own local name: the decompiled source reuses `m` for the stay category in another block, and PortKit's
    # category reader taints names per function, so a shared `m` turned base comparisons into "new special
    # categories" (hks-param-binding, melee-b )
    head, tail = one.split(f'local {cat[0]} = c_SwordArtsID + 600', 1)
    loop = re.findall(r'env\(DoesAnimExist, ' + cat[0] + r', \w+\)', tail)
    if len(loop) != 1:
        raise SystemExit(f'源 SwordArtsOneShot_onUpdate 结构变了：loop 判断不是唯一的 env(DoesAnimExist, {cat[0]}, …)')
    one = (head + f'local {X}Category = env(GetEquipWeaponSpecialCategoryNumber, c_SwordArtsHand)'
           + tail.replace(loop[0], loop[0].replace(f', {cat[0]}, ', f', {X}Category, ')))
    # ERR's body compares c_SwordArtsID (and locals copied from it, e.g. `local w = c_SwordArtsID`) with ERR type numbers.
    # Rewrite any moved sourceArtType of this batch to its remapped artType (e.g. Blinkbolt 315 -> 120).
    remap_types = {d['sourceArtType']: d['artType'] for d in D if not d.get('nrArt') and d['artType'] != d.get('sourceArtType', d['artType'])}
    if remap_types:
        one = re.sub(r'(\b(?:c_SwordArtsID|w)\s*(?:==|~=)\s*)(\d+)\b',
                     lambda m: m[1] + str(remap_types[int(m[2])]) if int(m[2]) in remap_types else m[0], one)
    moved = {d['sourceArtType'] for d in D if d['artType'] != d.get('sourceArtType', d['artType'])}
    hit = moved & {int(x) for x in re.findall(r'[=~]=\s*(\d+)\b', one)}
    if hit:
        raise SystemExit(f'ERR SwordArtsOneShot_onUpdate 按 type {sorted(hit)} 分支，换号后这些分支要改成新号')
    # The copy runs only while c_SwordArtsID is one of this batch's art types (SkillOwner > 0), so its direct
    # comparisons with any other type are constant. A vanilla-HKS source keeps ER's 283/300/370 branches, which
    # hks-param-binding rejects as unreachable new branches (Friede scythe ); fold them to the constant.
    own = {d['artType'] for d in D if not d.get('nrArt')}
    one = re.sub(r'\bc_SwordArtsID\s*(==|~=)\s*(\d+)\b',
                 lambda m: m[0] if int(m[2]) in own else ('false' if m[1] == '==' else 'true'), one)
    # batch weapons[].artChain {window}: held L2 repeats the art. There is no SwordArtsOneShot self-transition, so the dash alternates between
    # SwordArtsOneShot (40000) and SwordArtsOneShotComboEnd_2 (40020, actionCopies of 40000; 永罚大剑 323 already goes
    # ComboEnd_2 -> OneShot natively). `window` is a native marker the clips carry after the hit (extraEvents), and
    # 102050 at the start of each dash cancels the lock-on facing so the stick steers it. R2 keeps NR's 100050 combo.
    chains = [(d, w['artChain']) for d in D for w in b.cfg['weapons'] if w['source'] == d['source'] and w.get('artChain')]
    if chains:
        cases = '\n'.join(f'''    {'if' if i == 0 else 'elseif'} c_SwordArtsID == {d['artType']} then
        window = {c['window']}''' for i, (d, c) in enumerate(chains))
        unit('function', X + 'ArtChain', f'''function {X}ArtChain(next_event)
    local window = 0
{cases}
    else
        return FALSE
    end
    if env(GetSpEffectID, 102050) == TRUE then
        act(LockonFixedAngleCancel)
    end
    if env(GetSpEffectID, window) == FALSE or env(ActionDuration, ACTION_ARM_L2) <= 0 then
        return FALSE
    end
    if env(ActionRequest, ACTION_ARM_R2) == TRUE or env(GetStamina) <= 0 then
        return FALSE
    end
    if env(HasEnoughArtsPoints, ACTION_ARM_L2, c_SwordArtsHand) == FALSE then
        return FALSE
    end
    SetSwordArtsPointInfo(ACTION_ARM_L2, TRUE)
    ExecEventAllBody(next_event)
    return TRUE
end''')
        hook = re.findall(r'\n([ \t]*)if ArtsCommonFunction\(', one)
        if len(hook) != 1:
            raise SystemExit('源 SwordArtsOneShot_onUpdate 结构变了：ArtsCommonFunction 调用不是唯一的')
        one = re.sub(r'\n([ \t]*)if ArtsCommonFunction\(',
                     lambda m: f'\n{m[1]}if {X}ArtChain("W_SwordArtsOneShotComboEnd_2") == TRUE then\n{m[1]}    return\n'
                               f'{m[1]}end\n{m[1]}if ArtsCommonFunction(', one, count=1)
        combo2 = capture('SwordArtsOneShotComboEnd_2_onUpdate')
        unit('function', 'SwordArtsOneShotComboEnd_2_onUpdate', f'''function SwordArtsOneShotComboEnd_2_onUpdate()
    if {X}SkillOwner() > 0 and {X}ArtChain("W_SwordArtsOneShot") == TRUE then
        return
    end
    return {combo2}()
end''')
    unit('function', X + 'OneShotSource', one)
    alias = capture('SwordArtsOneShot_onUpdate')
    unit('function', 'SwordArtsOneShot_onUpdate', f'function SwordArtsOneShot_onUpdate()\n    {X}RefreshRoutes()\n    if {X}SkillOwner() > 0 then return {X}OneShotSource() end\n    return {alias}()\nend')
    anchor = decl[-1]
    save(R / 'hks-spec.json', dict(privatePrefix=X, anchorFunction=dict(name=anchor['name'], occurrence=sum(x['name'] == anchor['name'] for x in decl) - 1,
                                                                    source=base[anchor['start']:anchor['end']]),
                                   requiredFunctions=required, requiredFunctionBinding="LAST_TOP_LEVEL", appendAfterExistingTail=True, units=units))
    save(R / 'variables.json', dict(routes=vars_, speed=speed))
