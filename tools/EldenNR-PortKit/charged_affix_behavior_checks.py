"""Bind native conditional TAE bullet judges to the active weapon variation.

The action-event audit is separate: event presence alone does not establish a
BehaviorParam_PC row. This opt-in profile checks the actual receiving PARAMs,
including both ordinary and hero weapon variations and self-buff receivers.
"""

SCHEMA = 'EldenNR.ChargedAffixBehavior.v1'
STATES = {2211, 2213, 2214, 2216, 2218, 2221, 2224, 2228}
PREPARATIONS = {9005, 9015, 9035, 9055, 9065, 9085}


def check(candidate, report, profile):
    name = 'charged-affix-behavior'
    bindings = profile.get('bindings', [])
    if profile.get('schema') != SCHEMA or not isinstance(bindings, list) or not 1 <= len(bindings) <= 10000:
        report.add('FAIL', name, '-', 'Expected 1..10000 explicit charged-affix behavior bindings')
        return
    normalized = []
    seen = set()
    for item in bindings:
        try:
            wid, mode = item['weaponId'], item['mode']
            variation, judge, state = item['variation'], item['judge'], item['state']
            assert type(wid) is int and wid >= 0
            assert mode in ('ordinary', 'hero')
            assert type(variation) is int and variation >= 0
            assert type(judge) is int and 9000 <= judge <= 9085 and state in STATES
            key = (wid, mode, judge)
            assert key not in seen
            seen.add(key)
            rid = 900000000 + variation*1000 + judge-9000
            assert 0 <= rid <= 2147483647
            normalized.append((item, rid))
        except (KeyError, TypeError, AssertionError):
            report.add('FAIL', name, '-', 'Malformed or duplicate charged-affix behavior binding', binding=item)
    candidate.fetch({'EquipParamWeapon': {b['weaponId'] for b, _ in normalized},
                     'BehaviorParam_PC': {rid for _, rid in normalized}})
    usable = []
    for item, rid in normalized:
        obj = f"EquipParamWeapon:{item['weaponId']}:{item['mode']}:TAEJudge{item['judge']}"
        key = ('EquipParamWeapon', item['weaponId'])
        row = candidate.get(*key)
        c = row['cells'] if row else {}
        actual_variation = c.get('behaviorVariationId')
        if item['mode'] == 'hero':
            hero = c.get('heroBehaviorVariationID', -1)
            if isinstance(hero, int) and hero >= 0:
                actual_variation = hero
        if len(candidate.rows.get(key, [])) != 1 or actual_variation != item['variation']:
            report.add('FAIL', name, obj, 'Active weapon behavior variation differs from the event binding',
                       actualVariation=actual_variation, expectedVariation=item['variation'])
            continue
        key = ('BehaviorParam_PC', rid)
        behavior = candidate.get(*key)
        b = behavior['cells'] if behavior else {}
        ref = b.get('refId')
        if (len(candidate.rows.get(key, [])) != 1 or b.get('refType') != 1 or
                type(ref) is not int or ref < 0):
            report.add('FAIL', name, obj, 'Conditional TAE bullet judge has no unique bullet behavior row', behaviorRow=rid)
            continue
        if 'expectedBullet' in item and ref != item['expectedBullet']:
            report.add('FAIL', name, obj, 'Behavior row points at a different bullet', behaviorRow=rid,
                       actualBullet=ref, expectedBullet=item['expectedBullet'])
            continue
        usable.append((item, rid, ref, obj))
    candidate.fetch({'Bullet': {ref for _, _, ref, _ in usable}})
    attacks = set()
    bullet_rows = {}
    for item, rid, ref, obj in usable:
        key = ('Bullet', ref)
        row = candidate.get(*key)
        if len(candidate.rows.get(key, [])) != 1 or row is None:
            report.add('FAIL', name, obj, 'Behavior references a missing/ambiguous bullet', behaviorRow=rid, bullet=ref)
            continue
        bullet_rows[obj] = row
        if item['judge'] in PREPARATIONS:
            attack = row['cells'].get('atkId_Bullet')
            if type(attack) is int and attack >= 0:
                attacks.add(attack)
    candidate.fetch({'AtkParam_Pc': attacks})
    for item, rid, ref, obj in usable:
        bullet = bullet_rows.get(obj)
        if bullet is None:
            continue
        if item['judge'] in PREPARATIONS:
            attack = bullet['cells'].get('atkId_Bullet')
            key = ('AtkParam_Pc', attack)
            row = candidate.get(*key) if type(attack) is int else None
            cells = row['cells'] if row else {}
            receiver = {k:cells.get(k) for k in ['selfTarget','friendlyTarget','opposeTarget']}
            if len(candidate.rows.get(key, [])) != 1 or receiver != {'selfTarget':1,'friendlyTarget':0,'opposeTarget':0}:
                report.add('FAIL', name, obj, 'Charged-affix preparation must reach the self-only effect receiver',
                           behaviorRow=rid, bullet=ref, attack=attack, receiver=receiver)
                continue
        report.add('PASS', name, obj, 'Conditional charged-affix weapon behavior and bullet binding present',
                   behaviorRow=rid, bullet=ref, state=item['state'])
