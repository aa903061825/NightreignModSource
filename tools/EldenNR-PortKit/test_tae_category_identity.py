import unittest
import port_gates as g


def weapon(number,category,motion):
    return {'id':number,'cells':{'spAtkcategory':category,'wepmotionCategory':motion}}


class CategoryIdentity(unittest.TestCase):
    def test_mixed_greatsword_shield_fails_and_migration_passes(self):
        rows=[weapon(3550000,397,25),weapon(62500000,397,57)]
        before=g.tae_category_identity_issues({397},{25,57},rows,audit_all=True)
        self.assertEqual(before[0]['category'],397)
        self.assertEqual(before[0]['motionCategories'],[25,57])
        moved=[weapon(3550000,397,25),weapon(62500000,399,57)]
        self.assertEqual(g.tae_category_identity_issues({399},{25,57},moved,audit_all=True),[])

    def test_new_tae_cannot_claim_old_weapon_or_hks_identity(self):
        rows=[weapon(62500000,397,57)]
        prior=[weapon(3550000,397,25)]
        for hks,base in [({},prior),({397:[]},[]),({397:[]},prior)]:
            with self.subTest(hks=bool(hks),weapons=bool(base)):
                result=g.tae_category_identity_issues({397},set(),rows,set(),base,hks,
                    [('EquipParamWeapon',62500000)])
                self.assertEqual(len(result),1)
                self.assertEqual(result[0]['level'],'FAIL')
        self.assertEqual(g.tae_category_identity_issues({399},set(),[weapon(62500000,399,57)],
            set(),prior,{397:[]},[('EquipParamWeapon',62500000)]),[])

    def test_native_category_and_existing_own_consumer(self):
        mixed=[weapon(1,25,25),weapon(2,25,57)]
        self.assertEqual(g.tae_category_identity_issues({25},{25},mixed,audit_all=True),[])
        own=[weapon(1,397,25)]
        self.assertEqual(g.tae_category_identity_issues({397},set(),own,set(),own,{},
            [('EquipParamWeapon',1)]),[])

    def test_scoped_repair_excludes_unrelated_inherited_category(self):
        rows=[weapon(6040000,27,27),weapon(3550000,397,25),weapon(62500000,397,57)]
        self.assertEqual(g.tae_category_identity_issues({27,397},{27},rows,{27,397},rows,{},
            [('EquipParamWeapon',6040000)]),[])
        # The explicit global audit must continue reporting the old conflict.
        issues=g.tae_category_identity_issues({27,397},{27},rows,{27,397},rows,{},
            [('EquipParamWeapon',6040000)],audit_all=True)
        self.assertEqual(issues[0]['category'],397)

    def test_selected_inherited_mixed_category_still_fails(self):
        rows=[weapon(3550000,397,25),weapon(62500000,397,57)]
        issues=g.tae_category_identity_issues({397},set(),rows,{397},rows,{},
            [('EquipParamWeapon',62500000)])
        self.assertEqual(issues[0]['motionCategories'],[25,57])

    def test_new_mixed_category_still_fails_without_selected_weapon(self):
        rows=[weapon(3550000,397,25),weapon(62500000,397,57)]
        issues=g.tae_category_identity_issues({397},set(),rows,set(),[],{},
            [('SwordArtsParam',1026)])
        self.assertEqual(issues[0]['category'],397)

    def test_native_dangling_pair_and_new_missing_pair(self):
        native=[{'Name':'Native','Children':[{'m_animationName':'a999_090101'}]}]
        candidate=native+[{'Name':'Private','Children':[{'m_animationName':'a841_040000'}]}]
        result=g.clip_membership(candidate,set(),native_nodes=native,audit_all=True)
        self.assertEqual([(r['object'],r['animationName'])for r in result],
                         [('Private','a841_040000')])
        self.assertEqual(g.clip_membership(candidate,{'a841_040000.hkx'},native_nodes=native,audit_all=True),[])

    def test_logical_name_resolved_through_tae_header(self):
        candidate=[{'Name':'Private','Children':[{'m_animationName':'a891_037130'}]}]
        taes=lambda c:{37130:{'PhysicalImport':{'ImportsHKX':True,'ImportHKXSourceAnimID':998137130}}} if c==891 else {}
        resolve=lambda n:g.clip_name(g.resolve_physical(taes,int(n[1:4]),int(n[5:])))
        self.assertEqual(g.clip_membership(candidate,{'a998_137130.hkx'},audit_all=True,resolve=resolve),[])
        self.assertEqual(len(g.clip_membership(candidate,set(),audit_all=True,resolve=resolve)),1)

    def test_affinity_scope_uses_actual_origin_links(self):
        class Reg:
            def column(self,param,fields):
                return [
                    {'id':10510000,'cells':{'originEquipWep':10510000}},
                    {'id':10510100,'cells':{'originEquipWep':10510000}},
                    {'id':10510200,'cells':{'originEquipWep':9990000}},
                ]
        scope=g.category_identity_scope(Reg(),Reg(),[('EquipParamWeapon',10510000)])
        self.assertIn(('EquipParamWeapon',10510100),scope)
        self.assertNotIn(('EquipParamWeapon',10510200),scope)
        rows=[weapon(10510000,122,24),weapon(10510100,122,24)]
        self.assertEqual(g.tae_category_identity_issues({122},set(),rows,set(),rows,{},scope),[])
        unrelated=rows+[weapon(10510200,122,24)]
        issues=g.tae_category_identity_issues({122},set(),unrelated,set(),unrelated,{},scope)
        self.assertEqual(issues[0]['baseConsumers'],[10510200])


if __name__=='__main__': unittest.main()
