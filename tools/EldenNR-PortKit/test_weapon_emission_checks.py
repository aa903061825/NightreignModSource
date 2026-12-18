import copy
import unittest
from pathlib import Path
from weapon_emission_checks import check, validate_profile


class Report:
    def __init__(self): self.items = []
    def add(self, level, kind, obj, message, **detail): self.items.append((level, kind, obj, message))


class Candidate:
    def __init__(self):
        self.rows = {
            ('SpEffectParam', 1): {'cells': {'stateInfo': 275, 'dmypolyId': 101, 'behaviorId': 3}},
            ('BehaviorParam_PC', 3): {'cells': {'refType': 1, 'refId': 4}},
            ('Bullet', 4): {'cells': {'EmittePosType': 0, 'shootAngle': -90}},
        }
    def get(self, param, identity): return self.rows.get((param, identity))


class WeaponEmissionChecks(unittest.TestCase):
    def setUp(self):
        self.profile = {'schema': 'EldenNR.WeaponEmissionProfile.v1',
                        'characterModel': {'path': str(Path('explicit/c0000.flver').resolve()), 'sha256': 'a' * 64},
                        'emitters': [{'effectId': 1, 'dummyId': 101, 'bone': 'R_Weapon', 'behaviorId': 3, 'bulletId': 4, 'shootAngle': -90}]}
        self.candidate = Candidate()
        self.anchors = [{'id': 101, 'bone': 'R_Weapon', 'position': [0, 1, 0], 'forward': [0, 0, -1]}]

    def run_check(self, nodes=None):
        report = Report()
        check(self.candidate, report, set(self.candidate.rows) if nodes is None else nodes, self.profile,
              anchor_loader=lambda model: self.anchors)
        return report.items

    def test_valid_chain(self): self.assertFalse(self.run_check())
    def test_ground_anchor_rejected(self):
        self.candidate.rows[('SpEffectParam', 1)]['cells']['dmypolyId'] = 240
        self.assertEqual(self.run_check()[0][1], 'weapon-emission-contract')
    def test_wrong_angle_rejected(self):
        self.candidate.rows[('Bullet', 4)]['cells']['shootAngle'] = 90
        self.assertEqual(self.run_check()[0][1], 'weapon-emission-contract')
    def test_wrong_bone_rejected(self):
        self.anchors[0]['bone'] = 'R_Hand'
        self.assertEqual(self.run_check()[0][1], 'weapon-emission-profile')
    def test_duplicate_dummy_rejected(self):
        self.anchors.append(copy.deepcopy(self.anchors[0]))
        self.assertEqual(self.run_check()[0][1], 'weapon-emission-profile')
    def test_missing_chain_rejected(self):
        self.assertEqual(self.run_check({('SpEffectParam', 1)})[0][1], 'weapon-emission-scope')
    def test_invalid_profile_fields(self):
        self.profile['unknown'] = True
        with self.assertRaises(ValueError): validate_profile(self.profile)
    def test_boolean_identity_rejected(self):
        self.profile['emitters'][0]['dummyId'] = True
        with self.assertRaises(ValueError): validate_profile(self.profile)


class ActorFacingEmissionChecks(WeaponEmissionChecks):
    def setUp(self):
        super().setUp()
        self.profile['schema'] = 'EldenNR.WeaponEmissionProfile.v2'
        self.profile['emitters'][0].update(originBulletId=5, originLife=0.016666668, originLaunchCondition=4)
        self.candidate.rows[('BehaviorParam_PC', 3)]['cells']['refId'] = 5
        self.candidate.rows[('Bullet', 4)]['cells']['isOwnerOverrideInitAngle'] = 1
        seed = {'HitBulletID': 4, 'EmittePosType': 0, 'FollowType': 0, 'numShoot': 1,
                'life': 0.01666666753590107, 'lifeRandomRange': 0, 'launchConditionType': 4,
                'atkId_Bullet': -1, 'intervalCreateBulletId': -1, 'spEffectIDForShooter': 0,
                'isUseMultiDmyPolyIfPlace': 0, 'isPenetrateChr': 1, 'isPenetrateObj': 1, 'isPenetrateMap': 1}
        for field in ('initVellocity', 'minVellocity', 'maxVellocity', 'accelInRange', 'accelOutRange',
                      'gravityInRange', 'gravityOutRange', 'externalForce', 'shootInterval',
                      'shootAngle', 'shootAngleXZ', 'shootAngleInterval', 'shootAngleXInterval',
                      'shootAngleYMaxRandom', 'shootAngleXMaxRandom', 'hitRadius', 'hitRadiusMax',
                      'randomCreateRadius', 'followOffset_BaseHeight', 'followOffset_Radius',
                      'isInheritSpeedToChild', 'isInheritSfxToChild'):
            seed[field] = 0
        for field in ('sfxId_Bullet', 'sfxId_Hit', 'sfxId_Flick', 'sfxId_ForceErase',
                      'seId_Bullet1', 'seId_Bullet2', 'seId_Hit', 'seId_Flick'):
            seed[field] = -1
        for index in range(5): seed[f'spEffectId{index}'] = 0
        self.candidate.rows[('Bullet', 5)] = {'cells': seed}

    def test_direct_root_rejected(self):
        self.candidate.rows[('BehaviorParam_PC', 3)]['cells']['refId'] = 4
        self.assertEqual(self.run_check()[0][1], 'weapon-emission-contract')
    def test_missing_owner_heading_rejected(self):
        self.candidate.rows[('Bullet', 4)]['cells']['isOwnerOverrideInitAngle'] = 0
        self.assertEqual(self.run_check()[0][1], 'weapon-emission-contract')
    def test_origin_requires_distinct_child(self):
        self.profile['emitters'][0]['originBulletId'] = 4
        with self.assertRaises(ValueError): validate_profile(self.profile)
    def test_missing_origin_scope_rejected(self):
        self.assertEqual(self.run_check(set(self.candidate.rows) - {('Bullet', 5)})[0][1], 'weapon-emission-scope')
    def test_origin_cannot_move_damage_emit_or_repeat(self):
        for field, wrong in [('initVellocity', 8), ('externalForce', 1), ('hitRadius', .1),
                             ('atkId_Bullet', 2000), ('sfxId_Bullet', 440670),
                             ('spEffectIDForShooter', 8976606), ('spEffectId0', 1),
                             ('numShoot', 6), ('intervalCreateBulletId', 4), ('FollowType', 1)]:
            with self.subTest(field=field):
                cells = self.candidate.rows[('Bullet', 5)]['cells']
                original = cells[field]
                cells[field] = wrong
                self.assertEqual(self.run_check()[0][1], 'weapon-emission-contract')
                cells[field] = original
    def test_finite_origin_lifetime_required(self):
        for value in (0, -1, float('inf'), True):
            with self.subTest(value=value):
                self.profile['emitters'][0]['originLife'] = value
                with self.assertRaises(ValueError): validate_profile(self.profile)


if __name__ == '__main__': unittest.main()
