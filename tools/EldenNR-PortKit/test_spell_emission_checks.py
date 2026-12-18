import copy
import hashlib
from pathlib import Path
import tempfile
import unittest

from spell_emission_checks import check


class Rows:
    def __init__(self, rows):
        self.rows = rows

    def fetch(self, wanted):
        pass

    def get(self, param, row_id):
        cells = self.rows.get((param, row_id))
        return None if cells is None else {'cells': cells}


class Report:
    def __init__(self):
        self.items = []

    def add(self, level, gate, *args, **kwargs):
        self.items.append((level, gate))


class SpellEmissionTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        path = Path(self.temp.name) / 'native.bin'
        path.write_bytes(b'pinned native constructor')
        self.profile = dict(
            schema='EldenNR.SpellEmissionProfile.v1',
            source=dict(regulationPath=str(path), sha256=hashlib.sha256(path.read_bytes()).hexdigest()),
            casts=[dict(magicId=42, refIndex=3, sourceBulletId=10,
                        targetBulletId=110, damagingBullets=[120])],
            preserveRows=[dict(sourceId=10, targetId=110,
                               fields=['HitBulletID', 'shootAngleXZ', 'initVellocity'])],
            bulletMap={'10': 110, '20': 120}, attackMap={'30': 130})
        self.native = Rows({('Magic', 42): dict(refCategory3=1, refId3=10),
                            ('Bullet', 10): dict(HitBulletID=20, shootAngleXZ=89, initVellocity=12.5)})
        self.candidate = Rows({('Magic', 42): dict(refCategory3=1, refId3=110),
                               ('Bullet', 110): dict(HitBulletID=120, shootAngleXZ=89, initVellocity=12.5),
                               ('Bullet', 120): dict(HitBulletID=-1, atkId_Bullet=130, life=1.5, hitRadius=.1),
                               ('AtkParam_Pc', 130): dict(atkMag=49)})
        self.nodes = set(self.candidate.rows)

    def audit(self):
        report = Report()
        check(self.candidate, report, self.nodes, self.profile, lambda *args: self.native)
        return report.items

    def test_mapped_native_path_with_live_damage(self):
        self.candidate.rows[('Bullet', 110)]['spEffectId0'] = 999
        self.assertEqual(self.audit(), [])

    def test_replaced_position_constructor_fails(self):
        self.candidate.rows[('Bullet', 110)]['shootAngleXZ'] = 0
        self.assertIn(('FAIL', 'spell-emission-native'), self.audit())

    def test_wrong_magic_root_fails(self):
        self.candidate.rows[('Magic', 42)]['refId3'] = 120
        self.assertIn(('FAIL', 'spell-emission-cast'), self.audit())

    def test_missing_live_damage_or_radius_fails(self):
        for param, row_id, field, value in [('AtkParam_Pc', 130, 'atkMag', 0),
                                            ('Bullet', 120, 'life', 0),
                                            ('Bullet', 120, 'hitRadius', 0)]:
            with self.subTest(field=field):
                cells = self.candidate.rows[(param, row_id)]
                old = cells[field]
                cells[field] = value
                self.assertIn(('FAIL', 'spell-emission-damage'), self.audit())
                cells[field] = old

    def test_cycle_cannot_hide_unreachable_damage(self):
        self.candidate.rows[('Bullet', 110)]['HitBulletID'] = 110
        self.assertIn(('FAIL', 'spell-emission-damage'), self.audit())

    def test_out_of_scope_damage_fails(self):
        self.nodes.remove(('Bullet', 120))
        self.assertIn(('FAIL', 'spell-emission-damage'), self.audit())

    def test_changed_source_fails(self):
        Path(self.profile['source']['regulationPath']).write_bytes(b'changed')
        self.assertEqual(self.audit(), [('FAIL', 'spell-emission-profile')])

    def test_duplicate_cast_and_source_mismatch_fail(self):
        self.profile['casts'].append(copy.deepcopy(self.profile['casts'][0]))
        self.assertEqual(self.audit(), [('FAIL', 'spell-emission-profile')])
        self.profile['casts'].pop()
        self.native.rows[('Magic', 42)]['refId3'] = 20
        self.assertEqual(self.audit(), [('FAIL', 'spell-emission-profile')])

    def add_cast_limit(self):
        self.profile['castLimits'] = [dict(limitId=15, maximumCasts=2,
                                          emitters=[dict(id=110, countProducerId=109, countPerCast=18)])]
        self.candidate.rows[('Bullet', 110)].update(createLimitGroupId=15, life=20,
                                                   numShoot=1, intervalCreateBulletId=120,
                                                   intervalCreateTimeMax=.7)
        self.candidate.rows[('Bullet', 109)] = dict(numShoot=18, createLimitGroupId=0)
        self.candidate.rows[('BulletCreateLimitParam', 15)] = dict(limitNum_byGroup=36, isLimitEachOwner=1)
        self.nodes.update(self.candidate.rows)

    def test_two_complete_rains_count_persistent_emitters(self):
        self.add_cast_limit()
        self.assertEqual(self.audit(), [])

    def test_transient_group_does_not_limit_persistent_rain(self):
        self.add_cast_limit()
        self.candidate.rows[('Bullet', 110)]['createLimitGroupId'] = 0
        self.candidate.rows[('Bullet', 109)]['createLimitGroupId'] = 15
        self.assertIn(('FAIL', 'spell-emission-limit'), self.audit())

    def test_limit_counts_casts_not_individual_clouds(self):
        self.add_cast_limit()
        self.candidate.rows[('BulletCreateLimitParam', 15)]['limitNum_byGroup'] = 2
        self.assertIn(('FAIL', 'spell-emission-limit'), self.audit())

    def test_changed_cloud_count_or_owner_limit_fails(self):
        self.add_cast_limit()
        self.candidate.rows[('Bullet', 109)]['numShoot'] = 54
        self.candidate.rows[('BulletCreateLimitParam', 15)]['isLimitEachOwner'] = 0
        self.assertIn(('FAIL', 'spell-emission-limit'), self.audit())


if __name__ == '__main__':
    unittest.main()
