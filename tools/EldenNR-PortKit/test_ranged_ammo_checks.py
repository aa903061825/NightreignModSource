import unittest
import ranged_ammo_checks as g

ARROW = dict(damageDamp=-92, spelDamageDamp=1, fireDamageDamp=10, thunderDamageDamp=-41, staminaDamp=-93, knockbackDamp=60)
ER = dict(damageDamp=0, spelDamageDamp=0, fireDamageDamp=0, thunderDamageDamp=0, staminaDamp=0, knockbackDamp=0)


class Reg:
    def __init__(self, tables):
        self.tables = tables

    def column(self, param, fields):
        return [{'id': i, 'cells': {f: c[f] for f in fields}} for i, c in self.tables.get(param, {}).items()]


def reg(offsets, behaviors, bullets):
    return Reg({'SpEffectParam': {i: {'arrowBehaviorOffset': o} for i, o in offsets.items()},
                'BehaviorParam_PC': {i: dict(variationId=v, refType=1, refId=b) for i, (v, b) in behaviors.items()},
                'Bullet': bullets})


class RangedAmmo(unittest.TestCase):
    base = reg({1948: 31, 1: 0}, {105000997: (5000, 100)}, {100: ARROW})

    def test_offset_above_native_maximum_fails(self):
        cand = reg({1948: 31, 1: 0, 99880000: 40}, {105000997: (5000, 100)}, {100: ARROW})
        issues = g.offset_issues(cand, self.base)
        self.assertEqual([i['object'] for i in issues], ['SpEffectParam:99880000.arrowBehaviorOffset'])
        self.assertEqual(g.offset_issues(reg({1948: 31, 99880000: 31}, {}, {}), self.base), [])

    def test_er_damp_bytes_on_new_ammo_bullet_fail(self):
        cand = reg({}, {105000997: (5000, 100), 105031997: (5031, 200)}, {100: ARROW, 200: ER})
        self.assertEqual([i['object'] for i in g.layout_issues(cand, self.base)], ['Bullet:200'])
        ok = reg({}, {105000997: (5000, 100), 105031997: (5031, 200)}, {100: ARROW, 200: ARROW})
        self.assertEqual(g.layout_issues(ok, self.base), [])

    def test_err_damp_bytes_stick_any_new_bullet(self):
        err = dict.fromkeys(g.DAMP, 100)
        nr = dict(ER, staminaDamp=-128, knockbackDamp=-65)
        cand = reg({}, {}, {100: ARROW, 400: err, 401: nr, 402: ER})
        self.assertEqual([i['object'] for i in g.stuck_issues(cand, self.base)], ['Bullet:400'])

    def test_non_ammo_and_unchanged_rows_ignored(self):
        cand = reg({}, {105000997: (5000, 100), 100001000: (1, 300)}, {100: ARROW, 300: ER})
        self.assertEqual(g.layout_issues(cand, self.base), [])

    def test_ported_hit_sfx_hidden_on_bodies_fails(self):
        def r(bullets):
            return Reg({'BehaviorParam_PC': {105300300: dict(variationId=5300, refType=1, refId=10),
                                             105300321: dict(variationId=5300, refType=1, refId=20)},
                        'Bullet': bullets})
        native = {'sfxId_Hit': 5300002, 'isDisableHitSfx_byChrAndObj': 1, 'HitBulletID': -1}
        base = Reg({'BehaviorParam_PC': {105300300: dict(variationId=5300, refType=1, refId=10)}, 'Bullet': {10: native}})
        bad = r({10: native, 20: {'sfxId_Hit': 5350002, 'isDisableHitSfx_byChrAndObj': 1, 'HitBulletID': 30}})
        self.assertEqual([i['object'] for i in g.hit_sfx_issues(bad, base)], ['Bullet:20.isDisableHitSfx_byChrAndObj'])
        ok = r({10: native, 20: {'sfxId_Hit': 5350002, 'isDisableHitSfx_byChrAndObj': 0, 'HitBulletID': 30}})
        self.assertEqual(g.hit_sfx_issues(ok, base), [])
        plain = r({10: native, 20: {'sfxId_Hit': 5350002, 'isDisableHitSfx_byChrAndObj': 1, 'HitBulletID': -1}})
        self.assertEqual(g.hit_sfx_issues(plain, base), [])
        same = r({10: native, 20: dict(native)})
        self.assertEqual(g.hit_sfx_issues(same, base), [])

    def test_new_raw_four_digit_judge_row_fails(self):
        base = Reg({'BehaviorParam_PC': {3000: dict(refId=1), 300000998 - 1: dict(refId=1)}})
        cand = Reg({'BehaviorParam_PC': {3000: dict(refId=1), 3120: dict(refId=2), 2120: dict(refId=2),
                                         300000998: dict(refId=2)}})
        self.assertEqual([i['object'] for i in g.raw_judge_issues(cand, base)], ['BehaviorParam_PC:3120'])


if __name__ == '__main__':
    unittest.main()


class BulletAtkSpEffect(unittest.TestCase):
    @staticmethod
    def reg(atk_sp0, ref_type=1):
        return Reg({'AtkParam_Pc': {500: dict(spEffectId0=atk_sp0, spEffectId1=-1, spEffectId2=-1, spEffectId3=-1, spEffectId4=-1)},
                    'Bullet': {100: dict(atkId_Bullet=500)},
                    'BehaviorParam_PC': {1: dict(refType=ref_type, refId=100 if ref_type == 1 else 500)}})

    def test_new_hit_speffect_on_bullet_only_atk_fails(self):
        issues = g.bullet_atk_speffect_issues(self.reg(6902), self.reg(-1))
        self.assertEqual([i['object'] for i in issues], ['AtkParam_Pc:500'])

    def test_unchanged_or_melee_atk_passes(self):
        self.assertEqual(g.bullet_atk_speffect_issues(self.reg(6902), self.reg(6902)), [])
        self.assertEqual(g.bullet_atk_speffect_issues(self.reg(6902, ref_type=0), self.reg(-1, ref_type=0)), [])
