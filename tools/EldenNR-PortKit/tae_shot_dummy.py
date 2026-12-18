"""Type 2 (BulletBehavior) shots on DummyPoly 0 in new/changed player TAE members.

ER / ERR fire the extra arrows of a volley from dummy 0 (Ansbach a937 995 x3,
Spread Crossbow a235 342 x7 per shot). No native NR player shot uses dummy 0; ported
as-is the spread bolts came out of the character's body (ERR DLC ranged, looked
like hitting itself). Deleting them cuts Ansbach to 5 of ERR's 11
arrows and the spread bolt to 10 of 31 (hit counts differ from ER).
Move each to the muzzle dummy the same action's other shots use (bow 58, crossbow
55 / left hand 56). The self frost blamed on these shots was SpEffect 904 (next gate).

tae-volley-hit-cap: several Type 2 events of one action with the same judge at the same time
(ERR a235: 342 x7 per shot). Each event is its own emission; isUseSharedHitList only keeps one
emission's bolts from hitting a body twice, so a point-blank target took every event's hit
(10 per spread shot, "apply the hit cap"). Keep the bolt count: fire one event
whose bullet row has numShoot x N over the same fan (ERR DLC ranged judge 343).
WARN, not FAIL: a source can mean several hits on purpose (Ansbach art 995 x4 in ERR).
An event that already exists unchanged in the base member of the same action is
inherited and not reported.

tae-self-speffect-harmful: Type 66/67 events put an SpEffect on the actor itself.
SpEffect IDs mean different things in ER and NR: ERR's art marker 904 (empty in ER)
is NR frost buildup 55, so the ported Ansbach art frostbit the player on every use
(ERR DLC ranged). A new event whose NR SpEffect row builds an ailment or drains HP
fails; inherited events (same action, same payload in the base member) are skipped.

tae-attack-param-short: NR AttackBehavior (Type 1) payloads are 32 bytes, ER/ERR's are 16.
NR reads byte +0x10 and, when it is 1, adds the active weapon enchant's arrowBehaviorOffset
(holy 13, fire 11) to the behavior variation (0x14040CA20 -> PlayerIns 0x140668B30). A 16-byte
payload makes +0x10 the next event's type, so under grease / Sacred Blade those hits looked up
missing rows: puppet curved sword plunge 4 hits -> 1, Fallen fire greatsword roll lost damage
(). Pad to 32 bytes with zeros (every native Type 1 has +0x10 = 0). FAIL for new or
changed events, WARN for events inherited unchanged from the base member.
tae-bullet-hitlist-id: a Type 2 shot joins the shared hit list that a Type 341 event of the same action
creates (341 byte +0 = list id). ER reads the list id from shot byte +0x10 (eldenring.exe 0x140427601);
NR reads it from +0x11 (nightreign.exe 0x14040D052) and uses +0x10 == 1 as the enchant / arrow-offset
switch (0x14040CE60). Byte +0x12 >= 0x80 means no list. Ported unchanged, ER shots naming list 1/2 at
+0x10 read list 0 in NR, which those actions don't create, so every shot hit on its own: perfume
bottles two-handed / dual 10 hits per R1, 20 per plunge (a56 32xxx-34xxx). Move the id
to +0x11 and clear +0x10. FAIL for new or changed events, WARN for events inherited unchanged.
tae-judge-variation-collision: a Type 1 judge >= 1000 is looked up as base + V*1000 + xxx before
the shared base + xxx row (base = thousands digit x 1e8). The ERR colossal movesets added shared
hit rows 9e8 + xxx, but for some weapons the native per-variation row of the same number is a
self-target marker bullet, so the attack animated with no hit (Duelist Greataxe 2H second light
a382 9065 -> 902300065, ). FAIL when a weapon using the member has a per-V row that
differs from the shared row the event was written for; move the event to a free xxx. A per-V row
that the candidate itself adds (absent from the base regulation) is the port's own private route, not a
collision (melee5 315050xxx, ).
"""
from pathlib import Path
import re
import struct


def dummy_zero_shots(animations):
    out = set()
    for aid, animation in animations.items():
        for event in animation['Events']:
            if event['Type'] != 2 or not event.get('RawParameterHex'):
                continue
            raw = bytes.fromhex(event['RawParameterHex'])
            if len(raw) >= 12 and struct.unpack_from('<i', raw, 0)[0] == 0:
                out.add((int(aid), event['Index'], event['RawParameterHex'], struct.unpack_from('<i', raw, 8)[0]))
    return out


def payload_key(hexs):
    """Payload identity across zero padding (ER 16/24-byte payloads padded to NR's 32)."""
    return bytes.fromhex(hexs or '').rstrip(b'\x00')


def check_events(animations, member, before=None):
    inherited = {(aid, payload_key(hexs)) for aid, _, hexs, _ in dummy_zero_shots(before or {})}
    items = []
    for aid, index, hexs, judge in sorted(dummy_zero_shots(animations)):
        if (aid, payload_key(hexs)) in inherited:
            continue
        items.append(dict(level='FAIL', check='tae-shot-dummy-zero', object=f'{member}:{aid}#{index}',
                          message=f'Type2 射击（判定 {judge}）挂在 DummyPoly 0：NR 原生射击不用 dummy 0，会从角色身体里射出；'
                                  '这是 ER 齐射的额外箭，不要删除（删了箭数会比 ER 少），改挂同一动作其它射击的枪口 dummy',
                          animationId=aid, eventIndex=index, behaviorJudgeId=judge))
    return items


VOLLEY_MIN = 3


def simultaneous_shots(animations):
    """{(aid, judge, start, end): [event index]} for groups of >= VOLLEY_MIN identical-judge Type 2 events."""
    groups = {}
    for aid, animation in animations.items():
        for event in animation['Events']:
            raw = bytes.fromhex(event.get('RawParameterHex') or '')
            if event['Type'] != 2 or len(raw) < 12:
                continue
            key = (int(aid), struct.unpack_from('<i', raw, 8)[0], round(event['StartTime'], 4), round(event['EndTime'], 4))
            groups.setdefault(key, []).append(event['Index'])
    return {k: v for k, v in groups.items() if len(v) >= VOLLEY_MIN}


def check_volleys(animations, member, before=None):
    inherited = {(k[0], k[1], len(v)) for k, v in simultaneous_shots(before or {}).items()}
    items = []
    for (aid, judge, start, _), idx in sorted(simultaneous_shots(animations).items()):
        if (aid, judge, len(idx)) in inherited:
            continue
        items.append(dict(level='WARN', check='tae-volley-hit-cap', object=f'{member}:{aid}@{start}',
                          message=f'{len(idx)} 个判定 {judge} 的 Type2 射击在同一时刻发射：每个事件是独立发射，'
                                  '共享命中表只管一次发射内的子弹，贴脸时一个目标会吃满全部事件的命中（没有命中上限）；'
                                  f'要上限就保留子弹总数，改成一个事件、子弹行 numShoot×{len(idx)} 覆盖同一扇面；来源本意是多次命中（如安帕赫战技 995×4）可保留',
                          animationId=aid, behaviorJudgeId=judge, eventIndexes=idx))
    return items


AILMENTS = ('poizonAttackPower', 'diseaseAttackPower', 'bloodAttackPower', 'curseAttackPower',
            'freezeAttackPower', 'sleepAttackPower', 'madnessAttackPower')


def harmful_speffects(regulation):
    out = {}
    for row in regulation.column('SpEffectParam', list(AILMENTS) + ['changeHpRate', 'changeHpPoint']):
        c = row['cells']
        bad = [f'{k}={c[k]}' for k in AILMENTS + ('changeHpRate', 'changeHpPoint') if c[k] > 0]
        if bad:
            out[row['id']] = ', '.join(bad)
    return out


def self_speffects(animations):
    out = set()
    for aid, animation in animations.items():
        for event in animation['Events']:
            raw = bytes.fromhex(event.get('RawParameterHex') or '')
            if event['Type'] in (66, 67) and len(raw) >= 4:
                out.add((int(aid), event['Index'], event['RawParameterHex'], struct.unpack_from('<i', raw, 0)[0]))
    return out


def check_self_speffects(animations, member, harmful, before=None):
    inherited = {(aid, payload_key(hexs)) for aid, _, hexs, _ in self_speffects(before or {})}
    items = []
    for aid, index, hexs, sp in sorted(self_speffects(animations)):
        if sp in harmful and (aid, payload_key(hexs)) not in inherited:
            items.append(dict(level='FAIL', check='tae-self-speffect-harmful', object=f'{member}:{aid}#{index}',
                              message=f'给自己挂的 SpEffect {sp} 在 NR 是伤害／异常累积（{harmful[sp]}），实机会伤到自己；'
                                      'ER 与 NR 的同号 SpEffect 含义可能不同，删除这个事件或换成 NR 里含义相同的行',
                              animationId=aid, eventIndex=index, spEffectId=sp))
    return items


def short_attacks(animations):
    out = set()
    for aid, animation in animations.items():
        for event in animation['Events']:
            if event['Type'] == 1 and len(bytes.fromhex(event.get('RawParameterHex') or '')) < 32:
                out.add((int(aid), event['Index'], event['RawParameterHex']))
    return out


def check_attack_params(animations, member, before=None):
    inherited = {(aid, hexs) for aid, _, hexs in short_attacks(before or {})}
    found = sorted(short_attacks(animations))
    items = []
    for level, group in (('FAIL', [x for x in found if (x[0], x[2]) not in inherited]),
                         ('WARN', [x for x in found if (x[0], x[2]) in inherited])):
        if not group:
            continue
        items.append(dict(level=level, check='tae-attack-param-short', object=member,
                          message=f'{len(group)} 个 Type1 攻击事件参数不足 32 字节（ER 格式 16 字节）：NR 把 +0x10 当作“加附魔的 '
                                  'arrowBehaviorOffset”，读到的是下一个事件的类型，擦油脂/圣律剑刃后这些判定会查到别的 BehaviorParam 行，'
                                  '丢段、掉伤害；补零到 32 字节（原生 +0x10 全是 0）'
                                  + ('；这些事件沿用自基底，基底本身待修' if level == 'WARN' else ''),
                          events=[f'{aid}#{index}' for aid, index, _ in group[:20]], count=len(group)))
    return items


def misplaced_hitlist_ids(animations):
    """(aid, index, payload hex, list id) Type 2 shots naming one of the action's Type 341 hit lists at ER's +0x10, not NR's +0x11."""
    out = set()
    for aid, animation in animations.items():
        lists = set()
        for event in animation['Events']:
            raw = bytes.fromhex(event.get('RawParameterHex') or '')
            if event['Type'] == 341 and raw:
                lists.add(struct.unpack_from('b', raw, 0)[0])
        for event in animation['Events']:
            raw = bytes.fromhex(event.get('RawParameterHex') or '')
            if event['Type'] != 2 or len(raw) < 19 or raw[18] >= 0x80:
                continue
            er_id, nr_id = raw[16], struct.unpack_from('b', raw, 17)[0]
            if er_id and er_id in lists and nr_id != er_id:
                out.add((int(aid), event['Index'], event['RawParameterHex'], er_id))
    return out


def check_hitlist_ids(animations, member, before=None):
    inherited = {(aid, payload_key(hexs)) for aid, _, hexs, _ in misplaced_hitlist_ids(before or {})}
    found = sorted(misplaced_hitlist_ids(animations))
    items = []
    for level, group in (('FAIL', [x for x in found if (x[0], payload_key(x[2])) not in inherited]),
                         ('WARN', [x for x in found if (x[0], payload_key(x[2])) in inherited])):
        if not group:
            continue
        items.append(dict(level=level, check='tae-bullet-hitlist-id', object=member,
                          message=f'{len(group)} 个 Type2 射击按 ER 格式把共用命中表编号写在 +0x10：NR 从 +0x11 读，'
                                  '读到 0 号表（这些动作的 341 没建），连不上表，每发子弹各打一次（调香瓶双手 R1 10 下）；'
                                  '把编号挪到 +0x11、+0x10 清 0（NR 的 +0x10=1 是附魔／箭矢偏移开关）'
                                  + ('；这些事件沿用自基底，基底本身待修' if level == 'WARN' else ''),
                          events=[f'{aid}#{index}' for aid, index, _, _ in group[:20]], count=len(group)))
    return items


def judge_collisions(animations, users, behavior, own=frozenset()):
    """(aid, index, judge, weapon, per-V row) where the shared row loses to a different per-V row."""
    out = []
    for aid, animation in animations.items():
        for event in animation['Events']:
            raw = bytes.fromhex(event.get('RawParameterHex') or '')
            if event['Type'] != 1 or len(raw) < 12:
                continue
            judge = struct.unpack_from('<i', raw, 8)[0]
            if judge < 1000:
                continue
            base, k = (judge // 1000) * 100000000, judge % 1000
            shared = behavior.get(base + k)
            if shared is None:
                continue
            for weapon, variations in users:
                for v in variations:
                    row = behavior.get(base + v * 1000 + k)
                    if row is not None:
                        if (row['refType'], row['refId']) != (shared['refType'], shared['refId']) and base + v * 1000 + k not in own:
                            out.append((int(aid), event['Index'], judge, weapon, base + v * 1000 + k))
                        break
    return out


def check_judge_collisions(animations, member, users, behavior, before=None, own=frozenset()):
    inherited = {(aid, j, w) for aid, _, j, w, _ in judge_collisions(before or {}, users, behavior, own)}
    items = []
    for aid, index, judge, weapon, rid in sorted(set(judge_collisions(animations, users, behavior, own))):
        level = 'WARN' if (aid, judge, weapon) in inherited else 'FAIL'
        items.append(dict(level=level, check='tae-judge-variation-collision', object=f'{member}:{aid}#{index}',
                          message=f'判定 {judge} 本意是共用行 {(judge // 1000) * 100000000 + judge % 1000}，但武器 {weapon} '
                                  f'先查到自己变体的 {rid}（内容不同），这一下实际不出判定；把事件换到所有变体都没占用的编号'
                                  + ('；沿用自基底' if level == 'WARN' else ''),
                          animationId=aid, eventIndex=index, judge=judge, weaponId=weapon, behaviorRow=rid))
    return items


_WEAPONS = {}


def judge_users(regulation, category):
    if id(regulation) not in _WEAPONS:
        _WEAPONS[id(regulation)] = regulation.column('EquipParamWeapon', ['behaviorVariationId', 'wepmotionCategory', 'spAtkcategory',
                                                  'heroID', 'heroMovesetOverrideID', 'heroBehaviorVariationID'])
    users = []
    for row in _WEAPONS[id(regulation)]:
        c = row['cells']
        if row['id'] % 10000:
            continue
        hero = c['heroID'] > 0 and c['heroMovesetOverrideID'] == category
        if category in (c['wepmotionCategory'], c['spAtkcategory']) or hero:
            vs = ([c['heroBehaviorVariationID']] if hero and c['heroBehaviorVariationID'] >= 0 else []) + [c['behaviorVariationId']]
            users.append((row['id'], vs))
    return users


def audit(pk, candidate, base, work):
    import port_gates as g
    from weapon_nr import tae_animations
    roots = [Path(candidate)] + ([Path(base)] if base and base != '-' else [])
    binder = g.effective_file(roots, 'chr/c0000.anibnd.dcx')
    if binder is None:
        return []
    prior = g.effective_file(roots[1:], 'chr/c0000.anibnd.dcx') or g.native_animation_root(work) / 'chr/c0000.anibnd.dcx'
    before = g.memberlist(prior, work) if prior.is_file() else {}
    reg = g.effective_file(roots, 'regulation.bin')
    regulation = pk.Regulation('nr', str(reg)) if reg else None
    harmful = harmful_speffects(regulation) if reg else {}
    behavior = {r['id']: r['cells'] for r in regulation.column('BehaviorParam_PC', ['refType', 'refId'])} if reg else {}
    prior_reg = g.effective_file(roots[1:], 'regulation.bin') if len(roots) > 1 else None
    own = set(behavior) - {r['id'] for r in pk.Regulation('nr', str(prior_reg)).column('BehaviorParam_PC', ['refType'])} if prior_reg and behavior else set()
    items = []
    for name, member in g.memberlist(binder, work).items():
        if not re.fullmatch(r'a\d+\.tae', name) or (name in before and member['Sha256'] == before[name]['Sha256']):
            continue
        category = int(re.fullmatch(r'a(\d+)\.tae', name)[1])
        animations = tae_animations(pk, binder, category, Path(work) / 'events')
        if animations is None:
            raise ValueError(f'Cannot read changed TAE member: {name}')
        old = tae_animations(pk, prior, category, Path(work) / 'events-before') if name in before else None
        items.extend(check_events(animations, name, old))
        items.extend(check_self_speffects(animations, name, harmful, old))
        items.extend(check_volleys(animations, name, old))
        items.extend(check_attack_params(animations, name, old))
        items.extend(check_hitlist_ids(animations, name, old))
        if behavior:
            items.extend(check_judge_collisions(animations, name, judge_users(regulation, category), behavior, old, own))
    return items
