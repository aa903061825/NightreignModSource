import copy
import unittest
from staged_homing_checks import check, validate_profile


class Candidate:
    def __init__(self):
        self.rows = {
            ('Bullet', 10): {'cells': {'HitBulletID': 11, 'numShoot': 1}},
            ('Bullet', 11): {'cells': {'HitBulletID': 12, 'numShoot': 3,
                'initVellocity': 8, 'accelInRange': -20, 'minVellocity': 0,
                'life': 1.15, 'isInheritSpeedToChild': 0}},
            ('Bullet', 12): {'cells': {'numShoot': 1, 'isEnableAutoHoming': 1,
                'isOwnerOverrideInitAngle': 1, 'lockShootLimitAng': 120,
                'homingAngle': 150, 'initVellocity': 1, 'isInheritSpeedToChild': 0}}}
    def get(self, table, identity): return self.rows.get((table, identity))


class Report:
    def __init__(self): self.items = []
    def add(self, level, kind, obj, message, **details): self.items.append((kind, obj))


class StagedHomingTests(unittest.TestCase):
    def setUp(self):
        self.profile = {'schema': 'EldenNR.StagedHomingProfile.v1', 'projectiles': [{
            'originBulletId': 10, 'scatterBulletId': 11, 'seekingBulletId': 12,
            'projectileCount': 3, 'seekingOwnerFacing': True,
            'minimumLockDirectionAngle': 120, 'minimumHomingRate': 150}]}
        self.candidate = Candidate()
    def run_check(self, nodes=None):
        report = Report()
        check(self.candidate, report, set(self.candidate.rows) if nodes is None else nodes, self.profile)
        return report.items
    def test_valid_handoff(self): self.assertEqual(self.run_check(), [])
    def test_previous_direction_and_limit_drift_rejected(self):
        seeking = self.candidate.rows[('Bullet', 12)]['cells']
        seeking.update(isOwnerOverrideInitAngle=0, lockShootLimitAng=1)
        self.assertEqual({obj.rsplit('.', 1)[1] for _, obj in self.run_check()},
                         {'isOwnerOverrideInitAngle', 'lockShootLimitAng'})
    def test_disabled_or_stationary_seeking_rejected(self):
        for field in ('isEnableAutoHoming', 'homingAngle', 'initVellocity'):
            with self.subTest(field=field):
                cells = self.candidate.rows[('Bullet', 12)]['cells']
                before = cells[field]; cells[field] = 0
                self.assertTrue(self.run_check()); cells[field] = before
    def test_hover_velocity_inheritance_rejected(self):
        self.candidate.rows[('Bullet', 11)]['cells']['isInheritSpeedToChild'] = 1
        self.assertTrue(self.run_check())
    def test_missing_stage_or_broken_child_rejected(self):
        self.assertEqual(self.run_check({('Bullet', 10)})[0][0], 'staged-homing-scope')
        self.candidate.rows[('Bullet', 11)]['cells']['HitBulletID'] = 99
        self.assertTrue(self.run_check())
    def test_missing_hover_and_extra_arrows_rejected(self):
        self.candidate.rows[('Bullet', 11)]['cells'].update(life=.3, numShoot=6)
        self.assertEqual(len(self.run_check()), 2)
    def test_no_universal_owner_or_angle_policy(self):
        self.profile['projectiles'][0].update(seekingOwnerFacing=False, minimumLockDirectionAngle=1)
        self.candidate.rows[('Bullet', 12)]['cells'].update(isOwnerOverrideInitAngle=0, lockShootLimitAng=1)
        self.assertEqual(self.run_check(), [])
    def test_boolean_selector_and_unknown_field_rejected(self):
        for field, value in [('originBulletId', True), ('minimumLockDirectionAngle', True), ('unknown', 1)]:
            with self.subTest(field=field):
                profile = copy.deepcopy(self.profile); profile['projectiles'][0][field] = value
                with self.assertRaises(ValueError): validate_profile(profile)


if __name__ == '__main__': unittest.main()
