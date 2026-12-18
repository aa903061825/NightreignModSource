"""Opt-in scatter/hover/seeking handoff contract, without global Bullet rules.

The chosen owner direction and minimum lock-direction angle are explicit caller
decisions. A mismatch proves recipe drift, not the cause of a gameplay failure.
"""
import math


def validate_profile(profile):
    if not isinstance(profile, dict) or set(profile) != {'schema', 'projectiles'}:
        raise ValueError('Invalid staged-homing profile fields')
    if profile['schema'] != 'EldenNR.StagedHomingProfile.v1':
        raise ValueError('Unknown staged-homing profile schema')
    entries = profile['projectiles']
    if not isinstance(entries, list) or not entries:
        raise ValueError('Nonempty staged projectile selectors required')
    seen = set()
    for entry in entries:
        required = {'originBulletId', 'scatterBulletId', 'seekingBulletId',
                    'projectileCount', 'seekingOwnerFacing',
                    'minimumLockDirectionAngle', 'minimumHomingRate'}
        if not isinstance(entry, dict) or set(entry) != required:
            raise ValueError('Invalid staged projectile fields')
        for key in ('originBulletId', 'scatterBulletId', 'seekingBulletId', 'projectileCount'):
            if type(entry[key]) is not int or entry[key] <= 0:
                raise ValueError('Positive integer required: ' + key)
        ids = [entry[key] for key in ('originBulletId', 'scatterBulletId', 'seekingBulletId')]
        if len(set(ids)) != 3 or entry['originBulletId'] in seen:
            raise ValueError('Distinct stage IDs and unique origins required')
        if type(entry['seekingOwnerFacing']) is not bool:
            raise ValueError('Explicit boolean seekingOwnerFacing required')
        if type(entry['minimumLockDirectionAngle']) is not int or not 0 <= entry['minimumLockDirectionAngle'] <= 180:
            raise ValueError('Lock-direction angle must be an integer from 0 to 180')
        if type(entry['minimumHomingRate']) is not int or not 0 < entry['minimumHomingRate'] <= 32767:
            raise ValueError('Positive signed16 homing rate required')
        seen.add(entry['originBulletId'])
    return entries


def check(candidate, report, nodes, profile):
    try:
        entries = validate_profile(profile)
    except (ValueError, KeyError, TypeError) as error:
        report.add('FAIL', 'staged-homing-profile', '-', str(error))
        return
    scope = set(nodes)
    for entry in entries:
        ids = [entry[key] for key in ('originBulletId', 'scatterBulletId', 'seekingBulletId')]
        selected = [('Bullet', identity) for identity in ids]
        if any(key not in scope or candidate.get(*key) is None for key in selected):
            report.add('FAIL', 'staged-homing-scope', f'Bullet:{ids[0]}',
                       'Declared scatter/hover/seeking stages must be in the selected object closure')
            continue
        origin, scatter, seeking = [candidate.get(*key)['cells'] for key in selected]

        def require(condition, field, message):
            if not condition:
                report.add('FAIL', 'staged-homing-contract', field, message)

        require(origin.get('HitBulletID') == ids[1] and scatter.get('HitBulletID') == ids[2],
                f'Bullet:{ids[0]}.HitBulletID', 'Declared stages must form the actual child chain')
        counts = [row.get('numShoot') for row in (origin, scatter, seeking)]
        require(all(type(value) is int and value > 0 for value in counts)
                and math.prod(counts) == entry['projectileCount'],
                f'Bullet:{ids[0]}.numShoot', 'Stage multiplier product must match the selected projectile count')
        require(seeking.get('isEnableAutoHoming') == 1,
                f'Bullet:{ids[2]}.isEnableAutoHoming', 'Seeking must allow unlocked automatic homing')
        require(seeking.get('isOwnerOverrideInitAngle') == int(entry['seekingOwnerFacing']),
                f'Bullet:{ids[2]}.isOwnerOverrideInitAngle', 'Seeking initialization differs from the explicit owner-direction contract')
        limit = seeking.get('lockShootLimitAng')
        require(type(limit) is int and entry['minimumLockDirectionAngle'] <= limit <= 180,
                f'Bullet:{ids[2]}.lockShootLimitAng', 'Seeking lock-direction limit is below the explicit selected minimum')
        turn = seeking.get('homingAngle')
        require(type(turn) is int and turn >= entry['minimumHomingRate'],
                f'Bullet:{ids[2]}.homingAngle', 'Seeking must retain the selected positive steering rate')
        speed = seeking.get('initVellocity')
        require(type(speed) in (int, float) and math.isfinite(speed) and speed > 0,
                f'Bullet:{ids[2]}.initVellocity', 'Seeking must start with its own nonzero speed after the stopped hover')
        require(scatter.get('isInheritSpeedToChild') == 0 and seeking.get('isInheritSpeedToChild') == 0,
                f'Bullet:{ids[1]}.isInheritSpeedToChild', 'The stopped scatter stage must not replace the seeking velocity')
        velocity, acceleration, lifetime = [scatter.get(key) for key in ('initVellocity', 'accelInRange', 'life')]
        hover = (all(type(value) in (int, float) and math.isfinite(value) for value in (velocity, acceleration, lifetime))
                 and velocity > 0 and acceleration < 0 and scatter.get('minVellocity') == 0
                 and lifetime > velocity / -acceleration)
        require(hover, f'Bullet:{ids[1]}.life', 'Scatter must decelerate to zero before its finite lifetime ends')
