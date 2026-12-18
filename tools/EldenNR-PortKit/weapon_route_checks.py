"""Opt-in exact weapon route contract, including preserved effect slots.

Affinity rows are explicit selectors: numeric proximity alone does not prove
that two weapons should share a moveset. This gate checks PARAM wiring only;
it does not claim that the selected animation or visual works in game.
"""

FIELDS = frozenset({
    'behaviorVariationId', 'spAtkcategory', 'equipModelId', 'heroID',
    'heroMovesetOverrideID', 'heroBehaviorVariationID', 'swordArtsParamId',
    'swordArtsTableId', 'residentSpEffectId', 'residentSpEffectId1',
    'residentSpEffectId2', 'spEffectBehaviorId0', 'spEffectBehaviorId1',
    'spEffectBehaviorId2', 'attachEffectId',
})


def check(candidate, report, nodes, profile):
    try:
        if (not isinstance(profile, dict)
                or set(profile) != {'schema', 'weapons'}
                or profile['schema'] != 'EldenNR.WeaponRouteProfile.v1'):
            raise ValueError('Invalid weapon route profile schema or fields')
        entries = profile['weapons']
        if not isinstance(entries, list) or not entries:
            raise ValueError('Nonempty explicit weapon selectors required')
        seen = set()
        for entry in entries:
            if not isinstance(entry, dict) or set(entry) != {'id', 'expected'}:
                raise ValueError('Invalid weapon selector fields')
            row_id = entry['id']
            if type(row_id) is not int or row_id <= 0 or row_id in seen:
                raise ValueError('Duplicate or invalid weapon selector')
            seen.add(row_id)
            expected = entry['expected']
            if (not isinstance(expected, dict) or not expected
                    or not set(expected) <= FIELDS
                    or any(type(v) is not int for v in expected.values())):
                raise ValueError('Explicit integer route/effect fields required')
    except (ValueError, KeyError, TypeError) as exc:
        report.add('FAIL', 'weapon-route-profile', '-', str(exc))
        return

    for entry in entries:
        row_id = entry['id']
        key = ('EquipParamWeapon', row_id)
        row = candidate.get(*key)
        if key not in nodes or row is None:
            report.add('FAIL', 'weapon-route-scope', f'EquipParamWeapon:{row_id}',
                       '声明的武器行缺失或不在本次实际对象闭包内')
            continue
        for field, expected in entry['expected'].items():
            actual = row['cells'].get(field)
            if type(actual) is not int or actual != expected:
                report.add('FAIL', 'weapon-route-contract',
                           f'EquipParamWeapon:{row_id}.{field}',
                           f'武器动作/效果合同要求 {expected}，实际为 {actual}',
                           value=actual, expected=expected)

