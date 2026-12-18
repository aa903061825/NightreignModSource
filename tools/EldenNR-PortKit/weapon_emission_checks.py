"""Opt-in weapon emission contract; no global restrictions on ground effects.

The profile binds an actual character FLVER and both PARAM emission links.
This proves attachment identity, not animated world position or game visuals.
"""
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def validate_profile(profile):
    if not isinstance(profile, dict) or set(profile) != {'schema', 'characterModel', 'emitters'}:
        raise ValueError('Invalid weapon-emission profile fields')
    if profile['schema'] not in ('EldenNR.WeaponEmissionProfile.v1', 'EldenNR.WeaponEmissionProfile.v2'):
        raise ValueError('Unknown weapon-emission profile schema')
    model = profile['characterModel']
    if not isinstance(model, dict) or set(model) != {'path', 'sha256'}:
        raise ValueError('Character model requires path and sha256')
    if not isinstance(model['path'], str) or not Path(model['path']).is_absolute():
        raise ValueError('Absolute character model path required')
    if not isinstance(model['sha256'], str) or not re.fullmatch('[0-9a-f]{64}', model['sha256']):
        raise ValueError('Exact lowercase character model SHA256 required')
    emitters = profile['emitters']
    if not isinstance(emitters, list) or not emitters:
        raise ValueError('Nonempty emitter selectors required')
    seen = set()
    for entry in emitters:
        fields = {'effectId', 'dummyId', 'bone', 'behaviorId', 'bulletId', 'shootAngle'}
        owner_child = profile['schema'] == 'EldenNR.WeaponEmissionProfile.v2'
        if owner_child:
            fields |= {'originBulletId', 'originLife', 'originLaunchCondition'}
        if not isinstance(entry, dict) or set(entry) != fields:
            raise ValueError('Invalid weapon emitter fields')
        for key in ('effectId', 'dummyId', 'behaviorId', 'bulletId') + (('originBulletId',) if owner_child else ()):
            if type(entry[key]) is not int or entry[key] <= 0:
                raise ValueError('Positive integer selector required: ' + key)
        if entry['dummyId'] > 32767 or type(entry['shootAngle']) is not int or not -32768 <= entry['shootAngle'] <= 32767:
            raise ValueError('Invalid signed16 emitter value')
        if entry['bone'] not in ('R_Weapon', 'L_Weapon') or entry['effectId'] in seen:
            raise ValueError('Unique effect with an explicit weapon bone required')
        if owner_child:
            if entry['originBulletId'] == entry['bulletId']:
                raise ValueError('Actor-facing bullet requires a distinct positional parent')
            if type(entry['originLife']) not in (int, float) or not math.isfinite(entry['originLife']) or entry['originLife'] <= 0:
                raise ValueError('Positive finite origin lifetime required')
            if type(entry['originLaunchCondition']) is not int or not 0 <= entry['originLaunchCondition'] <= 255:
                raise ValueError('Explicit origin launch condition byte required')
        seen.add(entry['effectId'])
    return model, emitters


def load_anchors(model):
    path = Path(model['path'])
    if hashlib.sha256(path.read_bytes()).hexdigest() != model['sha256']:
        raise ValueError('Character model hash mismatch')
    tool = Path(__file__).with_name('weapon_emission_anchors.ps1')
    pwsh = shutil.which('pwsh') or str(Path(os.environ.get('LOCALAPPDATA', '')) / 'Microsoft/WindowsApps/pwsh.exe')
    with tempfile.TemporaryDirectory(prefix='portkit-weapon-anchors-') as folder:
        output = Path(folder) / 'anchors.json'
        result = subprocess.run([pwsh, '-NoProfile', '-File', str(tool), '-Model', str(path),
                                 '-ExpectedSha256', model['sha256'], '-Out', str(output)],
                                capture_output=True, text=True, encoding='utf-8', errors='replace')
        if result.returncode or not output.is_file():
            raise ValueError('Character dummy inspection failed: ' + (result.stderr + result.stdout)[-2000:])
        data = json.loads(output.read_text(encoding='utf-8-sig'))
    if data['sha256'] != model['sha256'] or hashlib.sha256(path.read_bytes()).hexdigest() != model['sha256']:
        raise ValueError('Character model changed during inspection')
    return data['anchors']


def check(candidate, report, nodes, profile, anchor_loader=load_anchors):
    try:
        model, emitters = validate_profile(profile)
        anchors = anchor_loader(model)
        for entry in emitters:
            matches = [anchor for anchor in anchors if anchor['id'] == entry['dummyId']]
            if len(matches) != 1 or matches[0]['bone'] != entry['bone']:
                raise ValueError(f"Dummy {entry['dummyId']} must uniquely attach to {entry['bone']}")
            if any(not isinstance(value, (int, float)) or not math.isfinite(value)
                   for key in ('position', 'forward') for value in matches[0][key]):
                raise ValueError('Non-finite dummy transform')
    except (ValueError, KeyError, TypeError, OSError) as error:
        report.add('FAIL', 'weapon-emission-profile', '-', str(error))
        return

    for entry in emitters:
        selected = [('SpEffectParam', entry['effectId']), ('BehaviorParam_PC', entry['behaviorId']), ('Bullet', entry['bulletId'])]
        owner_child = profile['schema'] == 'EldenNR.WeaponEmissionProfile.v2'
        if owner_child:
            selected.append(('Bullet', entry['originBulletId']))
        if any(key not in nodes or candidate.get(*key) is None for key in selected):
            report.add('FAIL', 'weapon-emission-scope', f"SpEffectParam:{entry['effectId']}",
                       '声明的武器发射链不在本次实际对象闭包内')
            continue
        requirements = [
            ('SpEffectParam', entry['effectId'], {'stateInfo': 275, 'dmypolyId': entry['dummyId'], 'behaviorId': entry['behaviorId']}),
            ('BehaviorParam_PC', entry['behaviorId'], {'refType': 1, 'refId': entry['originBulletId'] if owner_child else entry['bulletId']}),
            ('Bullet', entry['bulletId'], {'EmittePosType': 0, 'shootAngle': entry['shootAngle']}),
        ]
        if owner_child:
            # PARAMDEF explicitly restricts isOwnerOverrideInitAngle to children.
            # Position therefore belongs to a harmless stationary parent, heading
            # to its child. Checking the flag on a direct Behavior root is insufficient.
            requirements[-1][2]['isOwnerOverrideInitAngle'] = 1
            origin = {
                'HitBulletID': entry['bulletId'], 'EmittePosType': 0, 'FollowType': 0,
                'numShoot': 1, 'life': entry['originLife'], 'lifeRandomRange': 0,
                'launchConditionType': entry['originLaunchCondition'],
                'atkId_Bullet': -1, 'intervalCreateBulletId': -1,
                'spEffectIDForShooter': 0, 'isUseMultiDmyPolyIfPlace': 0,
                'isPenetrateChr': 1, 'isPenetrateObj': 1, 'isPenetrateMap': 1,
            }
            for field in ('initVellocity', 'minVellocity', 'maxVellocity', 'accelInRange', 'accelOutRange',
                          'gravityInRange', 'gravityOutRange', 'externalForce', 'shootInterval',
                          'shootAngle', 'shootAngleXZ', 'shootAngleInterval', 'shootAngleXInterval',
                          'shootAngleYMaxRandom', 'shootAngleXMaxRandom', 'hitRadius', 'hitRadiusMax',
                          'randomCreateRadius', 'followOffset_BaseHeight', 'followOffset_Radius',
                          'isInheritSpeedToChild', 'isInheritSfxToChild'):
                origin[field] = 0
            for field in ('sfxId_Bullet', 'sfxId_Hit', 'sfxId_Flick', 'sfxId_ForceErase',
                          'seId_Bullet1', 'seId_Bullet2', 'seId_Hit', 'seId_Flick'):
                origin[field] = -1
            for index in range(5):
                origin[f'spEffectId{index}'] = 0
            requirements.append(('Bullet', entry['originBulletId'], origin))
        for param, identity, fields in requirements:
            cells = candidate.get(param, identity)['cells']
            for field, expected in fields.items():
                actual = cells.get(field)
                matches = (type(actual) in (int, float) and math.isclose(actual, expected, rel_tol=2e-7, abs_tol=1e-10)) if field == 'life' else actual == expected
                if not matches:
                    report.add('FAIL', 'weapon-emission-contract', f'{param}:{identity}.{field}',
                               f'武器发射契约要求 {expected}，实际为 {cells.get(field)}',
                               expected=expected, value=cells.get(field), bone=entry['bone'])
