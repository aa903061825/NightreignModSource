"""params: every PARAM row of the batch as one PARAM_ROWS plan (param-rows.json + param-definitions.json) and the
final idmap.

Rules (project 3A + nightreign-port section 3), lifted from the  melee-a executor:
- closure rows: NR-native same IDs are reused; Atk/Bullet always private; SpEffect / Vfx private unless native;
  ER-only system tables map to native or drop; ERR perfect-timing markers (6910-6999 ...) drop with consumers;
  the successive-hit adders 6900-6909 stay native.
- private rows start from the NR row of the same ID (or the table's first native row), overlay source fields,
  remap every closure edge; AtkParam damage from ER same ID, else median ratio of shared rows, else /10;
  SpEffect point changes from ER same ID, else /10.
- weapons start from the donor's full row; source identity fields, traces/resident SFX, ER attackBase and
  stamina rate overlay it; scaling = NR same-shape template (same function as the scaling gate) unless
  batch.json gives `scaling`; affinity variants follow the donor's +100..+1800 rows (physical halved into the
  element); carriers at the donor's CustomWeapon offsets; default art from SwordArtsParam 101 with ER FP.
- an intrinsic AttachEffect per weapon (batch.json `intrinsic: {name, info}`) carries resident effects.
"""
from __future__ import annotations

import collections
import copy
import statistics
import sys

from core import ER, ERR, PORTKIT, load, save, sha
from reserve import donor_offsets

sys.path.insert(0, str(PORTKIT))
import weapon_nr  # noqa: E402
from state_type_collision import NR_NATIVE_STATES  # noqa: E402
import nr_default_zero  # noqa: E402

PRIVATE = ['AtkParam_Pc', 'SpEffectParam', 'Bullet', 'SpEffectVfxParam', 'AttachEffectParam', 'SwordArtsParam', 'ToughnessParam']
ER_ONLY = {'FinalDamageRateParam', 'CalcCorrectGraph', 'EquipMtrlSetParam', 'ReinforceParamWeapon', 'AttackElementCorrectParam'}
# NR ailment ladder roots the rows are mapped onto (hit buildup stays in the weapon's native hit slots).
AILMENT_NATIVE = [0, 100, 105000, 105010, 106000, 106010, 107000, 107010, 107024, 107510, 105001, 6880, 6881, 109000, 109500, 1724000]
AILMENT_MAP = [(105001, 105000), (107524, 107510), (107024, 107010), (5185155, 107000)]
PERFECT_TIMING = {109900, 5005000, 5005001, 179}
# successive-hit adders (AtkParam spEffectId0, accumuVal 2..20 under state 314): same rows in ER, ERR and NR, so they
# stay native; dropping them with the 69xx markers left every ported move without combo buildup.
COMBO_ADDERS = range(6900, 6910)
# NR reuses the bytes of ER's Bullet damage falloffs: damageDamp+spelDamageDamp are a u16 and fire/thunder/stamina/
# knockbackDamp one float32 (NR rows: 0 / -1.0 in 13k rows, arrows 420 / 0.02). ER/ERR's 100 in all four makes that
# float 1.7e22 and the bullet stops where it spawns: the Smithscript hammer (melee-a ) and the ERR spear's private
# rows of 9-06; ER vanilla's knockbackDamp 0 gives a ~0 float, so those rows flew. Source bullets take NR's default.
NR_BULLET_DAMP_BYTES = dict(damageDamp=0, spelDamageDamp=0, fireDamageDamp=0, thunderDamageDamp=0, staminaDamp=-128,
                            knockbackDamp=-65)
IDENTITY = set('equipModelId equipModelCategory equipModelGender weaponCategory wepmotionCategory atkMaterial defSeMaterial1 '
               'defSeMaterial2 defSfxMaterial1 defSfxMaterial2 wepmotionOneHandId wepmotionBothHandId spAttribute '
               'spAttributeVariationValue atkAttribute atkAttribute2 isNormalAttackType isBlowAttackType isSlashAttackType '
               'isThrustAttackType isDualBlade absorpParamId isSkeletonBind postureControlId_Right postureControlId_Left '
               'wepCollidableType0 wepCollidableType1 wepSeIdOffset enchantSfxSize iconId'.split())  # iconId: melee-a/-b  showed the donor's icon
ATTACK_BASE = ['attackBasePhysics', 'attackBaseMagic', 'attackBaseFire', 'attackBaseThunder', 'attackBaseDark']
# NR scales ER's dual attacks: every dual-wield judge 800-896 and a paired weapon's (isDualBlade) two-handed judges
# 200-399 except the few single-blade ones carry ER's motion values x0.835 (504 + 182 native rows, NR/ER 0.80-0.84).
# Ports took ER/ERTE values unscaled and hit ~1.2x harder than NR's own.
NR_DUAL_RATE = 0.835
NR_DUAL_CORRECTIONS = ('atkPhysCorrection', 'atkMagCorrection', 'atkFireCorrection', 'atkThunCorrection', 'atkDarkCorrection')
NR_PAIRED_SINGLE_BLADE = {303, 306, 311, 313, 316, 317, 361, 385, 386}


def dual_judge(judge, paired):
    j = judge % 1000 if judge < 1000 else -1
    return 800 <= j <= 896 or (paired and 200 <= j < 400 and j not in NR_PAIRED_SINGLE_BLADE)
SCALING = ['correctStrength', 'correctAgility', 'correctMagic', 'correctFaith', 'correctLuck']
INTRINSIC_TEMPLATE = 12003002
ART_TEMPLATE = 101
SCHOOL_ATTACK_RATES = ('physicsAttackRate', 'magicAttackRate', 'fireAttackRate', 'thunderAttackRate', 'darkAttackRate')


def normalize_weapon_school_effect(cells):
    """Weapon-resident school boosts use the accepted 12% rule.

    Called only for newly ported resident effects. Keep school selectors and
    neutral rates intact; this is not a generic damage/buff rebalance.
    """
    if (cells.get('magParamChange') or cells.get('miracleParamChange')) and any(
            cells.get(f'magicSubCategoryChange{i}', 0) > 0 for i in (1, 2, 3)):
        for field in SCHOOL_ATTACK_RATES:
            if cells.get(field, 1) > 1:
                cells[field] = 1.12

# ER attack subcategory tags NR reads as something else: ER 124 storm = NR two-handed attack (1425 NR rows), ER 119
# thrown item = NR initial standard attack. Source rows move to tags no NR row uses, so a source passive boosts only the
# source's attacks (melee-b 角战士's +5% to 124 boosted every two-handed hit of any weapon).
# ER 122 dash attack = NR 127 dash attack (NR 122 is character skill: ported dash attacks fired the 技艺 cards and took
# 技艺 damage boosts, while NR's dash boosts 127/128/129 missed them).
# Same task: ER 120 two-handed = NR 124 (ER 120 is NR's throwing knife, so ported two-handed hits missed the two-handing
# affixes); ER 121 backstep/roll = NR 128 roll / 129 backstep (by the source row's suffix, ER_ROLL_OR_BACKSTEP); ER 123
# magma, 125 frost stomp, 127 stomp, 128, 129 dance have no NR meaning and NR reads them as ultimate / dual wield / dash /
# roll / backstep, so they move to the unused 2xx.
ER_TAG_REMAP = {124: 224, 119: 219, 122: 127, 120: 124, 123: 223, 125: 225, 127: 227, 128: 228, 129: 229}
ER_BACKSTEP_SUFFIX = {140, 141, 142, 143, 145, 340, 341, 342, 343, 345, 880, 881, 882, 883, 884, 885, 886, 889}


def er_roll_or_backstep(source_id):
    return 129 if source_id % 1000 in ER_BACKSTEP_SUFFIX else 128
SUBCAT = ['subCategory1', 'subCategory2', 'subCategory3', 'subCategory4', 'subCategory5',
          'magicSubCategoryChange1', 'magicSubCategoryChange2', 'magicSubCategoryChange3']
CONDITIONS = ['invocationConditionsStateChange1', 'invocationConditionsStateChange2', 'invocationConditionsStateChange3']
# ERR states every character carries (ERR 5400-5410, stateInfo 9200, on all players and enemies); NR never sets them
# (melee-a 分岔舌's burn 6880 / 6820 wait for 49022 or 9200, so in NR they never fired)
ERR_ALWAYS_STATES = {9200}
# NR's own target-hosted burst (Nebula 8981502 -> BehaviorParam 890000901 -> AtkParam_Npc 890000904)
NPC_DONOR = {'BehaviorParam': 890000901, 'AtkParam_Npc': 890000904}
RARITY_NAMES = ('[Common]', '[Uncommon]', '[Rare]', '[Legendary]')  # NR's own base weapons


def damage(k):
    return k.startswith(('atkPhys', 'atkMag', 'atkFire', 'atkThun', 'atkDark', 'atkStam', 'atkSuperArmor')) or \
        k in ('atkCorrection', 'atkGuardBreakCorrection')


def default_scaling(pk, s_cells, donor_cells, wep_type):
    import weapon_nr
    prof = weapon_nr.native_profile(pk, list(donor_cells))
    src = pk.Regulation('er', ERR / 'regulation.bin')
    _, expect, _ = weapon_nr.expected_scaling(prof, SCALING, src, s_cells, donor_cells, wep_type)
    return [round(expect[f]) for f in SCALING] if expect else None


def rarity_profile(nrw, src, dst, wep_type):
    """(fields NR's own base weapons of rarity dst keep at one value (>= 80%) different from rarity src's majority, base-attack
    total ratio dst/src of the class, else the median over classes). Gold = reinforceTypeId 400, materialSetId
    -1, isValidTough_ProtSADmg 0, ~1.11 x purple attack."""
    bases = [r['cells'] for i, r in nrw.items() if i % 10000 == 0 and i < 50000000 and r['name'].startswith(RARITY_NAMES)]
    of = {x: [c for c in bases if c.get('rarity') == x] for x in (src, dst)}
    uniform = {}
    for k in bases[0]:
        if k in ('rarity', 'throwAtkRate') or k.startswith(('attackBase', 'correct')):
            continue
        top = {x: collections.Counter(c.get(k) for c in of[x]).most_common(1)[0] for x in (src, dst)}
        if top[dst][0] != top[src][0] and top[dst][1] >= 0.8 * len(of[dst]) and top[src][1] >= 0.5 * len(of[src]):
            uniform[k] = top[dst][0]
    total = lambda c: sum(c.get(k, 0) for k in ATTACK_BASE)
    med = lambda x, t: statistics.median([total(c) for c in of[x] if c.get('wepType') == t] or [0])
    ratios = {t: med(dst, t) / med(src, t) for t in {c.get('wepType') for c in bases} if med(src, t) and med(dst, t)}
    return uniform, ratios.get(wep_type) or statistics.median(ratios.values())


def tag_attack_classes(b, pk, nr, D, full, rowsout):
    """NR attack-type relics only boost AtkParam rows tagged 119/104/100/130 in subCategory1-5 (PortKit
    attack-subcategory); ER has no 119. Same analysis as the gate over the private TAE events (= source events) and
    the private Behavior/Bullet/Atk rows; the tag goes into the first empty slot (melee-b 25 rows)."""
    import attack_subcategory as asc
    events = load(b.work / 'events.json')
    from actions import nr_reader_tae
    behaviour = {r['id']: r['cells'] for r in nr.column('BehaviorParam_PC', ['refType', 'refId'])}
    bullets = {r['id']: r['cells'] for r in nr.column('Bullet', ['atkId_Bullet', 'HitBulletID', 'intervalCreateBulletId'])}
    behaviour.update({i: c for (t, i), c in full.items() if t == 'BehaviorParam_PC'})
    bullets.update({i: c for (t, i), c in full.items() if t == 'Bullet'})
    rows = {(r['table'], r['rowId']): r for r in rowsout if r.get('operation') == 'added'}
    tagged = []
    for d in D:
        if d.get('noPrivateTae'):
            continue
        # Match the delivered weapon's effective layers, not just the source baseGroup.
        # greataxe group 32 + hand offsets 2/12 inherits 32040 from 34/44;
        # looking at 32 alone incorrectly labels 32030 as the last attack.
        weapon = full['EquipParamWeapon', d['target']]
        motion = weapon['wepmotionCategory']
        layers = [motion + (weapon.get(h) or 0)
                  for h in ('wepmotionOneHandId', 'wepmotionBothHandId')]
        anims = {}
        for category in dict.fromkeys(layers):
            for aid, row in (nr_reader_tae(b, category) or {}).items():
                anims.setdefault(int(aid), asc.attack_events(row))
        for aid, a in d['actions'].items():
            if a.get('nr'):
                anim = (nr_reader_tae(b, a['eventGroup']) or {}).get(a['eventAction'])
            else:
                anim = next((x for x in events.get(str(a['eventGroup']), [])
                             if x['ID'] == a['eventAction']), None)
                if anim is None:
                    import port_gates as pg
                    er_rdr = b.__dict__.setdefault('_er_reader', pg.AnimationReader(pk, [ERR], b.work / 'source/reader', 'er'))
                    anim = (er_rdr.tae(a['eventGroup']) or {}).get(a['eventAction'])
            if anim is not None:
                anims[int(aid)] = asc.attack_events(anim)

        def atk_tags(atk):
            c = full.get(('AtkParam_Pc', atk))
            if c is None or not any((c.get(f) or 0) > 0 for f in asc.DAMAGE):
                return None  # native rows keep native design
            return {c.get(f) for f in asc.SUB}

        for atk, m in asc.missing_tags(anims, behaviour, bullets, d['variation'], atk_tags).items():
            c = full['AtkParam_Pc', atk]
            slot = next((f for f in asc.SUB if not c.get(f)), None)
            if slot is None:
                print('ATTACK_TAG_NO_SLOT', atk, m, flush=True)
                continue
            c[slot] = m['tag']
            row = rows['AtkParam_Pc', atk]
            row['fields'] = [f for f in row['fields'] if f['field'] != slot] + [dict(field=slot, after=m['tag'])]
            tagged.append((atk, m['tag']))
        # 130 melee weapon attack on every damaging direct hit (提升近战攻击力; native slot 5)
        for atk in asc.missing_melee(anims, behaviour, bullets, d['variation'], atk_tags):
            c = full['AtkParam_Pc', atk]
            slot = asc.melee_slot(c)
            if slot is None:
                print('ATTACK_TAG_NO_SLOT', atk, asc.MELEE_TAG, flush=True)
                continue
            c[slot] = asc.MELEE_TAG
            row = rows['AtkParam_Pc', atk]
            row['fields'] = [f for f in row['fields'] if f['field'] != slot] + [dict(field=slot, after=asc.MELEE_TAG)]
            tagged.append((atk, asc.MELEE_TAG))
    print('ATTACK_TAGS', len(tagged), flush=True)


def params(b):
    import portkit as pk
    from plan import reservations
    W = b.work
    D = load(W / 'design.json')
    C = load(W / 'closure-complete.json')
    source = {(r['param'], r['id']): r for r in C['rows']}
    behaviors = load(W / 'behaviors.json')
    sw = b.table('err', 'EquipParamWeapon', ','.join(str(w['source']) for w in b.weapons))
    resident_effects = {v for w in sw.values() for k, v in w['cells'].items()
                        if k.startswith('residentSpEffectId') and v > 0}
    ew, sa, ea, eb = (b.table('er', 'EquipParamWeapon'), b.table('err', 'SwordArtsParam'), b.table('er', 'SwordArtsParam'),
                      b.table('er', 'BehaviorParam_PC'))
    nrw, ncw, nsat, nae, nas = (b.table('nr', t) for t in ('EquipParamWeapon', 'EquipParamCustomWeapon', 'SwordArtsTableParam',
                                                             'AttachEffectParam', 'SwordArtsParam'))
    nr = pk.Regulation('nr', b.effective('regulation.bin'))
    want = collections.defaultdict(set)
    for t, i in source:
        want[t].add(i)
    want['SpEffectParam'].update(AILMENT_NATIVE)
    want['SpEffectParam'].update(int(v) for v in b.cfg.get('ailmentMap', {}).values())
    want['AtkParam_Pc'].add(1)
    want['Bullet'].add(0)
    want['WepAbsorpPosParam'] |= {nrw[w['donor']]['cells']['absorpParamId'] for w in b.weapons}
    want['SpEffectVfxParam'].add(0)
    for t, i in NPC_DONOR.items():
        want[t].add(i)
    want.pop('FinalDamageRateParam', None)
    nr.fetch(want)
    native = {t: {i: r for i in ids if (r := nr.get(t, i))} for t, ids in want.items()}
    save(W / 'native-selected.json', native)
    res = reservations(b)
    alloc = {t: res['private-' + t]['start'] for t in PRIVATE}
    counter, maps, dropped, rowsout, defs, numbers, absorp = collections.Counter(), {}, {}, [], [], [], []
    hit_ladders = {int(sid): steps for sid, steps in load(W / 'weapon-hit-ladders.json').items()} if (W / 'weapon-hit-ladders.json').exists() else {}
    const_ladders = {int(sid): steps for sid, steps in load(W / 'weapon-constant-hit-ladders.json').items()} if (W / 'weapon-constant-hit-ladders.json').exists() else {}
    ladder_members = {sid + off for sid, steps in hit_ladders.items() for off in range(max(steps) + 1)}
    tables = {'EquipParamWeapon': nrw, 'EquipParamCustomWeapon': ncw, 'SwordArtsTableParam': nsat,
              'AttachEffectParam': nae, 'SwordArtsParam': nas}

    def mapping(t, i, tid):
        maps.setdefault(t, {})[str(i)] = tid

    def drop(t, i, why):
        mapping(t, i, -1)
        dropped[f'{t}:{i}'] = why

    def new(t, i):
        if str(i) in maps.get(t, {}):
            return maps[t][str(i)]
        if t == 'SpEffectParam' and i in hit_ladders:
            span = max(hit_ladders[i]) + 1
        elif t == 'SpEffectParam' and i in const_ladders:
            span = max(const_ladders[i]) + 1
        else:
            span = 1
        k = alloc[t] + counter[t]
        counter[t] += span
        if k + span - 1 > res['private-' + t]['range'][1]:
            raise SystemExit(f'私有 {t} 超过 Reserve 区段 {res["private-" + t]["range"]}，调大 reserve.py private_counts')
        if t == 'SpEffectParam' and i in hit_ladders:
            for off in range(span):
                if (t, i + off) in source:
                    mapping(t, i + off, k + off)
        else:
            mapping(t, i, k)
        return k

    full = {}

    def define(t, i, c, donor, name, selector=None):
        full[t, i] = c
        dc = (tables.get(t) or native[t])[donor]['cells']
        fields = [dict(field=k, after=v) for k, v in c.items() if k in dc and dc[k] != v]
        row = dict(table=t, rowId=i, occurrence=0, operation='added', donor=str(b.effective('regulation.bin')),
                   donorRowId=donor, donorOccurrence=0, afterName=name, fields=fields)
        if selector:
            row['selector'] = selector
        rowsout.append(row)
        defs.append(dict(type=t, id=i, physicalPath='regulation.bin', definitionOwner=f'PARAM:{t}:{i}', semanticName=name,
                         consumers=[f'{b.task} complete source closure'], remappable=True))

    def donor(t, i):
        # an ERR-only SpEffect/Vfx ID's NR namesake is unrelated (er_ids below), so it is not the donor either
        if i in native.get(t, {}) and not (t in er_ids and i not in er_ids[t]):
            return i
        if native.get(t):
            return next(iter(native[t]))
        raise ValueError('NR 没有可作 donor 的 ' + t)

    erv = pk.Regulation('er', ER / 'regulation.bin')
    erv.fetch({t: {i for tt, i in source if tt == t} for t in ('SpEffectParam', 'SpEffectVfxParam')})
    er_ids = {t: {i for tt, i in source if tt == t and erv.get(t, i)} for t in ('SpEffectParam', 'SpEffectVfxParam')}
    er_sp = er_ids['SpEffectParam']
    removed = {int(k): why for k, why in b.cfg.get('dropSpEffects', {}).items()}
    for (t, i), r in sorted(source.items()):
        if t in ('EquipParamWeapon', 'SwordArtsParam', 'BehaviorParam_PC'):
            continue
        if t == 'SpEffectParam' and i in removed:
            drop(t, i, 'batch.json dropSpEffects: ' + removed[i])
        elif t in ER_ONLY:
            if i in native.get(t, {}):
                mapping(t, i, i)
            else:
                drop(t, i, 'NR donor supplies the equivalent system field; ER-only table is not migrated')
        elif t == 'SpEffectParam' and i in COMBO_ADDERS and i in native.get(t, {}):
            mapping(t, i, i)
        elif t == 'SpEffectParam' and (6900 <= i < 7000 or i in PERFECT_TIMING):
            drop(t, i, 'ERR perfect-timing acceleration / unavailable author marker removed with its consumers')
        elif t in ('AtkParam_Pc', 'Bullet'):
            new(t, i)
        elif t == 'WepAbsorpPosParam' and i not in native.get(t, {}):
            # the source model's hold/sheath positions NR lacks are copied at the same ID (missing-row/absorp-row,
            # melee-b 1030/1060); param-reservations.json asks Prepare for the IDs
            mapping(t, i, i)
            absorp.append(i)
        elif t in ('SpEffectParam', 'SpEffectVfxParam'):
            # NR's same-ID row is used as is, unless batch.json privateSpEffects keeps the source row (melee-a :
            # 502, NR's 502 is another behavior); params prints NATIVE_DIFFERENT rows whose behavior/state differs.
            # An ID vanilla ER does not have is ERR's own, and NR's row of that number is unrelated
            # (tae-self-speffect-harmful, melee-b ERR 900/902/903 stance effects, NR 900-903 frost buildup).
            # The same holds for effect visuals: ERR's 9015 is a burn, NR's 9015 "Sudden Death" (melee-a ).
            # privateSpEffects also takes SpEffectVfx IDs (melee-a ERR/ER 20006122 ends on FXR 402063, the
            # hammer's catch flash, but NR's 402063 is another effect, a long red shard; the private FXR copy is only
            # reached through a private Vfx row and a private 20001914 pointing at it)
            if i in native.get(t, {}) and i in er_ids[t] and i not in b.cfg.get('privateSpEffects', []):
                mapping(t, i, i)
            else:
                new(t, i)
        elif i in native.get(t, {}):
            mapping(t, i, i)
        else:
            drop(t, i, 'No live consumer after NR adaptation')
    for sid, tid in AILMENT_MAP:
        if ('SpEffectParam', sid) in source and tid in native.get('SpEffectParam', {}):
            mapping('SpEffectParam', sid, tid)
    # batch.json ailmentMap {source hit-slot ailment root: NR ladder root}: the source's same-ID NR row is an ER-scaled
    # leftover no NR weapon hits through (plan.weapon_hit_ladders stops until it is written; ERTE Friede )
    for sid, tid in ((int(k), int(v)) for k, v in b.cfg.get('ailmentMap', {}).items()):
        if tid not in native.get('SpEffectParam', {}):
            raise SystemExit(f'ailmentMap {sid}->{tid}: NR 没有 SpEffectParam {tid}')
        if ('SpEffectParam', sid) in source:
            mapping('SpEffectParam', sid, tid)
    # invocationConditionsStateChange1-3: the row fires only on a character carrying one of those states. A state only
    # removed source rows carry (perfect timing) never comes, so the row is dead; ERR's always-on states are cleared
    # below (ERR_ALWAYS_STATES).
    nr_states = nr.field_values('SpEffectParam', 'stateInfo')
    kept_states, gone_states = set(), set()
    for (t, i), r in source.items():
        if t == 'SpEffectParam':
            (gone_states if maps.get(t, {}).get(str(i), 0) < 0 else kept_states).add(r['cells'].get('stateInfo', 0))
    gone_states -= kept_states | nr_states
    for (t, i), r in sorted(source.items()):
        conds = [r['cells'].get(k, 0) for k in CONDITIONS if r['cells'].get(k, 0) > 0] if t == 'SpEffectParam' else []
        if conds and all(x in gone_states for x in conds) and maps.get(t, {}).get(str(i), -1) >= 0:
            drop(t, i, f'invocation states {conds} are only set by removed source rows')
    edges = collections.defaultdict(list)
    for e in C['edges']:
        t, i = e['from'].rsplit(':', 1)
        tt, ii = e['to'].rsplit(':', 1)
        edges[t, int(i)].append((e['field'], tt, int(ii)))
    import ailment_gates
    ail = pk.RULES['ailmentFields']
    shape = ailment_gates.reference_shape(pk, nr)
    hit = {ii for (t, i), lst in edges.items() if t in ('AtkParam_Pc', 'Bullet', 'EquipParamWeapon')
           for f, tt, ii in lst if tt == 'SpEffectParam' and f.startswith(('spEffectId', 'spEffectBehaviorId'))}
    hit |= ladder_members
    # An ailment row an attack hits with is a full clone of an NR native row of that kind with only the buildup
    # amounts from the source (ailment-shape + source-id-leak, melee-a frost 107442 took NR's tick 502 and
    # changeHpPoint 50 from the shape, then 502 read as a leak of private 502 and 50 was divided by 10). The clone is
    # declared in idmap nativeFieldAuthority so its NR-owned references are not taken for source leaks.
    seeds = {}
    for i in AILMENT_NATIVE:
        r = native['SpEffectParam'].get(i)
        if r and len(ks := ailment_gates.kinds(r['cells'], ail)) == 1 and not ailment_gates.shape_issues(r['cells'], shape, ail) \
                and all(r['cells'].get(f) != 0 for f in nr_default_zero.FIELDS):
            seeds.setdefault(next(iter(ks)), i)
    authority = []
    # a Behavior row that a migrated SpEffect/Bullet points at (behaviorId, not a weapon judge) moves with it, from the
    # top of the task's first behavior block (missing-row, melee-a SpEffect 5185152 -> Behavior 531850 -> Bullet)
    judged, taken = {x['source'] for x in behaviors}, {x['target'] for x in behaviors}
    top = res['behavior-0-1']['range'][1]
    side = []
    for ii in sorted({ii for (t, i), lst in edges.items() if t not in ('BehaviorParam_PC', 'EquipParamWeapon')
                      and maps.get(t, {}).get(str(i), -1) >= 0 for f, tt, ii in lst
                      if tt == 'BehaviorParam_PC' and ii not in judged and ii not in native.get(tt, {})}):
        while top in taken:
            top -= 1
        taken.add(top)
        mapping('BehaviorParam_PC', ii, top)
        side.append((ii, top))
    paired_src = {d['source'] for d in D if sw[d['source']]['cells'].get('isDualBlade')}
    dual_atk = {ii for x in behaviors if dual_judge(x['judge'], x['weapon'] in paired_src)
                for f, tt, ii in edges['BehaviorParam_PC', x['source']] if tt == 'AtkParam_Pc'}
    vanatk = b.table('er', 'AtkParam_Pc')
    ratio_tables, ratio_cache = {}, {}

    def table_ratio(t, k, sid):
        """3A measured ratio of field k: median ERR/NR over same-ID rows with both > 0, in sid's million segment when
        it has 10+ such rows, else over the whole table; 1 when no row shares the field."""
        if t not in ratio_tables:
            ratio_tables[t] = (b.table('err', t), b.table('nr', t))
        if (t, k) not in ratio_cache:
            src_t, nr_t = ratio_tables[t]
            seg = collections.defaultdict(list)
            for i, r in src_t.items():
                sv, nv = r['cells'].get(k) or 0, (nr_t.get(i) or {'cells': {}})['cells'].get(k) or 0
                if sv > 0 and nv > 0:
                    seg[i // 1000000].append(sv / nv)
            ratio_cache[t, k] = seg
        seg = ratio_cache[t, k]
        own = seg.get(sid // 1000000, [])
        pool = own if len(own) >= 10 else [x for v in seg.values() for x in v]
        return statistics.median(pool) if pool else 1
    # An ER-scale source (batch sourceErScale) row ER lacks with no shared-row ratio: its flat element damage rides on
    # the weapon's AR, so it scales by that weapon's NR/source base-attack total (same total the weapon loop below
    # lands on), never /10 (ERR's x10 scale). ERTE Gladius skill eruption fire 700 -> 70 made the skill weaker
    # than the charged heavy; 180/278 -> 453. Poise/stamina fields stay x1.
    er_scale_of = {}
    if b.cfg.get('sourceErScale'):
        ewc = {w['source']: w for w in b.weapons}
        reach = collections.defaultdict(set)
        for d in D:
            w, s_cells, base = ewc[d['source']], sw[d['source']]['cells'], nrw[d['donor']]['cells']
            numeric = (ew.get(d['source']) or sw[d['source']])['cells']
            er_total, nr_total = sum(numeric.get(k, 0) for k in ATTACK_BASE), sum(base.get(k, 0) for k in ATTACK_BASE)
            if w.get('baseAttacks') is not None:
                nr_total = sum(w['baseAttacks'])
            elif w.get('keepErAttack'):
                nr_total = er_total
            elif w.get('rarity', base.get('rarity')) != base.get('rarity'):
                nr_total *= rarity_profile(nrw, base.get('rarity'), w['rarity'], base.get('wepType'))[1]
            scale = nr_total / er_total if er_total > 0 and nr_total > 0 else 1
            todo = [('EquipParamWeapon', d['source'])] + [('BehaviorParam_PC', x['source']) for x in behaviors
                                                          if x['weapon'] == d['source']]
            seen = set()
            while todo:
                node = todo.pop()
                if node in seen:
                    continue
                seen.add(node)
                todo += [(tt, ii) for f, tt, ii in edges[node] if tt != 'EquipParamWeapon']
            for t, i in seen:
                if t == 'AtkParam_Pc':
                    reach[i].add(round(scale, 4))
        er_scale_of = {i: statistics.median(sorted(v)) for i, v in reach.items()}
    ELEMENT_FLAT = ('atkPhys', 'atkMag', 'atkFire', 'atkThun', 'atkDark')
    erreg = pk.Regulation('er', ER / 'regulation.bin')
    erreg.fetch({'SpEffectParam': {i for (t, i) in source if t == 'SpEffectParam'}})
    for (t, sid), s in sorted(source.items()):
        tid = maps.get(t, {}).get(str(sid), -1)
        if tid < 0 or tid == sid or t not in alloc or tid in native.get(t, {}):
            continue  # dropped, same-ID native, or mapped onto another native row (ailment ladders)
        self_ail = set(b.cfg.get('selfAilmentSpEffects', []))
        ks = ailment_gates.kinds(s['cells'], ail) if t == 'SpEffectParam' and (sid in hit or sid in self_ail) else set()
        seed = seeds.get(next(iter(ks))) if len(ks) == 1 else None
        if seed:
            c = copy.deepcopy(native[t][seed]['cells'])
            c.update({k: s['cells'].get(k, 0) for k in ail if k in c})
            if sid in self_ail:
                c['effectTargetSelf'] = 1
                c['effectTargetSelfTarget'] = 1
            define(t, tid, c, seed, f'{b.prefix} {t} source {sid} on NR {seed}')
            authority.append(dict(kind='native-ailment-seed', table=t, targetId=tid, sourceId=sid, donorRowId=seed,
                                  fields=sorted({f for f, _, _ in edges[t, sid] if f in c})))
            continue
        did = donor(t, sid)
        c = copy.deepcopy(native[t][did]['cells'])
        c.update({k: v for k, v in s['cells'].items() if k in c})
        for field, tt, ii in edges[t, sid]:
            if field in c:
                c[field] = maps.get(tt, {}).get(str(ii), ii)
        if t == 'Bullet':
            c.update(NR_BULLET_DAMP_BYTES)
            bov = b.cfg.get('bulletOverrides', {}).get(str(sid))
            if bov:
                c.update({k: v for k, v in bov.items() if k in c})
            if c.get('atkId_Bullet', -1) > 0 and str(c['atkId_Bullet']) in maps.get('AtkParam_Pc', {}):
                c['atkId_Bullet'] = maps['AtkParam_Pc'][str(c['atkId_Bullet'])]
        if t == 'AtkParam_Pc':
            for sk in ('spEffectId0', 'spEffectId1', 'spEffectId2', 'spEffectId3', 'spEffectId4'):
                if c.get(sk, -1) > 0 and str(c[sk]) in maps.get('SpEffectParam', {}):
                    c[sk] = maps['SpEffectParam'][str(c[sk])]
            numeric = vanatk.get(sid)
            if numeric:
                for k, v in numeric['cells'].items():
                    if k in c and damage(k):
                        c[k] = v
                srcname = 'ER same ID'
            else:
                for k, v in list(c.items()):
                    if damage(k) and isinstance(v, (float, int)) and v > 0:
                        ratios = [rr['cells'][k] / native[t][ii]['cells'][k] for (tt, ii), rr in source.items()
                                  if tt == t and k in rr['cells'] and ii in native[t] and native[t][ii]['cells'].get(k, 0) > 0
                                  and rr['cells'][k] > 0]
                        if ratios:
                            c[k] = round(v / statistics.median(ratios))
                        elif b.cfg.get('sourceErScale'):
                            c[k] = round(v * er_scale_of.get(sid, 1)) if k in ELEMENT_FLAT else v
                        else:
                            # 3A's ÷10 is for FP/stamina amounts; ERR damage is on ER's scale (602420000: ERR 24, ER 21),
                            # and ÷10 left ERR-only hits at a tenth (weapon-fixes 堕火横扫 120 -> 12, 娜娜亚 72 -> 7).
                            # Measured ratio per 3A instead: ERR/NR same-ID rows of the field, the million segment
                            # when it has 10+, else the whole table (flat damage ~1.2)
                            c[k] = round(v / table_ratio(t, k, sid))
                srcname = 'ERR-only shared-row median fallback'
            if sid in dual_atk:
                for k in NR_DUAL_CORRECTIONS:
                    if c.get(k):
                        c[k] = round(c[k] * NR_DUAL_RATE)
                srcname += f' x{NR_DUAL_RATE} dual'
            # batch.json atkOverrides {source AtkParam: {field: value}}: a hit's numbers set by hand, before the NR-only
            # gauge fields follow its motion value (weapon-fixes 瞬雷's dash 600000210 was 50 flat lightning,
            # held-L2 chained dashes scale with the weapon instead)
            aov = b.cfg.get('atkOverrides', {}).get(str(sid))
            if aov:
                c.update({k: v for k, v in aov.items() if k in c})
                srcname += ' + atkOverrides'
            numbers.append(dict(table=t, source=sid, target=tid, numericSource=srcname))
            # NR-only columns ER lacks; NR's rule (nr-default-zero): a weapon-scaled
            # hit charges the Ultimate Art gauge by its motion value, a fixed-damage hit by 0.83 x damage; revive = ult
            # the physical motion value when there is one, as the gate caps it (ERTE Friede scythe its magic
            # correction 115-130 is above the physical 105-125, and the max overcharged the gauge)
            mv = c.get('atkPhysCorrection') or max((c.get(k) or 0) for k in nr_default_zero.SCALED)
            ult = mv if mv > 0 else round(0.83 * sum((c.get(k) or 0) for k in nr_default_zero.DAMAGE))
            # an NR same-ID row that deals damage keeps its 0; NR's 0 on a no-damage row does not apply to a damaging
            # copy (melee-b NR 600000010 is a 0-damage row, ERR's same ID a 33 MV hit; nr-only-fields agrees)
            same = native[t][did]['cells'] if did == sid else {}
            same_damage = bool(same) and all((same.get(k) or 0) == (c.get(k) or 0)
                                             for k in nr_default_zero.DAMAGE + nr_default_zero.SCALED)
            # A vanilla-ER same-ID damaging native row owns NR-only gauge fields even
            # when ER uses weapon scaling instead of NR's fixed damage (700000260).
            native_charge_authority = bool(numeric and same) and any(
                (same.get(k) or 0) > 0 for k in nr_default_zero.DAMAGE + nr_default_zero.SCALED)
            if ult > 0:
                for k in nr_default_zero.ATK_FIELDS:
                    if c.get(k) == 0 and (not (same_damage or native_charge_authority) or (not same_damage and same.get(k) == 0)):
                        c[k] = ult
            # NR raised some class moves above ER (ERTE Friede scythe 1900120 ER 105, NR 115 with gauge 115):
            # the gauge stays NR's (nr-only-fields FAIL); the nr-default-zero WARN on it is that decision
        if t == 'SpEffectParam':
            # ERR's custom state labels that are NR engine states become 0 (state-type-collision; melee-b 608)
            if c.get('stateInfo') in NR_NATIVE_STATES and s['cells'].get('stateInfo') == c['stateInfo']:
                c['stateInfo'] = 0
            # an ailment row an attack hits with takes every non-amount field of NR's native rows of that kind
            # (ailment-shape, melee-b ERR bleed 15700009 carried ER duration/icon/replace chain)
            ks = ailment_gates.kinds(c, ail)
            ev = erreg.get(t, sid)
            for k in ('changeHpPoint', 'changeMpPoint', 'changeStaminaPoint', 'changeHpEstusFlaskPoint', 'changeMpEstusFlaskPoint'):
                if k in c and c[k]:
                    # batch sourceErScale: a standalone ER mod keeps ER's FP scale (ERR's is x10; Friede scythe )
                    c[k] = ev['cells'][k] if ev and k in ev['cells'] else c[k] if b.cfg.get('sourceErScale') else round(c[k] / 10)
            # Apply NR-owned non-buildup fields after source numeric normalization.
            # Otherwise the NR sleep template's changeMpPoint=30 becomes 3 again.
            if (sid in hit or sid in self_ail) and len(ks) == 1 and shape.get(next(iter(ks))):
                c.update({k: v for k, v in shape[next(iter(ks))].items() if k in c})
                if sid in self_ail:
                    c['effectTargetSelf'] = 1
                    c['effectTargetSelfTarget'] = 1
            # A zero global rate stops Build (MARKER_SAFETY_GATE_FAILED UNDECLARED_ZERO_GLOBAL_RATE). Zero is rare in
            # both games (<0.3%); one the ER vanilla row has no field for comes from ERR or NR template row 0 and is
            # made neutral (ERR 80000 lifeReductionRate=0, ER 80000 lacks the field)
            for k in ('hpRecoverRate', 'soulRate', 'fallDamageRate', 'lifeReductionRate'):
                if c.get(k) == 0 and not (ev and k in ev['cells']):
                    c[k] = 1
            for k in nr_default_zero.FIELDS:  # NR multipliers ER lacks (nr-default-zero, )
                if c.get(k) == 0 and (did != sid or sid not in er_sp):
                    c[k] = 1
            # a row that ERR fires on every character (one of its conditions is an ERR always-on state) fires
            # unconditionally; other unknown states stay (melee-a ERR2304's 154 waits for 2000, never set in NR)
            if any(c.get(k, 0) in ERR_ALWAYS_STATES for k in CONDITIONS):
                print('CONDITION_CLEARED', sid, [c.get(k) for k in CONDITIONS], flush=True)
                c.update({k: 0 for k in CONDITIONS})
            # batch.json spEffectConditions: a source row waiting on ERR's own ailment labels (600 poison, 606/491 sleep;
            # NR's 600/606 are other states, so it would silently never fire) names NR's states instead (暗针 )
            states = b.cfg.get('spEffectConditions', {}).get(str(sid))
            if states is not None:
                c.update(zip(CONDITIONS, list(states) + [0, 0, 0]))
            ov = b.cfg.get('spEffectOverrides', {}).get(str(sid))
            if ov:
                c.update({k: v for k, v in ov.items() if k in c})
            if sid in resident_effects:
                normalize_weapon_school_effect(c)
        for k in SUBCAT:
            if s['cells'].get(k) in ER_TAG_REMAP and c.get(k) == s['cells'][k]:
                c[k] = ER_TAG_REMAP[c[k]]
            elif s['cells'].get(k) == 121 and c.get(k) == 121:
                c[k] = 128 if k.startswith('magic') else er_roll_or_backstep(sid)
        magic = SUBCAT[5:]
        if any(s['cells'].get(k) == 121 for k in magic):  # an ER backstep/roll boost covers NR roll and backstep
            free = [k for k in magic if c.get(k) == 0]
            if free and 129 not in [c.get(k) for k in magic]:
                c[free[0]] = 129
        if t == 'AtkParam_Pc' and did == sid and c.get('subCategory5') and c.get('subCategory5') == native[t][did]['cells'].get('subCategory5'):
            for k in SUBCAT[:4]:
                if c.get(k) == c['subCategory5']:
                    c[k] = 0
        tags = [k for k in SUBCAT if c.get(k)]
        for j, k in enumerate(tags):  # a remap can land on a tag the row already has
            if c[k] in [c[x] for x in tags[:j]]:
                c[k] = 0
        if t == 'AtkParam_Pc' and 'unknown_5d' in c:
            # (+0x1CB bit0): native AtkParam_Pc rows have unknown_5d (Regulation-CLI unknown_9) = 1
            # so weapon-category attack relics apply to ported weapons.
            c['unknown_5d'] = 1
        define(t, tid, c, did, f'{b.prefix} {t} source {sid}')
        if t == 'SpEffectParam' and sid in const_ladders:
            for off in range(1, max(const_ladders[sid]) + 1):
                define(t, tid + off, copy.deepcopy(c), did, f'{b.prefix} {t} source {sid} +{off}')
    for i in absorp:
        did = donor('WepAbsorpPosParam', i)
        c = copy.deepcopy(native['WepAbsorpPosParam'][did]['cells'])
        c.update({k: v for k, v in source['WepAbsorpPosParam', i]['cells'].items() if k in c})
        # batch.json absorpOverrides {source absorp row: {field: value}}: a source row naming character dummies NR's
        # c0000 lacks (weapon-fixes ERR 482 holds 喟叹头颅 on ER DLC dummies 423/424, absent from NR's c0000.flver,
        # so the skull stayed where it spawned) uses NR's nearest dummies on the same bones instead
        c.update({k: v for k, v in b.cfg.get('absorpOverrides', {}).get(str(i), {}).items() if k in c})
        define('WepAbsorpPosParam', i, c, did, f'{b.prefix} WepAbsorpPosParam source {i}')
    param_res = [dict(requestId=f'absorp-{i}', type='WepAbsorpPosParam', id=i, physicalPath='regulation.bin', action='reserve') for i in absorp]
    native_vars = {d['variation'] for d in D if d.get('noPrivateTae')}
    for x in behaviors:
        sid, tid = x['source'], x['target']
        did = donor('BehaviorParam_PC', sid)
        c = copy.deepcopy(native['BehaviorParam_PC'][did]['cells'])
        c.update({k: v for k, v in x['cells'].items() if k in c})
        c['variationId'] = tid // 1000 % 100000
        # ERR's stamina is x10; an ER-scale source (batch sourceErScale, ERTE) keeps its own (ERTE Dancer 12 -> 1)
        c['stamina'] = eb[sid]['cells']['stamina'] if sid in eb else x['cells']['stamina'] if b.cfg.get('sourceErScale')             else round(x['cells']['stamina'] / 10)
        tt = {0: 'AtkParam_Pc', 1: 'Bullet', 2: 'SpEffectParam'}.get(c['refType'])
        if tt:
            c['refId'] = maps.get(tt, {}).get(str(c['refId']), c['refId'])
        define('BehaviorParam_PC', tid, c, did, f"{b.prefix} {x['weapon']} Judge {x['judge']}")
        if (sid // 1000 % 100000) not in native_vars:
            maps.setdefault('BehaviorParam_PC', {}).setdefault(str(sid), tid)
        elif sid in native.get('BehaviorParam_PC', {}):
            maps.setdefault('BehaviorParam_PC', {}).setdefault(str(sid), sid)
    for sid, tid in side:
        did = donor('BehaviorParam_PC', sid)
        c = copy.deepcopy(native['BehaviorParam_PC'][did]['cells'])
        c.update({k: v for k, v in source['BehaviorParam_PC', sid]['cells'].items() if k in c})
        c['stamina'] = eb[sid]['cells']['stamina'] if sid in eb else c.get('stamina', 0) if b.cfg.get('sourceErScale')             else round(c.get('stamina', 0) / 10)
        for field, tt, ii in edges['BehaviorParam_PC', sid]:
            if field in c:
                c[field] = maps.get(tt, {}).get(str(ii), ii)
        define('BehaviorParam_PC', tid, c, did, f'{b.prefix} Behavior source {sid}')
    # Charged-attack affix triggers: BehaviorParam_PC 900000000+V*1000+off
    # copied from the frozen base's carrier tier (190856046->V100, 190856051->V204, 190856052->V404; fallback V803).
    CHARGED_OFFSETS = (0, 5, 10, 15, 20, 30, 35, 50, 55, 60, 65, 70, 71, 72, 80, 85)
    charged_donors = {900000000 + dv * 1000 + off for dv in (100, 204, 404, 803) for off in CHARGED_OFFSETS}
    nr.fetch({'BehaviorParam_PC': charged_donors})
    for cid in charged_donors:
        if (r := nr.get('BehaviorParam_PC', cid)):
            native.setdefault('BehaviorParam_PC', {})[cid] = r
    tier_by_ref = {190856046: 100, 190856051: 204, 190856052: 404}
    nr_beh9 = {r['id']: r['cells']['refId'] for r in nr.column('BehaviorParam_PC', ['refId']) if 900000000 <= r['id'] < 1000000000 and r['id'] % 1000 == 80}
    wtype_tiers = collections.defaultdict(collections.Counter)
    for wid, r in nrw.items():
        if wid % 10000 == 0 and wid < 50000000:
            ref80 = nr_beh9.get(900000000 + r['cells'].get('behaviorVariationId', -1) * 1000 + 80)
            if ref80 in tier_by_ref:
                wtype_tiers[r['cells']['wepType']][tier_by_ref[ref80]] += 1
    charged_added = 0
    for d in D:
        if d.get('noPrivateTae'):
            continue  # NR's own variation already has its rows
        wt = nrw[d['donor']]['cells']['wepType']
        dv = wtype_tiers[wt].most_common(1)[0][0] if wtype_tiers.get(wt) else 204
        for off in CHARGED_OFFSETS:
            tid = 900000000 + d['variation'] * 1000 + off
            did = 900000000 + dv * 1000 + off
            if did not in native['BehaviorParam_PC']:
                did = 900803000 + off
            c = copy.deepcopy(native['BehaviorParam_PC'][did]['cells'])
            c['variationId'] = d['variation']
            define('BehaviorParam_PC', tid, c, did, f"{b.prefix} {d['target']} ChargedAffix {9000 + off}")
            charged_added += 1
    print('CHARGED_AFFIX_BEHAVIOR_ROWS', charged_added, flush=True)
    # Guardian charged guard-counter judges [185, 186, 385, 386] (a271/a687 030710/032710): ER/ERR lack these rows;
    # copy from each weapon's NR donor base variation (dv // 100 * 100, fallback dv) changing only variationId.
    COUNTER_JUDGES = (185, 186, 385, 386)
    counter_want = set()
    for d in D:
        dv = nrw[d['donor']]['cells']['behaviorVariationId']
        for v in (dv // 100 * 100, dv):
            for j in COUNTER_JUDGES:
                counter_want.add(100000000 + v * 1000 + j)
    nr.fetch({'BehaviorParam_PC': counter_want})
    for cid in counter_want:
        if (r := nr.get('BehaviorParam_PC', cid)):
            native.setdefault('BehaviorParam_PC', {})[cid] = r
    counter_added = 0
    for d in D:
        if d.get('noPrivateTae'):
            continue
        dv = nrw[d['donor']]['cells']['behaviorVariationId']
        bv = dv // 100 * 100
        for j in COUNTER_JUDGES:
            tid = 100000000 + d['variation'] * 1000 + j
            if ('BehaviorParam_PC', tid) in full:
                continue
            did = next((100000000 + v * 1000 + j for v in (bv, dv) if (100000000 + v * 1000 + j) in native['BehaviorParam_PC']), None)
            if did is None:
                continue
            c = copy.deepcopy(native['BehaviorParam_PC'][did]['cells'])
            c['variationId'] = d['variation']
            define('BehaviorParam_PC', tid, c, did, f"{b.prefix} {d['target']} CounterJudge {j}")
            counter_added += 1
    print('COUNTER_JUDGE_BEHAVIOR_ROWS', counter_added, flush=True)
    # A side behavior whose source also has an NPC BehaviorParam row is run by the character the SpEffect sits on; on an
    # enemy the game reads BehaviorParam and AtkParam_Npc, not the PC tables (melee-a 花蕾刀's on-hit butterfly
    # burst 5185152 -> 531850 never fired). The NPC twins take the PC rows' IDs on NR's own target-hosted rows
    # (NPC_DONOR); their attacks keep the source's targeting (the host's allies) and the PC copy's numbers, or the
    # batch.json npcAttacks values ({source atk id: fields}, NR reference: Nebula's 65 magic, isAddBaseAtk 1).
    srcreg = pk.Regulation('er', ERR / 'regulation.bin')
    srcreg.fetch({'BehaviorParam': {sid for sid, _ in side}})
    npc_atk = {int(k): v for k, v in b.cfg.get('npcAttacks', {}).items()}
    for sid, tid in side:
        nb = srcreg.get('BehaviorParam', sid)
        pc = source['BehaviorParam_PC', sid]['cells']
        # a twin launches the same thing; low IDs exist in both tables unrelated (ERR 2102/2115 NPC rows are other moves)
        if not nb or (nb['cells'].get('refType'), nb['cells'].get('refId')) != (pc.get('refType'), pc.get('refId')):
            continue
        c = copy.deepcopy(native['BehaviorParam'][NPC_DONOR['BehaviorParam']]['cells'])
        c.update({k: v for k, v in nb['cells'].items() if k in c and k != 'category'})
        c['refId'] = full['BehaviorParam_PC', tid]['refId']
        define('BehaviorParam', tid, c, NPC_DONOR['BehaviorParam'], f'{b.prefix} NPC Behavior source {sid}')
        mapping('BehaviorParam', sid, tid)
        param_res.append(dict(requestId=f'npc-behavior-{tid}', type='BehaviorParam', id=tid, physicalPath='regulation.bin', action='reserve'))
        bullets, todo = set(), [nb['cells']['refId']] if nb['cells'].get('refType') == 1 else []
        while todo:
            i = todo.pop()
            if i in bullets:
                continue
            bullets.add(i)
            todo += [ii for f, tt, ii in edges['Bullet', i] if tt == 'Bullet']
        atks = sorted({ii for i in bullets for f, tt, ii in edges['Bullet', i] if tt == 'AtkParam_Pc'})
        srcreg.fetch({'AtkParam_Npc': set(atks)})
        for a in atks:
            aid = maps['AtkParam_Pc'].get(str(a), -1)
            if ('AtkParam_Pc', aid) not in full or ('AtkParam_Npc', aid) in full:  # 2102/2115 share source atk 50
                continue
            c = copy.deepcopy(native['AtkParam_Npc'][NPC_DONOR['AtkParam_Npc']]['cells'])
            c.update({k: v for k, v in full['AtkParam_Pc', aid].items() if k in c})
            src_npc = (srcreg.get('AtkParam_Npc', a) or source['AtkParam_Pc', a])['cells']
            c.update({k: src_npc[k] for k in ('opposeTarget', 'friendlyTarget', 'selfTarget') if k in src_npc})
            c.update(npc_atk.get(a, {}))
            define('AtkParam_Npc', aid, c, NPC_DONOR['AtkParam_Npc'], f'{b.prefix} NPC AtkParam source {a}')
            mapping('AtkParam_Npc', a, aid)
            param_res.append(dict(requestId=f'npc-atk-{aid}', type='AtkParam_Npc', id=aid, physicalPath='regulation.bin', action='reserve'))
    for (t, i) in source:
        if t == 'BehaviorParam_PC' and str(i) not in maps.get(t, {}):
            if i in native.get(t, {}):
                mapping(t, i, i)
            else:
                drop(t, i, 'Unused source behavior outside the retained physical action routes')
    cfg = {w['source']: w for w in b.weapons}
    stamina_ratios = {}
    for d in D:
        sid, wid, did = d['source'], d['target'], d['donor']
        w = cfg[sid]
        s, base = sw[sid]['cells'], nrw[did]['cells']
        numeric = (ew.get(sid) or sw[sid])['cells']
        c = copy.deepcopy(base)
        for k in IDENTITY:
            # weaponCategory / wepSeIdOffset / collision types follow the donor (donor-overlay, melee-b )
            if k in c and k in s and (weapon_nr.SOURCE_IDENTITY.search(k) or weapon_nr.SOURCE_NUMBERS.search(k)):
                if k in ('postureControlId_Right', 'postureControlId_Left') and not s[k] and base.get(k):
                    continue
                c[k] = s[k]
        for k, v in s.items():
            if k.startswith(('traceSfxId', 'traceDmyId', 'residentSfxId_', 'residentSfx_DmyId_')) and k in c:
                c[k] = v
        if w.get('iconSource'):  # another mod's picture of this weapon (text.py iconSource)
            c['iconId'] = int(w['iconSource']['id'])
        # staminaConsumptionRate stays the donor's: NR keeps ER's Behavior stamina and sets the rate of every weapon
        # to 1 (696 base weapons; ER 黄金戟 1.15, NR 1), so ER's rate made a port cost more than NR's own class
        # (nr-system WARN, melee-a cost check); an explicit rate goes in cost-overrides
        for k in ATTACK_BASE + ['attackBaseStamina']:
            if k in c and k in numeric:
                c[k] = numeric[k]
        # a weapon ER lacks (ERTE Friede scythe ): its stamina is the source's / the measured source/NR ratio of
        # the weapons both share, the same pk.cost_ratio the cost gate applies (46 at 0.809 -> 57)
        if sid not in ew and c.get('attackBaseStamina', 0) > 0:
            r, _ = pk.cost_ratio(pk.Regulation('er', ERR / 'regulation.bin'), nr, 'EquipParamWeapon', 'attackBaseStamina',
                                 sid, stamina_ratios)
            c['attackBaseStamina'] = round(c['attackBaseStamina'] / r) if r else round(c['attackBaseStamina'] / 10)
        # ER base attack is 1.4-1.9x NR's class: keep ER's split, take the donor's total (attack-level gate; melee5)
        er_total, nr_total = sum(numeric.get(k, 0) for k in ATTACK_BASE), sum(base.get(k, 0) for k in ATTACK_BASE)
        if er_total > 0 and nr_total > 0 and not w.get('keepErAttack'):
            for k in ATTACK_BASE:
                c[k] = round(numeric.get(k, 0) * nr_total / er_total)
        # a port above its donor's rarity (melee-a 花蕾刀 gold on a purple donor, NR has no gold halberd) takes the
        # fields NR's base weapons keep uniform per rarity and NR's base-attack step between the two rarities
        rarity = w.get('rarity', base.get('rarity'))
        if rarity != base.get('rarity'):
            uniform, step = rarity_profile(nrw, base.get('rarity'), rarity, base.get('wepType'))
            c.update(uniform)
            if not w.get('keepErAttack'):
                for k in ATTACK_BASE:
                    c[k] = round(c[k] * step)
            print('RARITY_STEP', w['name'], base.get('rarity'), '->', rarity, round(step, 3), uniform, flush=True)
        # Explicit final attacks are applied after the donor/rarity normalization, never scaled again.
        if w.get('baseAttacks') is not None:
            if len(w['baseAttacks']) != len(ATTACK_BASE):
                raise ValueError('baseAttacks must contain physics/magic/fire/thunder/holy')
            c.update(zip(ATTACK_BASE, w['baseAttacks']))
        if w.get('guard'):
            c.update(w['guard'])
        # live stats come from the source's own AttackElementCorrect (scaling-live-stats checks against ERR)
        scaling = w.get('scaling') or default_scaling(pk, s, base, c.get('wepType'))
        if not scaling:
            raise SystemExit(f"{w['name']}：算不出 NR 补正模板，在 batch.json 写 scaling [力,技,智,信,感]")
        d['scaling'] = scaling
        for k, v in zip(SCALING, scaling):
            c[k] = v
        sat_id = base['swordArtsTableId'] if w.get('donorArtPool') else wid
        if d.get('noPrivateTae'):
            c.update(swordArtsParamId=d['targetArt'], swordArtsTableId=sat_id, rarity=rarity)
        else:
            c.update(behaviorVariationId=d['variation'], spAtkcategory=d['group'], swordArtsParamId=d['targetArt'],
                     swordArtsTableId=sat_id, rarity=rarity)
        hero_res = [(int(k.rsplit('-', 1)[1]), x) for k, x in res.items() if k.startswith(f"behavior-{d['slot'] - 1}-hero-")]
        if hero_res:
            d['heroVariation'] = dict(native=c['heroBehaviorVariationID'], private=hero_res[0][1]['start'] // 1000 % 100000,
                                      families=sorted(f for f, _ in hero_res))
            c['heroBehaviorVariationID'] = d['heroVariation']['private']
        c['throwAtkRate'] = weapon_nr.NR_REQUIRED_LEVEL.get(c['rarity'], base.get('throwAtkRate'))  # NR 必需等级 (required-level)
        for k in list(c):
            if k.startswith('originEquipWep'):
                c[k] = wid if base[k] >= 0 else -1
            if k.startswith('spEffectMsgId'):
                c[k] = -1
        for k in ('residentSpEffectId', 'residentSpEffectId1', 'residentSpEffectId2', 'spEffectBehaviorId0',
                  'spEffectBehaviorId1', 'spEffectBehaviorId2'):
            if k in c:
                c[k] = maps.get('SpEffectParam', {}).get(str(s.get(k, -1)), -1)
        # Preserve NR native [Torch] Passive (415) on torches when ERR's class marker (5240050) is dropped
        if c.get('wepType') == 87 and base.get('residentSpEffectId') == 415 and c.get('residentSpEffectId', -1) < 0:
            c['residentSpEffectId'] = 415
        # A native moveset with its own art (CER bows) takes the donor's resident effects too: CER's were its own system.
        # noPrivateTae ports (NR moves and art, ERR shields ) keep the source's, which are real ERR effects.
        own_effects = d.get('noPrivateTae')
        if w.get('nativeMoveset'):
            for k in ('wepType', 'wepmotionCategory', 'spAtkcategory', 'behaviorVariationId',
                      *(() if own_effects else ('residentSpEffectId', 'residentSpEffectId1', 'residentSpEffectId2',
                                                'spEffectBehaviorId0', 'spEffectBehaviorId1', 'spEffectBehaviorId2')),
                      'attackElementCorrectId', 'bowDistRate'):
                if k in base:
                    c[k] = base[k]
            if not own_effects:
                c['attachEffectId'] = -1
        inherent = [c.get(k, -1) for k in ('residentSpEffectId', 'residentSpEffectId1', 'residentSpEffectId2')]
        intrinsic = w.get('intrinsic')
        # stateInfo markers without an icon (ERR weapon-class tags such as 5120000/5060000) are kept but shown nowhere
        shown = [k for k in ('residentSpEffectId', 'residentSpEffectId1', 'residentSpEffectId2') if s.get(k, -1) > 0
                 and maps.get('SpEffectParam', {}).get(str(s[k]), -1) >= 0 and not (source.get(('SpEffectParam', s[k]), {}).get('cells', {}).get('stateInfo', 0) > 0
                          and source.get(('SpEffectParam', s[k]), {}).get('cells', {}).get('iconId', -1) <= 0)]
        if intrinsic is None and shown and (own_effects or not w.get('nativeMoveset')):
            raise SystemExit(f"{w['name']} 有常驻效果 {inherent}：在 batch.json 写 intrinsic {{name, info}}（短名＋一句说明）")
        if intrinsic is None and d.get('counterBullet'):
            raise SystemExit(f"{w['name']} 的专属防御反击会放子弹：在 batch.json 写 intrinsic {{name, info}} 说明它")
        if intrinsic:
            aid = alloc['AttachEffectParam'] + d['slot'] - 1
            c['attachEffectId'] = aid
            d['intrinsic'] = dict(id=aid, name=intrinsic['name'], info=intrinsic['info'], effects=inherent)
            ae = copy.deepcopy(nae[INTRINSIC_TEMPLATE]['cells'])
            ae.update(attachTextId=aid, isNumericEffect=0)
            define('AttachEffectParam', aid, ae, INTRINSIC_TEMPLATE, intrinsic['name'])
        if w.get('fields'):
            c.update(w['fields'])
        woff, coff = donor_offsets(b, did, rarity)
        variants = {0: c}
        fixed_fields = set(w.get('fields') or ())
        for off in [o for o in woff if o]:
            donorid = did + off if did + off in nrw else did
            dv = nrw[donorid]['cells']
            vc = copy.deepcopy(c)
            for k, v in dv.items():
                # a variant of another rarity keeps NR's upgrade chain even when the main row's is the same number
                # (melee-catalyst rarity-0 16041000 uses purple 300 like 16040000; the port's 4950 chain is purple-only)
                if k == 'reinforceTypeId' and k in fixed_fields and dv.get('rarity') != base.get('rarity'):
                    vc[k] = v
                elif base[k] != v and not k.startswith(('attackBase', 'spEffectBehaviorId', 'originEquipWep')) and k not in IDENTITY \
                        and k not in fixed_fields \
                        and k not in ('attachEffectId', 'swordArtsParamId', 'swordArtsTableId', 'spAtkcategory', 'behaviorVariationId'):
                    vc[k] = v
            elem = next((k for k in ATTACK_BASE[1:] if dv[k] > base[k]), None)
            if elem:
                vc['attackBasePhysics'] = c['attackBasePhysics'] // 2
                vc[elem] += c['attackBasePhysics'] - vc['attackBasePhysics']
            slots = ['spEffectBehaviorId0', 'spEffectBehaviorId1', 'spEffectBehaviorId2']
            for k in slots:
                v = dv[k]
                if v > 0 and v != base[k] and v not in [vc[x] for x in slots]:
                    empty = next((x for x in slots if vc[x] <= 0), None)
                    if empty:
                        vc[empty] = v
            variants[off] = vc
        # batch.json weapons[].castCurve (melee catalysts): the spell panel curve. correctType_Magic also
        # scales the melee magic AR, so only rows without base magic damage take it (magic affinities keep theirs)
        if w.get('castCurve') is not None:
            for vc in variants.values():
                if vc['attackBaseMagic'] == 0:
                    vc['correctType_Magic'] = int(w['castCurve'])
        for off, vc in variants.items():
            define('EquipParamWeapon', wid + off, vc, did + off if did + off in nrw else did, d['name'])
        mapping('EquipParamWeapon', sid, wid)
        for off in coff:
            # A carrier the donor lacks, or every carrier of a weapon stepped to another rarity, comes from a base weapon
            # of that rarity, same wepType first: the carriers' ailment tables are tiered by rarity (melee-a gold
            # 花蕾刀 on purple 18080060/70 failed buildup-in-intrinsic for 8110202/8110402).
            peers = sorted((nrw[t]['cells'].get('wepType') != c['wepType'], t) for t in nrw
                           if t % 10000 == 0 and t + off in ncw and ncw[t + off]['cells'].get('targetWeaponId') == t
                           and nrw[t]['cells'].get('rarity') == rarity)
            src_cw = did + off if did + off in ncw and nrw[did]['cells'].get('rarity') == rarity else peers[0][1] + off
            cc = copy.deepcopy(ncw[src_cw]['cells'])
            if w.get('donorArtPool'):
                cc.update(targetWeaponId=wid)
            else:
                cc.update(targetWeaponId=wid, swordArtsTableId=wid)
            if w.get('carrierFields'):
                cc.update(w['carrierFields'])
            define('EquipParamCustomWeapon', wid + off, cc, src_cw, d['name'] + ' carrier')
        # NR's own row of the source art (if any) is the base, so fields ER lacks keep NR's values (nr-only-fields,
        # melee-b art 700 took sortGroupId/sparringGroundsWeaponId/isStartSkill_* from template 101).
        # Skip NR's same-ID row when it is an unrelated art (different swordArtsType, e.g. ERR 1057 vs NR 1057).
        same_art_row = d['sourceArt'] in nas and nas[d['sourceArt']]['cells'].get('swordArtsType') == sa[d['sourceArt']]['cells'].get('swordArtsTypeNew')
        art_base = d['sourceArt'] if same_art_row else ART_TEMPLATE
        if d.get('nrArt'):  # plan.py nrArt: NR's own row
            native.setdefault('SwordArtsParam', {})[d['sourceArt']] = nas[d['sourceArt']]
        else:
            ac = copy.deepcopy(nas[art_base]['cells'])
            ac.update({k: v for k, v in sa[d['sourceArt']]['cells'].items() if k in ac})
            # the art's caption/info come from textId, which text.py writes as the private row; set it here too, since a
            # later fxr rerun rebuilds param-rows-final.json from this file (Friede scythe the caption read art 130's)
            ac.update(swordArtsType=d['artType'], iconId=s['iconId'], textId=d['targetArt'])
            if art_base == ART_TEMPLATE:  # training 'arts' menu hands out this weapon; 101's is the Rapier
                ac['sparringGroundsWeaponId'] = wid
            for k in ('useMagicPoint_L1', 'useMagicPoint_L2', 'useMagicPoint_R1', 'useMagicPoint_R2'):
                if d['sourceArt'] in ea:
                    ac[k] = ea[d['sourceArt']]['cells'][k]
                elif ac[k] > 0 and b.cfg.get('sourceErScale'):
                    # an art ER lacks on an ER-scale source: the median source/NR ratio of the arts both share, as the
                    # cost gate measures it (ERTE Friede stance R1 15 / R2 60 at ratio 2)
                    shared = [s['cells'][k] / nas[i]['cells'][k] for i, s in sa.items()
                              if i in nas and s['cells'].get(k, 0) > 0 and nas[i]['cells'].get(k, 0) > 0]
                    if len(shared) >= 10:
                        ac[k] = round(ac[k] / statistics.median(shared))
                elif ac[k] > 0:
                    ac[k] = round(ac[k] / 24.5)
            define('SwordArtsParam', d['targetArt'], ac, art_base, d['name'] + ' default art')
        mapping('SwordArtsParam', d['sourceArt'], d['targetArt'])
        if not w.get('donorArtPool'):
            leaf = copy.deepcopy(nsat[ART_TEMPLATE]['cells'])
            leaf['swordArtsId'] = d['targetArt']
            define('SwordArtsTableParam', wid, leaf, ART_TEMPLATE, d['name'] + ' art table')
    # batch.json reinforceRows / calcCorrectRows: private rows copied from an NR donor row (calcCorrectRows: castCurve's
    # own curve, melee catalysts )
    for key, table in (('reinforceRows', 'ReinforceParamWeapon'), ('calcCorrectRows', 'CalcCorrectGraph')):
        if not b.cfg.get(key):
            continue
        ntab = b.table('nr', table)
        for rr in b.cfg[key]:
            did_r = int(rr['donor'])
            native.setdefault(table, {})[did_r] = ntab[did_r]
            rc = copy.deepcopy(ntab[did_r]['cells'])
            unknown = set(rr.get('fields') or {}) - set(rc)
            if unknown:
                raise SystemExit(f"{key} {rr['id']} 的字段 {sorted(unknown)} 不在 {table}")
            rc.update(rr.get('fields') or {})
            define(table, int(rr['id']), rc, did_r, rr.get('note', f"{b.prefix} {table} {rr['id']}"))
    # private hero variation (reserve.py hero_variation): every row of the donor's, so the class's hero resolves the
    # same judges to the same attacks as on NR's own weapons; trail.reach and artDamage below change these copies too
    hero = collections.defaultdict(dict)
    for d in D:
        hv = d.get('heroVariation')
        if not hv:
            continue
        want = {f * 100000000 + hv['native'] * 1000 + j for f in hv['families'] for j in range(1000)}
        nr.fetch({'BehaviorParam_PC': want})
        for sid in sorted(want):
            r = nr.get('BehaviorParam_PC', sid)
            if r is None:
                continue
            native.setdefault('BehaviorParam_PC', {})[sid] = r
            fam, j = sid // 100000000, sid % 1000
            tid = fam * 100000000 + hv['private'] * 1000 + j
            define('BehaviorParam_PC', tid, dict(copy.deepcopy(r['cells']), variationId=hv['private']), sid,
                   f"{b.prefix} {d['name']} hero judge {fam}:{j}")
            hero[d['target']][j if fam == 1 else fam * 1000 + j] = tid
        print('HERO_VARIATION', d['name'], hv, len(hero[d['target']]), flush=True)
    # batch.json weapon pathBullets (melee-a 花蕾圣女的庇佑: rot butterflies along heavy and counter swings):
    # private rows built on NR native donors or on this batch's private copy of a source row ("source"); "@key" names
    # another row of the list; a private judge's behavior;
    # actions.py adds the Type2 events along the weapon's own attack windows, so the hits scale with the weapon
    for d in D:
        pb = cfg[d['source']].get('pathBullets')
        if not pb:
            continue
        ids = {}
        for r in pb['rows']:
            t = r['table']
            ids[r['key']] = (t, alloc[t] + counter[t])
            counter[t] += 1
            if ids[r['key']][1] > res['private-' + t]['range'][1]:
                raise SystemExit(f'私有 {t} 超过 Reserve 区段')
            if 'source' not in r:
                nr.fetch({t: {r['donor']}})
                native.setdefault(t, {})[r['donor']] = nr.get(t, r['donor'])
        ref = lambda v: ids[v[1:]][1] if isinstance(v, str) and v.startswith('@') else v
        for r in pb['rows']:
            t, k = ids[r['key']]
            if 'source' in r:
                # "source": a closure row of this batch (the art's own butterflies, matching the skill), copied
                # from its private row with that row's NR donor
                pid = maps.get(t, {}).get(str(r['source']))
                if not pid or (t, pid) not in full:
                    raise SystemExit(f"pathBullets {r['key']} 的源行 {t} {r['source']} 不在本批私有行里")
                r = dict(r, donor=next(x['donorRowId'] for x in rowsout if x['table'] == t and x['rowId'] == pid))
                c = copy.deepcopy(full[t, pid])
            else:
                c = copy.deepcopy(native[t][r['donor']]['cells'])
            unknown = set(r['fields']) - set(c)
            if unknown:
                raise SystemExit(f"pathBullets {r['key']} 的字段 {sorted(unknown)} 不在 {t}")
            c.update({f: ref(v) for f, v in r['fields'].items()})
            define(t, k, c, r['donor'], f"{b.prefix} {d['name']} {r['key']}")
        bid = 100000000 + d['variation'] * 1000 + pb['judge']
        if ('BehaviorParam_PC', bid) in full:
            raise SystemExit(f"pathBullets judge {pb['judge']} 已被 {d['name']} 的源动作使用")
        if pb['judge'] in hero[d['target']]:
            raise SystemExit(f"pathBullets judge {pb['judge']} 在 {d['name']} 的英雄变体里有原生行，那个英雄放不出")
        did = donor('BehaviorParam_PC', bid)
        c = copy.deepcopy(native['BehaviorParam_PC'][did]['cells'])
        c.update(variationId=d['variation'], behaviorJudgeId=pb['judge'], refType=1, refId=ref(pb['bullet']), stamina=0, category=1)
        define('BehaviorParam_PC', bid, c, did, f"{b.prefix} {d['name']} path bullets")
        d['pathBullets'] = dict(pb, behavior=bid, ids={k: v[1] for k, v in ids.items()})
    # batch.json nrActions (Guardian's charged guard counter a271): NR's own clips fire NR judges
    # (185/186/385/386) the ported variation lacks, so those rows come from the donor weapon's NR variation
    from actions import nr_action_rows
    nr_rows, nr_judged = {}, collections.defaultdict(dict)
    for d in D:
        nr_rows[d['target']] = rows = nr_action_rows(b, d)
        have = {x['judge'] for x in behaviors if x['weapon'] == d['source']}
        want_j = {e['Parameters']['BehaviorJudgeID'] for r in rows.values() for e in r['Events']
                  if e['Type'] == 1 and 0 <= e['Parameters'].get('BehaviorJudgeID', -1) < 1000} - have
        dv = nrw[d['donor']]['cells']['behaviorVariationId']
        nr.fetch({'BehaviorParam_PC': {100000000 + dv * 1000 + j for j in want_j}})
        for j in sorted(want_j):
            sid, tid = 100000000 + dv * 1000 + j, 100000000 + d['variation'] * 1000 + j
            r = nr.get('BehaviorParam_PC', sid)
            if r is None:
                raise SystemExit(f"{d['name']} 的 NR 动作要 judge {j}，donor 变体 {dv} 也没有")
            native.setdefault('BehaviorParam_PC', {})[sid] = r
            define('BehaviorParam_PC', tid, dict(copy.deepcopy(r['cells']), variationId=d['variation']), sid,
                   f"{b.prefix} {d['name']} NR judge {j}")
            nr_judged[d['target']][j] = tid
        if want_j:
            print('NR_JUDGES', d['name'], dv, sorted(want_j), flush=True)
    # pathBullets trail.reach: the weapon's own attacks of
    # those clips reach as far as the light; an NR judge's native attack gets a private copy first. A number widens
    # every hit radius; {"from": 110, "dummy": 172, "radius": 1.0, "scaledDummy": 172, "scaledRadius": 0.6} adds a capsule from `from` to the light's edge (scaled* for the trail.scaled clips)
    events = load(W / 'events.json')
    import re

    def clip(d, aid, a):
        return nr_rows[d['target']].get(int(aid)) if a.get('nr') else \
            next((x for x in events.get(str(a['eventGroup']), []) if x['ID'] == a['eventAction']), None)

    for d in D:
        pb = d.get('pathBullets') or {}
        reach = (pb.get('trail') or {}).get('reach')
        if not reach:
            continue
        rows_by = {(r['table'], r['rowId']): r for r in rowsout}
        target = {x['judge']: x['target'] for x in behaviors if x['weapon'] == d['source']}
        target.update(nr_judged[d['target']])
        sc = pb['trail'].get('scaled') or {}
        atks, copies = collections.defaultdict(set), {}
        for aid, a in d['actions'].items():
            anim = clip(d, aid, a)
            name = (anim or {}).get('AnimFileName') or ''
            if not anim or not re.search(pb['clips'], name) or (pb.get('exclude') and re.search(pb['exclude'], name)):
                continue
            small = bool(sc and re.search(sc['clips'], name))
            for e in anim['Events']:
                ok = e['Type'] == 1 and (e['Parameters'].get('AttackType', 0) not in (62, 64) or a.get('nr'))
                j = e['Parameters'].get('BehaviorJudgeID', -1) if ok else -1
                # the weapon's variation for every hero, the private hero variation for the class's hero
                for bid in (target.get(j), hero[d['target']].get(j)):
                    bc = full.get(('BehaviorParam_PC', bid))
                    if not bc or bc.get('refType') != 0:
                        continue
                    if ('AtkParam_Pc', bc['refId']) not in full:
                        nid = bc['refId']
                        if nid not in copies:
                            k = copies[nid] = alloc['AtkParam_Pc'] + counter['AtkParam_Pc']
                            counter['AtkParam_Pc'] += 1
                            if k > res['private-AtkParam_Pc']['range'][1]:
                                raise SystemExit('私有 AtkParam_Pc 超过 Reserve 区段')
                            nr.fetch({'AtkParam_Pc': {nid}})
                            native.setdefault('AtkParam_Pc', {})[nid] = nr.get('AtkParam_Pc', nid)
                            define('AtkParam_Pc', k, copy.deepcopy(native['AtkParam_Pc'][nid]['cells']), nid,
                                   f"{b.prefix} {d['name']} NR atk {nid}")
                        bc['refId'] = copies[nid]
                        row = next(r for r in rowsout if (r['table'], r['rowId']) == ('BehaviorParam_PC', bid))
                        row['fields'] = [f for f in row['fields'] if f['field'] != 'refId'] + [dict(field='refId', after=bc['refId'])]
                        rows_by = {(r['table'], r['rowId']): r for r in rowsout}
                    atks[bc['refId']].add(small)
        for atk in sorted(atks):
            c, row = full['AtkParam_Pc', atk], rows_by['AtkParam_Pc', atk]
            if isinstance(reach, dict):
                if len(atks[atk]) > 1:
                    raise SystemExit(f'AtkParam_Pc {atk} 同时用于 trail.scaled 和其它动作，够不到同一个刀光边缘')
                # one more capsule, as ER's own row for this light does (600000580: 110 → 172): from a blade dummy to a
                # c0000 MagicSword dummy on R_Weapon (172 about 3.4 m out, 174 about 1.5 m), which the weapon model
                # lacks, so the hit takes the body's; NR's own blade-light skills do the same (16 → 182/196). Capsules
                # to dummies added to the weapon (190/191) and a sphere on the tip 130 never hit in game.
                # It goes in slot 0, ahead of the blade hits, as in all 35 ER rows that reach a MagicSword dummy. Putting
                # it after the blade's root hit (hitType 2) left the light hit dealing no damage
                keys = ('DmyPoly1', 'DmyPoly2', 'Radius', 'hitType')
                hits = [{k: c[f'hit{i}_{k}'] for k in keys} | {'Priority': c[f'hti{i}_Priority']}
                        for i in range(16) if c.get(f'hit{i}_Radius', 0) > 0]
                if len(hits) >= 16:
                    raise SystemExit(f'AtkParam_Pc {atk} 没有空的命中槽放刀光判定')
                small = True in atks[atk]
                hits.insert(0, dict(DmyPoly1=reach['from'], DmyPoly2=reach['scaledDummy' if small else 'dummy'],
                                    Radius=reach.get('scaledRadius', reach['radius']) if small else reach['radius'],
                                    hitType=0, Priority=hits[0]['Priority']))
                sets = {}
                for i in range(16):
                    if i >= len(hits) and c.get(f'hit{i}_Radius', 0) <= 0:
                        continue
                    h = hits[i] if i < len(hits) else dict(DmyPoly1=-1, DmyPoly2=-1, Radius=0, hitType=0, Priority=0)
                    for k, v in h.items():
                        f = f'hti{i}_{k}' if k == 'Priority' else f'hit{i}_{k}'
                        if c.get(f) != v:
                            sets[f] = v
                c.update(sets)
                row['fields'] = [f for f in row['fields'] if f['field'] not in sets] + [dict(field=k, after=v) for k, v in sets.items()]
                continue
            for k in [k for k in c if re.fullmatch(r'hit\d+_Radius', k) and c[k] > 0]:
                c[k] = round(c[k] + reach, 3)
                row['fields'] = [f for f in row['fields'] if f['field'] != k] + [dict(field=k, after=c[k])]
        print('TRAIL_REACH', d['name'], reach, sorted(atks), flush=True)
    # weapons[].artDamage {clips, scale}: the five motion values of every
    # private attack the matching clips reach (Type1 judges; Type2 bullets with their hit and interval children) × scale
    mv = ('atkPhysCorrection', 'atkMagCorrection', 'atkFireCorrection', 'atkThunCorrection', 'atkDarkCorrection')
    for d in D:
        ad = cfg[d['source']].get('artDamage')
        if not ad:
            continue
        rows_by = {(r['table'], r['rowId']): r for r in rowsout}
        target = {x['judge']: x['target'] for x in behaviors if x['weapon'] == d['source']}
        target.update(nr_judged[d['target']])
        atk_ids, todo, seen = set(), [], set()
        for aid, a in d['actions'].items():
            anim = clip(d, aid, a)
            if not anim or not re.search(ad['clips'], anim.get('AnimFileName') or ''):
                continue
            for e in anim['Events']:
                j = e['Parameters'].get('BehaviorJudgeID', -1) if e['Type'] in (1, 2) else -1
                for bid in (target.get(j), hero[d['target']].get(j)):
                    bc = full.get(('BehaviorParam_PC', bid))
                    if bc and bc['refType'] == 0:
                        atk_ids.add(bc['refId'])
                    elif bc and bc['refType'] == 1:
                        todo.append(bc['refId'])
        while todo:
            bid = todo.pop()
            if bid in seen or ('Bullet', bid) not in full:
                continue
            seen.add(bid)
            bl = full['Bullet', bid]
            if bl.get('atkId_Bullet', -1) > 0:
                atk_ids.add(bl['atkId_Bullet'])
            todo += [bl[k] for k in ('HitBulletID', 'intervalCreateBulletId') if bl.get(k, -1) > 0]
        scaled = []
        for atk in sorted(atk_ids):
            if ('AtkParam_Pc', atk) not in rows_by:
                continue
            c, row = full['AtkParam_Pc', atk], rows_by['AtkParam_Pc', atk]
            sets = {k: int(c[k] * ad['scale'] + 0.5) for k in mv if c.get(k, 0) > 0}
            c.update(sets)
            row['fields'] = [f for f in row['fields'] if f['field'] not in sets] + [dict(field=k, after=v) for k, v in sets.items()]
            if sets:
                scaled.append(atk)
        print('ART_DAMAGE', d['name'], ad, scaled, flush=True)
    tag_attack_classes(b, pk, nr, D, full, rowsout)
    for r in b.table_rows('nr', 'ItemTableParam'):
        if r['cells'].get('itemCategory') != 6:
            continue
        for d in D:
            off = r['cells'].get('itemId', -1) - d['donor']
            if off not in donor_offsets(b, d['donor'], d.get('rarity'))[1]:
                continue
            wid = d['target'] + off
            rowsout.append(dict(table='ItemTableParam', rowId=r['id'], operation='cloneMatching', sourceRowId=r['id'],
                                sourceSelector=dict(itemCategory=6, itemId=d['donor'] + off), selector=dict(itemCategory=6, itemId=wid),
                                afterName=d['name'] + ' normal loot', fields=[dict(field='itemId', after=wid)]))
    for t, items in maps.items():
        for s_id, i in list(items.items()):
            if i == int(s_id) and i not in native.get(t, {}) and t not in ('EquipParamWeapon', 'WepAbsorpPosParam'):
                drop(t, int(s_id), 'Unused unmigrated source dependency')
    idmap = load(W / 'idmap.json')
    idmap['nativeFieldAuthority'] = dict(schema='EldenNR.PortKit.NativeFieldAuthority.v1', baseSha256=sha(b.effective('regulation.bin')),
                                         records=authority)
    idmap.update(closure=str(W / 'closure-complete.json'), params=maps, dropped=dropped,
                 notes=['attackBase keeps the ER split scaled to the NR donor total (attack-level); batch.json keepErAttack opts out.'])
    save(W / 'idmap.json', idmap)
    save(W / 'param-reservations.json', list({x['requestId']: x for x in param_res}.values()))
    save(W / 'param-rows.json', rowsout)
    save(W / 'param-definitions.json', defs)
    save(W / 'numeric-decisions.json', numbers)
    save(W / 'design.json', D)
    identity = ('behaviorId', 'stateInfo', 'invocationConditionsStateChange1', 'invocationConditionsStateChange2', 'invocationConditionsStateChange3')
    review = [dict(id=i, fields={k: [r['cells'][k], native['SpEffectParam'][i]['cells'].get(k)] for k in identity
                                 if r['cells'].get(k) != native['SpEffectParam'][i]['cells'].get(k)})
              for (t, i), r in sorted(source.items()) if t == 'SpEffectParam' and i in native.get(t, {}) and maps.get(t, {}).get(str(i)) == i]
    review = [x for x in review if x['fields']]
    save(W / 'effect-review.json', review)
    print('PARAM_PLAN', len(rowsout), 'PRIVATE', dict(counter), 'DROPPED', len(dropped),
          'SCALING', [(d['name'], d['scaling']) for d in D], flush=True)
    if review:
        print('NR 同号 SpEffect 行为不同（仍用 NR 行；要保留源行就写进 batch.json privateSpEffects）：',
              [(x['id'], x['fields']) for x in review], flush=True)


def produce(b):
    """Writes the planned rows into a real regulation (nr-regulation apply: importRow from the donor, cloneMatchingRow
    for selector tables) and returns the PARAM_ROWS replay rows that point at it, as melee-a  did; Prepare does
    not take plan rows with field lists (KeyError 'overrides')."""
    import base64
    import re
    import xml.etree.ElementTree as ET
    from core import P, sha
    W = b.work
    base = b.effective('regulation.bin')
    defs = P / 'tools/Nightreign-Regulation-CLI/dist/win-x64/schemas/NR/Defs'
    out = W / 'parameters'
    out.mkdir(exist_ok=True)
    counts = collections.Counter(r['id'] for r in b.table_rows('nr', 'ItemTableParam'))
    ops, recipe, types = [], [], {}
    for r in load(W / 'param-rows-final.json'):
        t, rid = r['table'], r['rowId']
        if t not in types:
            root = ET.parse(defs / ({'AtkParam_Pc': 'AtkParam', 'AtkParam_Npc': 'AtkParam', 'BehaviorParam_PC': 'BehaviorParam'}.get(t, t) + '.xml'))
            types[t] = {re.split(r'[:\[ =]', f.attrib['Def'].split(' ', 1)[1])[0]: f.attrib['Def'].split(' ', 1)[0] for f in root.findall('.//Field')}
        over = {f['field']: f['after'] for f in r.get('fields', [])}
        if t == 'SpEffectParam':
            over.pop('darkDiffence', None)  # ER darkDiffence sits where NR has quaternaryIconId: keep the NR donor
        if t == 'AtkParam_Pc':
            if 'unknown_5d' in over:
                over['unknown_9'] = over.pop('unknown_5d')
            if r['operation'] == 'added':
                over['unknown_9'] = 1  # (+0x1CB bit0) in Regulation-CLI schema
        for k, v in list(over.items()):
            if types[t].get(k) == 'dummy8' and isinstance(v, str):
                over[k] = list(base64.b64decode(v))
            if t == 'Bullet' and k == 'createLimitGroupId' and v == -1:
                over[k] = 255  # ER "no group" -1 is NR u8 255
        if r['operation'] == 'cloneMatching':
            ops.append(dict(type='cloneMatchingRow', sourceRegulation=str(base), sourceParam=t, targetParam=t, sourceRowId=r['sourceRowId'],
                            sourceFieldMatches=r['sourceSelector'], targetRowId=rid, targetRowName=r['afterName'], allowDuplicateTargetId=True,
                            insertion='after-target-id-group', fieldOverrides=over))
            occ = counts[rid]
            counts[rid] += 1
        else:
            ops.append(dict(type='importRow', sourceRegulation=str(r['donor']), sourceParam=t, targetParam=t, sourceRowId=r['donorRowId'],
                            targetRowId=rid, targetRowName=r['afterName'], insertion='sorted-by-id', fieldOverrides=over))
            occ = 0
        recipe.append(dict(table=t, rowId=rid, occurrence=occ, operation='added', donor=str(out / 'regulation.bin'), donorOccurrence=occ,
                           afterName=r['afterName'], **({'selector': r['selector']} if 'selector' in r else {})))
    save(out / 'apply.json', dict(schemaVersion=2, conflictPolicy='error', expectedInputSha256=sha(base), operations=ops))
    b.run([P / 'tools/Nightreign-Regulation-CLI/dist/win-x64/nr-regulation.exe', 'apply', '--input', base, '--output', out / 'regulation.bin',
           '--config', out / 'apply.json', '--schema-dir', defs, '--report', out / 'readback.json', '--force'], 'parameters/produce')
    save(W / 'param-replay-rows.json', recipe)
    print('PARAMETERS_PRODUCED', len(ops), flush=True)
    return recipe
