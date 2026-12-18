"""hks-param-binding, model and ailment gates: incomplete mappings fail, reachable/native shapes pass."""
import unittest

import ailment_gates as ag
import hks_param_binding as hpb
import model_gates as mg

BASE_HKS = '''
function Route()
    if c_SwordArtsID == 101 then
        return 1
    end
    return 0
end
'''

CAND_HKS = '''
function NRColossalSemanticArt(value)
    if value == 205 then return 55 end
    return value
end
NRN01Groups = {[208] = 1, [209] = 2}
function Route()
    if c_SwordArtsID == 101 then
        return 1
    end
    if c_SwordArtsID == 55 then
        return 2
    end
    if 332 == c_SwordArtsID then
        return 3
    end
    return 0
end
function NRTestGroup(hand)
    local sp = env(GetEquipWeaponSpecialCategoryNumber, hand)
    local owner = NRN01Groups[sp]
    if owner == 2 then
        return 1
    end
    if sp == 210 then
        return 2
    end
    return 0
end
'''


def by_object(issues):
    return {i['object'].split(':', 1)[1]: i['level'] for i in issues}


class HksParamBindingTest(unittest.TestCase):
    def test_comparisons_both_operand_orders(self):
        self.assertEqual(sorted(hpb.sword_art_comparisons(CAND_HKS)), [55, 101, 332])

    def test_semantic_map(self):
        self.assertEqual(hpb.semantic_art_map(CAND_HKS), {205: 55})

    def test_v2_shape_zero_type_fails(self):
        # both skills kept swordArtsType=0, so 332 is unreachable; 101 already in base is not judged.
        got = by_object(hpb.binding_issues(CAND_HKS, BASE_HKS, [0, 205], {208, 209}))
        self.assertEqual(got['c_SwordArtsID==332'], 'FAIL')
        self.assertEqual(got['c_SwordArtsID==55'], 'PASS')
        self.assertNotIn('c_SwordArtsID==101', got)

    def test_er_new_type_reaches_branch(self):
        got = by_object(hpb.binding_issues(CAND_HKS, BASE_HKS, [205, 332], {208, 209}))
        self.assertEqual(got['c_SwordArtsID==332'], 'PASS')

    def test_special_category_table_keys_and_mapped_groups(self):
        got = by_object(hpb.binding_issues(CAND_HKS, BASE_HKS, [205, 332], {208, 209}))
        self.assertEqual(got['specialCategory==208'], 'PASS')
        self.assertEqual(got['specialCategory==209'], 'PASS')
        self.assertEqual(got['specialCategory==210'], 'FAIL')
        # owner == 2 compares a group looked up from NRN01Groups, not a weapon category.
        self.assertNotIn('specialCategory==2', got)


def model(member, vertices, dummies, skinned=False, bones=(), bounds=((-1, 0, 0), (0.1, 0, 0))):
    return {'member': member, 'skinnedToSkeleton': skinned,
            'meshes': [{'vertices': v, 'dynamic': int(skinned), 'skinBones': list(bones)} for v in vertices],
            'dummies': [{'ref': r, 'pos': list(p)} for r, p in dummies],
            'bounds': {'min': list(bounds[0]), 'max': list(bounds[1])}}


PATA_SRC = [(100, (-1.03, 0, -0.043)), (120, (0, 0, 0)), (301, (-1.048, 0, -0.043))]
KATAR = [(100, (-0.3225, 0, 0)), (120, (0, 0, 0)), (301, (-0.3403, 0, 0))]


class ModelGateTest(unittest.TestCase):
    def test_skinned_glove_on_rigid_row_fails(self):
        glove = [model('WP_A_1168.flver', [1942], [], True, ['R_Finger0', 'R_Hand'])]
        issues = mg.absorp_bind_issues('wp_a_1168.partsbnd.dcx', glove, [(21520000, 42), (21520100, 42)],
                                       {42: {'isSkeletonBind': 0}})
        self.assertEqual([i['level'] for i in issues], ['FAIL'])
        self.assertEqual(issues[0]['weapons'], [21520000, 21520100])

    def test_skinned_glove_on_skeleton_row_passes(self):
        glove = [model('WP_A_1168.flver', [1942], [], True, ['R_Finger0', 'R_Hand'])]
        self.assertEqual(mg.absorp_bind_issues('wp_a_1168.partsbnd.dcx', glove, [(21520000, 62)],
                                               {62: {'isSkeletonBind': 1}}), [])

    def test_rigid_fist_on_rigid_row_passes_and_skeleton_row_warns(self):
        fist = [model('WP_A_1157.flver', [1811], [])]
        self.assertEqual(mg.absorp_bind_issues('wp_a_1157.partsbnd.dcx', fist, [(21010000, 42)],
                                               {42: {'isSkeletonBind': 0}}), [])
        self.assertEqual([i['level'] for i in mg.absorp_bind_issues(
            'wp_a_1157.partsbnd.dcx', fist, [(21010000, 62)], {62: {'isSkeletonBind': 1}})], ['WARN'])

    def test_rehoused_container_dummies_fail(self):
        issues = mg.dummy_parity_issues('wp_a_1650.partsbnd.dcx', [model('WP_A_1650.flver', [1956, 535], PATA_SRC)],
                                        [model('WP_A_1650.flver', [535, 1956], KATAR)])
        self.assertEqual([i['level'] for i in issues], ['FAIL'])
        self.assertEqual(len(issues[0]['mismatches']), 2)

    def test_source_dummies_pass_within_tolerance(self):
        moved = [(r, (p[0] + 0.004, p[1], p[2])) for r, p in PATA_SRC]
        issues = mg.dummy_parity_issues('wp_a_1650.partsbnd.dcx', [model('WP_A_1650.flver', [1956], PATA_SRC)],
                                        [model('WP_A_1650.flver', [1956], moved)])
        self.assertEqual([i['level'] for i in issues], ['PASS'])

    def test_missing_dummy_fails(self):
        issues = mg.dummy_parity_issues('wp_a_1650.partsbnd.dcx', [model('WP_A_1650.flver', [1956], PATA_SRC)],
                                        [model('WP_A_1650.flver', [1956], PATA_SRC[:2])])
        self.assertEqual([i['level'] for i in issues], ['FAIL'])

    def test_changed_geometry_or_new_member_not_compared(self):
        issues = mg.dummy_parity_issues('wp_a_1650.partsbnd.dcx', [model('WP_A_1650.flver', [1956], PATA_SRC)],
                                        [model('WP_A_1650.flver', [1990], KATAR), model('WP_A_1650_9.flver', [10], KATAR)])
        self.assertEqual([i['level'] for i in issues], ['INFO', 'INFO'])


AIL = ['poizonAttackPower', 'madnessAttackPower']
# NR ReinforceParamWeapon: purple 300/301 add +2/+3 to the first two hit slots, never to the third.
REINFORCE = {300: {'spEffectId1': 2, 'spEffectId2': 2, 'spEffectId3': 0},
             301: {'spEffectId1': 3, 'spEffectId2': 3, 'spEffectId3': 0}}
POISON = lambda n: {'poizonAttackPower': n, 'madnessAttackPower': 0, 'stateInfo': 2}
MADNESS = lambda n: {'poizonAttackPower': 0, 'madnessAttackPower': n, 'stateInfo': 437}


class AilmentGateTest(unittest.TestCase):
    def test_v3_private_rows_next_to_each_other_fail(self):
        # weapon 12550001 poison 46, art 12550002 poison 90, art 12550003 madness 120.
        rows = {12550001: POISON(46), 12550002: POISON(90), 12550003: MADNESS(120)}
        weapon = {'spEffectBehaviorId0': 12550001, 'spEffectBehaviorId1': -1, 'spEffectBehaviorId2': -1, 'reinforceTypeId': 300}
        issues = ag.ladder_issues(weapon, REINFORCE, rows.get, AIL)
        self.assertEqual([(i['reinforceId'], i['applied'], i['problem']) for i in issues],
                         [(300, 12550003, 'different'), (301, 12550004, 'missing')])

    def test_native_family_passes(self):
        rows = {106010 + d: POISON(v) for d, v in enumerate([45, 51, 56, 62])}
        weapon = {'spEffectBehaviorId0': -1, 'spEffectBehaviorId1': 106010, 'spEffectBehaviorId2': -1, 'reinforceTypeId': 300}
        self.assertEqual(ag.ladder_issues(weapon, REINFORCE, rows.get, AIL), [])

    def test_third_slot_is_not_offset(self):
        weapon = {'spEffectBehaviorId0': -1, 'spEffectBehaviorId1': -1, 'spEffectBehaviorId2': 12550001, 'reinforceTypeId': 300}
        self.assertEqual(ag.ladder_issues(weapon, REINFORCE, {12550001: POISON(46)}.get, AIL), [])

    def test_missing_slot_row_cannot_vouch_for_offset_rows(self):
        # Colossal +1600 variants: 99070240 does not exist, +2 lands on the unrelated 99070242.
        weapon = {'spEffectBehaviorId0': 99070240, 'spEffectBehaviorId1': -1, 'spEffectBehaviorId2': -1, 'reinforceTypeId': 300}
        issues = ag.ladder_issues(weapon, REINFORCE, {99070242: {'stateInfo': 276}}.get, AIL)
        self.assertEqual([i['problem'] for i in issues], ['no-reference', 'missing'])

    def test_shape_reports_fields_off_the_reference(self):
        shape = {'poizonAttackPower': {'stateInfo': 2, 'iconId': -1, 'effectEndurance': 40}}
        er_row = dict(POISON(46), iconId=-1, effectEndurance=0.299)
        self.assertEqual(ag.shape_issues(er_row, shape, AIL), [('poizonAttackPower', {'effectEndurance': (0.299, 40)})])
        self.assertEqual(ag.shape_issues(dict(POISON(90), iconId=-1, effectEndurance=40), shape, AIL), [])


if __name__ == '__main__':
    unittest.main()
