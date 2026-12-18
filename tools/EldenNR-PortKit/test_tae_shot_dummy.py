import unittest
import tae_shot_dummy as g


def ev(index, dummy, judge, etype=2):
    raw = dummy.to_bytes(4, 'little', signed=True) + (30).to_bytes(4, 'little') + judge.to_bytes(4, 'little') + bytes(12)
    return {'Index': index, 'Type': etype, 'RawParameterHex': raw.hex().upper()}


class ShotDummy(unittest.TestCase):
    def test_short_attack_payload(self):
        def atk(index, judge, size):
            return {'Index': index, 'Type': 1, 'RawParameterHex': (judge.to_bytes(4, 'little') + bytes(size - 4)).hex().upper()}
        anims = {33030: {'Events': [atk(0, 350, 16), atk(1, 351, 16), atk(2, 352, 32)]}}
        items = g.check_attack_params(anims, 'a725.tae')
        self.assertEqual([(i['level'], i['count']) for i in items], [('FAIL', 2)])
        inherited = g.check_attack_params(anims, 'a725.tae', {33030: {'Events': [atk(4, 350, 16)]}})
        self.assertEqual(sorted((i['level'], i['count']) for i in inherited), [('FAIL', 1), ('WARN', 1)])
        self.assertEqual(g.check_attack_params({33030: {'Events': [atk(0, 350, 32)]}}, 'a725.tae'), [])

    def test_new_dummy_zero_shot_fails(self):
        anims = {40060: {'Events': [ev(0, 58, 994), ev(1, 0, 995), ev(2, 0, 995, etype=96)]}}
        items = g.check_events(anims, 'a868.tae')
        self.assertEqual([i['object'] for i in items], ['a868.tae:40060#1'])

    def test_inherited_unchanged_event_ignored(self):
        anims = {40060: {'Events': [ev(5, 0, 881)]}}
        self.assertEqual(g.check_events(anims, 'a937.tae', {40060: {'Events': [ev(3, 0, 881)]}}), [])

    def test_padded_inherited_shot_ignored(self):
        short = {'Index': 0, 'Type': 2, 'RawParameterHex': (bytes(8) + (-1).to_bytes(4, 'little', signed=True) + bytes(12)).hex().upper()}
        padded = {**short, 'RawParameterHex': short['RawParameterHex'] + '00' * 8}
        self.assertEqual(g.check_events({40000: {'Events': [padded]}}, 'a780.tae', {40000: {'Events': [short]}}), [])

    def test_muzzle_shots_pass(self):
        self.assertEqual(g.check_events({31030: {'Events': [ev(0, 55, 340), ev(1, 56, 440)]}}, 'a892.tae'), [])

    def test_harmful_self_speffect_fails(self):
        def sp(index, i, etype=66):
            return {'Index': index, 'Type': etype, 'RawParameterHex': (i.to_bytes(4, 'little') + bytes(12)).hex().upper()}
        harmful = {904: 'freezeAttackPower=55'}
        anims = {40060: {'Events': [sp(0, 904), sp(1, 100130, 67), sp(2, 904, 2)]}}
        self.assertEqual([i['object'] for i in g.check_self_speffects(anims, 'a868.tae', harmful)], ['a868.tae:40060#0'])
        self.assertEqual(g.check_self_speffects(anims, 'a868.tae', harmful, {40060: {'Events': [sp(7, 904)]}}), [])

    def test_er_hitlist_id_at_0x10_fails(self):
        def shot(index, judge, b10, b11, b12):
            raw = (1).to_bytes(4, 'little') + bytes(4) + judge.to_bytes(4, 'little') + bytes(4) + bytes([b10, b11 & 0xFF, b12, 0]) + bytes(20)
            return {'Index': index, 'Type': 2, 'RawParameterHex': raw.hex().upper()}
        def hitlist(index, i):
            return {'Index': index, 'Type': 341, 'RawParameterHex': (bytes([i]) + bytes(15)).hex().upper()}
        # a56 32000 as ported from ER: lists 1/2, shots name them at +0x10
        er = {32000: {'Events': [hitlist(0, 1), hitlist(1, 2), shot(2, 200, 1, 0, 0), shot(3, 205, 2, 0, 1)]}}
        self.assertEqual([(i['level'], i['count']) for i in g.check_hitlist_ids(er, 'a56.tae')], [('FAIL', 2)])
        self.assertEqual([i['level'] for i in g.check_hitlist_ids(er, 'a56.tae', er)], ['WARN'])
        nr = {32000: {'Events': [hitlist(0, 1), hitlist(1, 2), shot(2, 200, 0, 1, 0), shot(3, 205, 0, 2, 1)]}}
        self.assertEqual(g.check_hitlist_ids(nr, 'a56.tae'), [])
        # 1H list 0 (ER and NR agree), bow arrow-offset flag without a list 1, list disabled by +0x12 = 255
        ok = {30000: {'Events': [hitlist(0, 0), shot(1, 0, 0, 0, 0)]},
              31030: {'Events': [shot(0, 150, 1, 0, 0)]},
              42400: {'Events': [hitlist(0, 1), shot(1, 300, 1, 0, 255)]}}
        self.assertEqual(g.check_hitlist_ids(ok, 'a44.tae'), [])

    def test_simultaneous_volley_fails_merged_passes(self):
        def at(e, t=0.433):
            return {**e, 'StartTime': t, 'EndTime': t + 0.067}
        split = {31030: {'Events': [at(ev(0, 55, 340)), at(ev(1, 55, 342))] + [at(ev(2 + k, 55, 342)) for k in range(7)]}}
        items = g.check_volleys(split, 'a892.tae')
        self.assertEqual([(i['behaviorJudgeId'], len(i['eventIndexes'])) for i in items], [(342, 8)])
        merged = {31030: {'Events': [at(ev(0, 55, 340)), at(ev(1, 55, 342)), at(ev(2, 55, 343))]}}
        self.assertEqual(g.check_volleys(merged, 'a892.tae'), [])
        sequential = {31030: {'Events': [at(ev(k, 55, 992), 0.1 * k) for k in range(12)]}}
        self.assertEqual(g.check_volleys(sequential, 'a891.tae'), [])
        self.assertEqual(g.check_volleys(split, 'a892.tae', split), [])


def test_judge_variation_collision_fails_new_and_warns_inherited():
    import struct as st
    def ev(judge, index=0):
        return {'Type': 1, 'Index': index, 'RawParameterHex': st.pack('<iii', 0, 0, judge).hex() + '00' * 20}
    behavior = {900000065: {'refType': 0, 'refId': 8476059}, 902300065: {'refType': 1, 'refId': 190856030},
                900000064: {'refType': 0, 'refId': 8476058}, 900000781: {'refType': 0, 'refId': 8476059}}
    users = [(23040000, [2300])]
    new = {32010: {'Events': [ev(9065)]}, 32000: {'Events': [ev(9064)]}}
    items = g.check_judge_collisions(new, 'a382.tae', users, behavior)
    assert [(x['level'], x['animationId'], x['behaviorRow']) for x in items] == [('FAIL', 32010, 902300065)]
    assert [x['level'] for x in g.check_judge_collisions(new, 'a382.tae', users, behavior, new)] == ['WARN']
    fixed = {32010: {'Events': [ev(9781)]}}
    assert g.check_judge_collisions(fixed, 'a382.tae', users, behavior) == []


if __name__ == '__main__':
    unittest.main()
