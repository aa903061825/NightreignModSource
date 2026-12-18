"""plan: per weapon the source groups, every source action that has a physical clip, the Behavior judges its TAE
events reach (re-homed to the weapon's private variation), and the SpEffect / toughness / FXR / sound IDs the
events reference; then the complete closure over weapons + judges + event SpEffects.
Writes design.json, behaviors.json, extra-refs.json, closure-complete.json.
"""
from __future__ import annotations

import collections
import re
import struct

from core import ERR, FX_EVENTS, load, save
from reserve import target_id


def weapon_hit_ladders(b):
    """Reserve the arithmetic offsets used by the NR donor's reinforcement rows.

    ERR-only weapon hit effects cannot be packed as unrelated consecutive rows:
    the engine adds ReinforceParamWeapon.spEffectId1/2/3 to their base IDs.
    Returns (ailment_ladders, constant_ladders): ailment roots fetch each
    needed source step verbatim; non-ailment private hit effects reserve the
    same offset span and clone their base row onto each reinforcement step.
    """
    import portkit as pk
    from core import ER
    from reserve import donor_offsets
    sw = b.table('err', 'EquipParamWeapon', ','.join(str(x['source']) for x in b.weapons))
    nw = b.table('nr', 'EquipParamWeapon')
    reinforce = b.table('nr', 'ReinforceParamWeapon')
    ids = {sw[x['source']]['cells'].get(f'spEffectBehaviorId{j}', -1)
           for x in b.weapons for j in range(3)} - {-1, 0}
    src = pk.Regulation('er', ERR / 'regulation.bin')
    nr = pk.Regulation('nr', b.effective('regulation.bin'))
    erv = pk.Regulation('er', ER / 'regulation.bin')
    src.fetch({'SpEffectParam': ids})
    nr.fetch({'SpEffectParam': ids})
    erv.fetch({'SpEffectParam': ids})
    result, constant = {}, {}
    from params import AILMENT_MAP
    amap = {int(k) for k in b.cfg.get('ailmentMap', {})} | {s for s, _ in AILMENT_MAP}
    dropped = {int(k) for k in b.cfg.get('dropSpEffects', {})}
    priv_sp = set(b.cfg.get('privateSpEffects', []))
    families = None
    for x in b.weapons:
        offsets, carriers = donor_offsets(b, x['donor'], x.get('rarity'))
        donor_rows = [nw.get(x['donor'] + off, nw[x['donor']]) for off in offsets + carriers]
        types = {r['cells']['reinforceTypeId'] for r in donor_rows}
        for j in range(3):
            sid = sw[x['source']]['cells'].get(f'spEffectBehaviorId{j}', -1)
            row = src.get('SpEffectParam', sid)
            if not row or sid in dropped:
                continue
            steps = {0} | {int(r['cells'].get(f'spEffectId{j + 1}', 0)) for rid, r in reinforce.items()
                           if any(t <= rid < t + 100 for t in types)}
            if min(steps) < 0:
                raise ValueError(f'Negative hit-slot reinforcement offset: {sid}: {steps}')
            if sid in amap:
                continue
            if not any(row['cells'].get(f, 0) > 0 for f in pk.RULES['ailmentFields']):
                # Non-ailment private hit effect (e.g. burn DoT, on-hit HP/FP restore): the engine still adds
                # ReinforceParamWeapon.spEffectId{j+1}, so reserve the span and clone the row onto each step.
                if nr.get('SpEffectParam', sid) and erv.get('SpEffectParam', sid) and sid not in priv_sp:
                    continue
                if max(steps) > 0:
                    constant.setdefault(sid, set()).update(steps)
                continue
            if nr.get('SpEffectParam', sid) and sid not in priv_sp:
                # NR keeps many ER ailment rows under the same number with ER amounts (ERTE Friede scythe 6400
                # bleed 45, 107550 frost 66 / 30 damage), but its own weapons hit through other ladders (105000 bleed
                # 30, 107510 frost 45 / 50 damage). Same-ID is NR-scaled only when an NR weapon starts a ladder there.
                if families is None:
                    from ailment_gates import native_families
                    families = native_families(pk)
                kinds = [f for f in pk.RULES['ailmentFields'] if row['cells'].get(f, 0) > 0]
                starts = {s for k in kinds for s, *_ in families.get(k, [])}
                if sid not in starts:
                    hint = '；'.join(f"{k}: " + '、'.join(f"{s}（{'/'.join(str(v) for v in vals if v is not None)}，{n} 把）"
                                                         for s, vals, n in families.get(k, [])[:3]) for k in kinds)
                    raise SystemExit(f"{x['name']} 命中槽 spEffectBehaviorId{j}={sid}（{'/'.join(f'{k} {row['cells'][k]}' for k in kinds)}）"
                                     f"在 NR 只是同号 ER 数值行，NR 武器不用它；batch.json 写 ailmentMap {{\"{sid}\": NR 阶梯起点}}。候选 {hint}")
                continue
            result.setdefault(sid, set()).update(steps)
    wanted = {sid + off for sid, steps in result.items() for off in range(max(steps) + 1)}
    src.fetch({'SpEffectParam': wanted})
    for sid, steps in result.items():
        missing = [sid + off for off in steps if not src.get('SpEffectParam', sid + off)]
        if missing:
            raise SystemExit(f'Weapon ailment source ladder is missing required reinforcement rows: {missing}')
    return {sid: sorted(steps) for sid, steps in result.items()}, {sid: sorted(steps) for sid, steps in constant.items()}


def reservations(b):
    r = load(b.work / 'reserve-report.json')
    if r['status'] != 'PASS':
        raise SystemExit('reserve-report 不是 PASS')
    return {x['requestId']: x['reservation'] for x in r['results']}


ART_TABLES = ('SwordArtsCategory', 'SwordArtPutOppositeWeapon')
# Judges only common animations name: backstab/riposte 5xx, guard 460 (guard hit) / 470 (guard hold) / 480.
COMMON_JUDGES = (*range(500, 600), 460, 470, 480)


def art_semantics(text):
    """What a HKS says about each art type number: table entries ({table: {type: lua}}), Is*Arts list membership
    ({function: {types}}), the numbers compared with an arts variable, and table keys outside the separate magic namespace."""
    tables = {}
    for name in ART_TABLES:
        m = re.search(r'^' + name + r'\s*=\s*\{', text, re.M)
        if m is None:
            tables[name] = {}  # Some source mods use Is*Arts/aow_list instead of global tables.
            continue
        i, depth = m.end(), 1
        while depth:
            depth += (text[i] == '{') - (text[i] == '}')
            i += 1
        tables[name] = {int(k): re.sub(r'\s+', ' ', v).strip().rstrip(',') for k, v in
                        re.findall(r'\[(\d+)\]\s*=\s*\{([^{}]*)\}', text[m.end():i - 1])}
    lists = {}
    for m in re.finditer(r'^function (Is\w*Arts)\(\w+\)\n(.*?)^end', text, re.M | re.S):
        lists[m[1]] = {int(x) for x in re.findall(r'\b(\d+)\b', m[2])}  # last definition wins, as in Lua
    compared = {int(x) for x in re.findall(r'\w*[Aa]rts?_?[Ii][Dd]\w*\s*[=~]=\s*(\d+)\b', text)}
    # Spell cleanup keys are MagicParam spell types, not swordArtsType owners.
    # Keep the conservative scan of every other keyed table, but do not let
    # MagicPutOppositeWeapon consume the separate skill namespace (melee-c).
    key_text = text
    for m in reversed(list(re.finditer(r'^MagicPutOppositeWeapon\s*=\s*\{', text, re.M))):
        i, depth = m.end(), 1
        while depth and i < len(text):
            depth += (text[i] == '{') - (text[i] == '}')
            i += 1
        if depth:
            raise ValueError('Unterminated MagicPutOppositeWeapon table')
        key_text = key_text[:m.start()] + key_text[i:]
    return tables, lists, compared, {int(x) for x in re.findall(r'\[(\d+)\]\s*=', key_text)}


def art_types(b, arts, source_arts, reader, nr_reader):
    """swordArtsType per source art. NR keys skill states on the type number (c_SwordArtsID) and plays every skill
    node from motion group 600+type, so the source type stays only where NR means the same skill by it: NR's own row
    of the art, or no NR art on the type, the base HKS treating it as ERR's does, and NR's group 600+type (if any)
    holding the source group's animations. Otherwise the art takes a number no NR art, motion group or HKS reference
    uses, and runtime.py installs ERR's table entries for it.
    melee-b ERR 4000 Sword Lance is type 260; NR 1200 is 260 too and the base HKS runs 260 as a draw stance.
    melee-a the first renumbering gave 花蕾刀 43, a stance art in the base HKS; 灵魂剑刃戟 kept 366, but NR's a966
    is ER's own 366 skill, so every node the port does not route played that skill."""
    from hks_source import readable
    nr = b.table('nr', 'SwordArtsParam')
    nr_types = collections.defaultdict(set)
    for i, r in nr.items():
        nr_types[r['cells'].get('swordArtsType')].add(i)
    nt, nl, ncmp, nkeys = art_semantics(b.effective('action/script/c0000.hks').read_text('utf-8-sig'))
    et, el, ecmp, _ = art_semantics((readable() / 'source-readable.hks').read_text('utf-8'))
    groups = {int(m[1]) for x in load(b.work / 'source/base-main-members.json')['Members'] if (m := re.match(r'a(\d+)\.tae$', x['Name']))}
    source_types = {r['cells'].get('swordArtsTypeNew') for r in arts.values()}
    er_types = {r['cells'].get('swordArtsTypeNew') for r in b.table('er', 'SwordArtsParam').values()}
    taken = set(nr_types) | ncmp | nkeys | {x for s in nl.values() for x in s}
    # A superseding batch reuses the category IDs of its predecessor.
    replaced = set(b.cfg.get('supersedes', []))
    for other in b.work.parent.glob('*/design.json'):  # other weaponport batches not yet in the base
        if other.parent != b.work and other.parent.name not in replaced and (other.parent / 'batch.json').exists():
            taken |= {d.get('artType') for d in load(other) if isinstance(d, dict)}

    def same(t):
        if any(nt[k].get(t) != et[k].get(t) for k in ART_TABLES):
            return False
        if any((t in nl[f]) != (t in el.get(f, ())) for f in nl):
            return False
        if (t in ncmp) != (t in ecmp):
            return False
        return 600 + t not in groups or set(nr_reader.tae(600 + t) or {}) == set(reader.tae(600 + t) or {})

    skill_tae_cache = {}
    def has_skill_tae(t):
        if t not in skill_tae_cache:
            g = 600 + t
            skill_tae_cache[t] = g in groups and any(40000 <= int(aid) < 50000 for aid in (nr_reader.tae(g) or {}))
        return skill_tae_cache[t]

    out = {}
    for a in dict.fromkeys(source_arts):
        t = arts[a]['cells']['swordArtsTypeNew']
        if a in nr_types[t] or (not nr_types[t] and same(t)):
            out[a] = t
            continue
        # 600+type is the skill motion category (below 1000); numbers no ER/ERR art uses first, so a later port of
        # that art keeps its own number. When absent a6xx-a9xx groups run out, fall back
        # to unused types whose NR a600+n group holds no 40xxx skill animations at all (non-skill 30xxx/500xxx groups),
        # since all ported skill nodes route via SkillOwner and unrouted 40xxx lookups cannot hit non-40xxx entries.
        free = [n for n in range(1, 400) if n not in taken and 600 + n not in groups]
        if not free:
            free = [n for n in range(1, 400) if n not in taken and not has_skill_tae(n)]
        if not free:
            raise SystemExit('没有空闲的 swordArtsType：1–399 里 NR 战技、40xxx 动作组或基底 HKS 都用过了')
        out[a] = min(free, key=lambda n: (n in source_types, n in er_types, n))
        taken.add(out[a])
        print('ART_TYPE_REMAP', a, t, '->', out[a], flush=True)
    return out, {t: dict(tables={k: et[k][t] for k in ART_TABLES if t in et[k]},
                         lists=sorted(f for f in nl if t in el.get(f, ()))) for t in {arts[a]['cells']['swordArtsTypeNew'] for a in source_arts}}


def plan(b):
    import portkit as pk
    import port_gates as pg
    res = reservations(b)
    weps = b.table('err', 'EquipParamWeapon', ','.join(str(w['source']) for w in b.weapons))
    arts = b.table('err', 'SwordArtsParam')
    beh = b.table('err', 'BehaviorParam_PC')
    # Only the automatic common-judge sweep (crits, guard) may omit a pre-existing dead source
    # slot; explicit TAE consumers still fail rather than being discarded.
    critical_source = pk.Regulation('er', ERR / 'regulation.bin')
    critical_targets = collections.defaultdict(set)
    for row in beh.values():
        c = row['cells']
        table = {0: 'AtkParam_Pc', 1: 'Bullet', 2: 'SpEffectParam'}.get(c.get('refType'))
        if table and c.get('behaviorJudgeId', -1) in COMMON_JUDGES and c.get('refId', -1) >= 0:
            critical_targets[table].add(c['refId'])
    critical_source.fetch(critical_targets)
    events = load(b.work / 'events.json')
    absent = {(x['group'], x['action']) for x in load(b.work / 'actions/absent.json')}
    reader = pg.AnimationReader(pk, [ERR], b.work / 'source/reader', 'er')
    pool = int(b.cfg['pool'])
    design, selected, unresolved = [], {}, []
    effectids, toughids, fx, sounds = set(), set(), set(), set()

    def event_source(g, a, seen=()):
        assert (g, a) not in seen
        row = reader.tae(g)[a]
        if row.get('ImportedAnimation') is not None and not row.get('Events'):
            imp = int(row['ImportedAnimation'])
            return event_source(imp // 1000000 if imp >= 1000000 else g, imp % 1000000, seen + ((g, a),))
        return g, a, row

    nr_reader = pg.AnimationReader(pk, [b.effective('chr/c0000.anibnd.dcx').parent.parent], b.work / 'source/nr-reader')
    art_type, art_source = art_types(b, arts, [weps[w['source']]['cells']['swordArtsParamId'] for w in b.weapons], reader, nr_reader)
    nr_arts = set(b.table('nr', 'SwordArtsParam'))
    art_names = {}
    for label in ('source', 'base'):
        for m in load(b.work / f'source/{label}-item.json')['Members']:
            if re.sub(r'(_dlc0\d)?\.fmg$', '', m['MemberName']) == 'ArtsName':
                art_names.setdefault(label, {}).update({r['RowId']: r['Text'] for r in m.get('Rows', []) if r.get('Text')})
    for slot, w in enumerate(b.weapons):
        s = weps[w['source']]['cells']
        sa = arts[s['swordArtsParamId']]['cells']
        sp_grp = w.get('specialGroup', s['spAtkcategory'])
        groups = ([] if w.get('nativeMoveset') else [s['wepmotionCategory']] + ([sp_grp] if sp_grp else [])) + [600 + sa['swordArtsTypeNew']]
        # An art NR already has (same ID, type and name) is NR's own row: its motion group stays NR's and nothing of
        # ERR's art is ported (ERR 战吼 adds 1811/1813, 2102 ...).
        # batch.json "nrArt": false ports ERR's version anyway.
        sid = s['swordArtsParamId']
        native = (sid in nr_arts and art_type[sid] == sa['swordArtsTypeNew']
                  and art_names['base'].get(sid) == art_names['source'].get(sid))
        nr_art = w.get('nrArt', native)
        if nr_art:
            if not native:
                raise SystemExit(f"{w['name']}：nrArt 要求 NR 有同号同 type 同名的战技 {sid}")
            groups = groups[:-1]
        chosen = {}
        for g in groups:
            for a in events[str(g)]:
                if (g, a['ID']) not in absent:
                    chosen[a['ID']] = dict(group=g, action=a['ID'])
        # batch.json nrActions: NR-only actions of an NR group (Guardian's charged guard counter a271 30710/30715/
        # 32710/32715, melee-a ) join the private TAE as they are, so the weapon's routes and extra events reach them
        # `offset` keeps an NR group's actions apart from the source's same numbers, and runtime routes that group's
        # exact-ID nodes to them (melee-a the accepted FIA Guardian halberd moveset a687 wraps every halberd
        # action of the Guardian, so 花蕾刀's own routes never played for him)
        # batch.json weapons[].actionCopies {"new": source action}: the weapon's own action again under another number
        # (same clip and events), so a second native state can play it (weapon-fixes 瞬雷 40000 -> 40020, the
        # held-L2 dash alternates SwordArtsOneShot and SwordArtsOneShotComboEnd_2; runtime.py artChain)
        for new, old in (w.get('actionCopies') or {}).items():
            new, old = int(new), int(old)
            if new in chosen or old not in chosen:
                raise SystemExit(f"{w['name']} actionCopies {new} <- {old}：新号已有动作或源号没有动作")
            chosen[new] = dict(chosen[old])
        # batch.json weapons[].actionReplace {"new": source action}: same, over an action the base group filled
        # (weapon-fixes 恶兵锁镰 two-handed L1 plays ERR's AttackBothLeftSpecial 32100-32120 through NR's
        # AttackBothLeft 34000-34020 / dash 34200, which held the plain axe dual moves; runtime.py bothLeftSpecial)
        for new, old in (w.get('actionReplace') or {}).items():
            new, old = int(new), int(old)
            if new not in chosen or old not in chosen:
                raise SystemExit(f"{w['name']} actionReplace {new} <- {old}：新号没有可替换的动作或源号没有动作")
            chosen[new] = dict(chosen[old])
        for x in w.get('nrActions', []):
            g, off = x['group'], x.get('offset', 0)
            for aid in x['actions']:
                if aid + off in chosen:
                    raise SystemExit(f"nrActions {aid + off} 已在 {w['name']} 的源动作里")
                chosen[aid + off] = dict(group=g, action=aid, eventGroup=g, eventAction=aid, nr=True,
                                         **({'routeAnim': g * 1000000 + aid} if off else {}))
        no_priv = bool(w.get('nativeMoveset') and nr_art)
        nrw_donor = b.table('nr', 'EquipParamWeapon')[w['donor']]['cells']
        d = dict(source=w['source'], target=target_id(w), name=w['name'], donor=w['donor'], slot=slot + 1,
                 group=0 if no_priv else res[f'action-{slot}']['start'],
                 variation=nrw_donor['behaviorVariationId'] if no_priv else res[f'behavior-{slot}-1']['start'] // 1000 % 100000,
                 sourceVariation=s['behaviorVariationId'],
                 baseGroup=nrw_donor['wepmotionCategory'] if w.get('nativeMoveset') else groups[0],
                 # a source spAtk group ERR's anibnd lacks falls back to the motion group (ERR 239, 289: no a239/a289)
                 specialGroup=0 if (w.get('nativeMoveset') or not events.get(str(sp_grp))) else sp_grp,
                 sourceSpecialCategory=s['spAtkcategory'],
                 skillGroup=0 if (no_priv or nr_art) else groups[-1], sourceArt=s['swordArtsParamId'],
                 targetArt=s['swordArtsParamId'] if nr_art else res['private-SwordArtsParam']['start'] + slot,
                 artType=art_type[s['swordArtsParamId']], **({'nrArt': True} if nr_art else {}),
                 **({'noPrivateTae': True} if no_priv else {}),
                 sourceArtType=sa['swordArtsTypeNew'], sourceArtSemantics=art_source[sa['swordArtsTypeNew']], actions=chosen,
                 rarity=w.get('rarity'), **({'toughness': w['toughness']} if w.get('toughness') else {}))
        design.append(d)
        if no_priv:
            continue
        for aid, aa in chosen.items():
            if aa.get('nr'):
                continue  # NR's own events and judges (params adds the donor's judges the variation lacks)
            g, a, row = event_source(aa['group'], aa['action'])
            aa.update(eventGroup=g, eventAction=a)
            # a bullet only the weapon's own guard counter fires is a hidden mechanic NR players read from the
            # intrinsic affix (melee-b 黑铁大锤's counter adds a holy shockwave); params asks for intrinsic
            if aa['group'] == d['specialGroup'] and 'Counter' in row.get('AnimFileName', '') and any(e['Type'] == 2 for e in row['Events']):
                d['counterBullet'] = True
            for e in row['Events']:
                if e['Type'] in (66, 67, 302):
                    effectids.add(struct.unpack_from('<i', bytes.fromhex(e['RawParameterHex']))[0])
                # 331 AddSpEffect_WeaponArts names two effects (enough FP at 0, not enough at 4); the weapon-buff arts
                # use it. Melee-e 阿扎什之怒's fire buff 940/942 (-> 941/943) never left ERR, NR has no 940-943.
                if e['Type'] == 331:
                    effectids.update(v for v in struct.unpack_from('<ii', bytes.fromhex(e['RawParameterHex'])) if v >= 0)
                if e['Type'] == 795:
                    toughids.add(e['Parameters']['ToughnessParamID'])
                # 118 SpawnFFX_Blade is the swing light; collected with 96 so it gets the source's own private copy
                # (ERTE Friede scythe trails left on 450521/450060/401002 showed NR's own or an ER-format file)
                if e['Type'] in FX_EVENTS:
                    fx.add(e['Parameters']['FFXID'])
                if e['Type'] == 129:
                    sounds.add((e['Parameters']['SoundType'], e['Parameters']['SoundID']))
                # 307 InvokePCBehavior fires a judge without a Type 1 (left-hand shield swings, jump landings, 丹恩流's art;
                # 2 shields and that art had no rows)
                if e['Type'] not in (1, 2, 307):
                    continue
                p = e['Parameters']
                judge = p.get('BehaviorJudgeID', -1)
                # Source 1/2 (dual attacks 34xxx) resolve through the hand's weapon variation like Source 0
                # (melee-a skipping them left all 800-897 judges without rows, dual attacks dealt no damage)
                # AttackType 62/64 are dummy/parry; 3 is a real hit (great spears 20 judges of 梅瑟莫士兵矛 lost)
                if judge < 0 or e['Type'] == 1 and p.get('AttackType', 0) in (62, 64):
                    continue
                fam = 1 if judge < 1000 else judge // 1000
                local = judge % 1000
                if judge in w.get('nativeJudges', []):
                    continue
                source_variation = w.get('sourceBehaviorVariation', d['sourceVariation'])
                probes = [fam * 100000000 + v * 1000 + local for v in (source_variation, source_variation // 100 * 100, 0)]
                found = next((i for i in probes if i in beh), None)
                if found is None:
                    # the source game resolves nothing here either (ERR 8520000 a40 30500 judge 1, ): keep it unresolved
                    unresolved.append(dict(weapon=w['source'], action=aid, judge=judge, probes=probes))
                    continue
                target = fam * 100000000 + d['variation'] * 1000 + local
                if target in selected:
                    assert selected[target]['source'] == found
                selected[target] = dict(source=found, target=target, weapon=w['source'], judge=judge, cells=beh[found]['cells'])
        # Backstabs/ripostes and guarding play common animations, so no weapon group names their judges (5xx crits,
        # 460/470/480 guard in a012 etc.); the source resolves them through its class base, the private variation's
        # base has none (crit-judges, melee5 ; guard-judges, 17 ports guarded with no data )
        for local in (COMMON_JUDGES if not w.get('nativeMoveset') else ()):
            probes = [100000000 + v * 1000 + local for v in (d['sourceVariation'], d['sourceVariation'] // 100 * 100)]
            found = next((i for i in probes if i in beh), None)
            target = 100000000 + d['variation'] * 1000 + local
            if found is not None and target not in selected:
                c = beh[found]['cells']
                table = {0: 'AtkParam_Pc', 1: 'Bullet', 2: 'SpEffectParam'}.get(c.get('refType'))
                if table and not critical_source.get(table, c.get('refId', -1)):
                    print('CRIT_SOURCE_DANGLING_NOT_IMPORTED', w['source'], found, table, c.get('refId'), flush=True)
                    continue
                selected[target] = dict(source=found, target=target, weapon=w['source'], judge=local, cells=c)
    # A source action without a playable clip is not ported; the weapon keeps NR's same-numbered action of the same
    # motion group. Attack events ERR added only there (melee-a a038 33030 null clip, judges 350/352 under
    # StateInfo 32069/32070) are declared as dropped for attack-event-coverage instead of a FAIL per weapon.
    sig = lambda row: collections.Counter(filter(None, (pg.attack_event_signature(e) for e in (row or {}).get('Events', []))))
    overrides = load(b.work / 'cost-overrides.json') if (b.work / 'cost-overrides.json').exists() else {}
    from params import SCALING
    cmsg_path = b.work / 'base-cmsg-full.json' if (b.work / 'base-cmsg-full.json').exists() else b.work / 'base-cmsg.json'
    nr_nodes_logical = {n['m_animId'] % 1000000 for n in load(cmsg_path).get('Nodes', []) if 'm_animId' in n}
    for d in design:
        key = f"EquipParamWeapon:{d['target']}"
        wcfg = next((w for w in b.weapons if w['source'] == d['source']), {})
        if d.get('noPrivateTae'):
            motion = d['baseGroup']
            nr_sp = b.table('nr', 'EquipParamWeapon')[d['donor']]['cells']['spAtkcategory']
            src_tae = reader.tae(motion) or {}
            nr_sp_tae = nr_reader.tae(nr_sp) or {}
            nr_base_tae = nr_reader.tae(motion) or {}
            dropped_anims, adapt = [], {}
            for aid, anim in sorted(src_tae.items()):
                if 40000 <= aid < 50000:
                    continue
                if nr_nodes_logical and aid not in nr_nodes_logical:
                    continue
                nr_row = nr_sp_tae.get(aid) or nr_base_tae.get(aid)
                if nr_row is None:
                    dropped_anims.append(aid)
                    continue
                lost = sig(anim) - sig(nr_row)
                if lost:
                    adapt[str(aid)] = [dict(source=list(k), target=None, count=n, reason=(
                        f'Shield uses NR native moveset a{motion:03d}/a{nr_sp:03d} (source spAtkcategory=0); '
                        'ERR-only base TAE attack-event edits stay behind')) for k, n in sorted(lost.items())]
            if dropped_anims:
                overrides.setdefault(key, {})['droppedAnimations'] = dropped_anims
            elif key in overrides:
                overrides[key].pop('droppedAnimations', None)
            if adapt:
                overrides.setdefault(key, {})['attackEventAdaptations'] = adapt
            elif key in overrides:
                overrides[key].pop('attackEventAdaptations', None)
            continue
        motion, special = d['baseGroup'], d['specialGroup']
        adapt = {}
        for g, aid in sorted(absent):
            if g != motion or str(aid) in d['actions'] or (special and aid in (reader.tae(special) or {})):
                continue
            lost = sig(reader.tae(g).get(aid)) - sig((nr_reader.tae(g) or {}).get(aid))
            if lost:
                adapt[str(aid)] = [dict(source=list(k), target=None, count=n, reason=(
                    f'ERR a{g:03d}_{aid:06d} has no playable clip, so the action is not ported and the NR a{g:03d} '
                    'entry plays; these ERR-only attack events of that entry stay behind')) for k, n in sorted(lost.items())]
        key = f"EquipParamWeapon:{d['target']}"
        wcfg = next((w for w in b.weapons if w['source'] == d['source']), {})
        for aid_k, entries in (wcfg.get('attackEventAdaptations') or {}).items():
            adapt.setdefault(str(aid_k), []).extend(entries)
        if adapt:
            overrides.setdefault(key, {})['attackEventAdaptations'] = adapt
        elif key in overrides:
            overrides[key].pop('attackEventAdaptations', None)
        for ck, cv in (wcfg.get('costOverrides') or {}).items():
            overrides.setdefault(key, {})[ck] = cv
        # actionReplace: the anim gate holds the replaced logical stage to the replacing source action
        if wcfg.get('actionReplace'):
            overrides.setdefault(key, {})['replacedAnimations'] = {str(k): int(v) for k, v in wcfg['actionReplace'].items()}
        elif key in overrides:
            overrides[key].pop('replacedAnimations', None)
        # batch.json scaling is an explicit exception to the class template (melee-a 剑型长矛 leans on
        # Strength as in ER/ERR, NR's heavy thrusting swords are 38/58)
        given = wcfg.get('scaling')
        for f, v in zip(SCALING, given or []):
            overrides.setdefault(key, {})[f] = v
        if not given and key in overrides:
            for f in SCALING:
                overrides[key].pop(f, None)
    overrides = {k: v for k, v in overrides.items() if v}
    if overrides:
        save(b.work / 'cost-overrides.json', overrides)
    else:
        (b.work / 'cost-overrides.json').unlink(missing_ok=True)
    save(b.work / 'design.json', design)
    save(b.work / 'behaviors.json', list(selected.values()))
    save(b.work / 'behaviors-unresolved-in-source.json', unresolved)
    if unresolved:
        print('BEHAVIOR_UNRESOLVED_IN_SOURCE', [(x['weapon'], x['action'], x['judge']) for x in unresolved], flush=True)
    ladders, const_ladders = weapon_hit_ladders(b)
    effectids.update(sid + off for sid, steps in ladders.items() for off in range(max(steps) + 1))
    save(b.work / 'weapon-hit-ladders.json', {str(sid): steps for sid, steps in ladders.items()})
    save(b.work / 'weapon-constant-hit-ladders.json', {str(sid): steps for sid, steps in const_ladders.items()})
    save(b.work / 'extra-refs.json', dict(effects=sorted(effectids), toughness=sorted(toughids), fxr=sorted(fx), sounds=sorted(sounds)))
    src = pk.Regulation('er', ERR / 'regulation.bin')
    src.fetch({'SpEffectParam': {i for i in effectids if i >= 0}})
    args = []
    for w in b.weapons:
        args += ['--root', f"EquipParamWeapon:{w['source']}"]
    for i in sorted({r['source'] for r in selected.values()}):
        args += ['--root', f'BehaviorParam_PC:{i}']
    for i in sorted(effectids):
        if i >= 0 and src.get('SpEffectParam', i):
            args += ['--root', f'SpEffectParam:{i}']
    # SpEffects the batch's own HKS reads or adds (batch.json speed.lua {sp:N}, runtime.py)
    for i in sorted({int(x) for x in re.findall(r'\{sp:(\d+)\}', (b.cfg.get('speed') or {}).get('lua', ''))}):
        args += ['--root', f'SpEffectParam:{i}']
    # Bullets that exist as NATIVE_SAME in NR can still reference an AtkParam_Pc absent from NR (e.g. Verdigris
    # Bullet 200003180 -> AtkParam_Pc 700000198); pull missing atkId_Bullet rows into closure-complete.
    bul_ids = {r['cells']['refId'] for r in selected.values() if r['cells'].get('refType') == 1 and r['cells'].get('refId', -1) > 0}
    if bul_ids:
        src.fetch({'Bullet': bul_ids})
        nr_atk_ids = set(b.table('nr', 'AtkParam_Pc'))
        extra_atks = set()
        for bid in bul_ids:
            brow = src.get('Bullet', bid)
            aid_b = brow['cells'].get('atkId_Bullet', -1) if brow else -1
            if aid_b > 0 and aid_b not in nr_atk_ids:
                extra_atks.add(aid_b)
        if extra_atks:
            src.fetch({'AtkParam_Pc': extra_atks})
            for aid_b in sorted(extra_atks):
                if src.get('AtkParam_Pc', aid_b):
                    args += ['--root', f'AtkParam_Pc:{aid_b}']
    stamp = b.work / 'closure-complete.args.json'
    if not stamp.exists() or load(stamp) != [str(a) for a in args]:
        (b.work / 'closure-complete.json').unlink(missing_ok=True)
    save(stamp, [str(a) for a in args])
    if not (b.work / 'closure-complete.json').exists():
        b.portkit('closure', '--game', 'er', '--regulation', ERR / 'regulation.bin', '--target-game', 'nr',
                  '--target-regulation', b.effective('regulation.bin'), '--cells', '--depth', '18',
                  '--out', b.work / 'closure-complete.json', *args, label='closure-complete')
    save(b.work / 'source/extra-effects.json',
         [dict(r, param='SpEffectParam') for i in effectids if (r := src.get('SpEffectParam', i))])
    print('PLAN', [(d['name'], d['group'], len(d['actions'])) for d in design], 'BEHAVIORS', len(selected),
          'EVENT_REFS', len(effectids), len(toughids), len(fx), len(sounds), flush=True)
