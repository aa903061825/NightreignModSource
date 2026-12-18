"""Decision-layer regressions plus actual frozen source inputs.

Real binary FAIL/PASS assertions are completed in test_weapon_port_gates_real.py.
"""
import unittest
import tempfile
from unittest.mock import patch
from types import SimpleNamespace
from pathlib import Path
import port_gates as g
import hks_allocation as h

def anim(i,cat=725,imp=None):
    return {'ID':i,'AnimFileName':'Attack','PhysicalImport':{'ImportsHKX':True,'ImportHKXSourceAnimID':(imp or cat)*1000000+i},'ImportedAnimation':None,'Events':[]}

class AnimationDecisions(unittest.TestCase):
    def test_relocated_event_group_keeps_source_equivalent_physical_bank(self):
        source=lambda c:{30000:anim(30000,57)} if c==57 else {}
        target=lambda c:{30000:anim(30000,397)} if c==748 else {}
        nodes=[{'m_animId':30000,'Children':[]}]
        equal=lambda a,b:a==(57,30000) and b==(397,30000)
        self.assertEqual(g.compare_animations(source,target,0,57,748,57,nodes,equal),[])
        self.assertEqual(g.compare_animations(source,target,0,57,748,57,nodes,lambda a,b:False)[0]['check'],'anim-physical-drift')
        missing=g.compare_animations(source,target,0,57,748,57,nodes,equal,source_exists=lambda p:False)
        self.assertIn('anim-physical-drift',[x['check'] for x in missing])

    def test_constant_selected_alias_requires_physical_equivalence(self):
        source=lambda c:{35010:anim(35010,156)}
        target=lambda c:{35010:anim(35010,759)} if c==759 else {}
        nodes=[{'m_animId':759035010,'Children':[]}]
        selected={35010:{(759,35010)}}
        self.assertEqual(g.compare_animations(source,target,257,28,1051,28,nodes,
                         lambda a,b:a==(156,35010) and b==(759,35010),selected_routes=selected),[])
        bad=g.compare_animations(source,target,257,28,1051,28,nodes,lambda a,b:False,selected_routes=selected)
        self.assertEqual(bad[0]['check'],'anim-physical-drift')
        missing=g.compare_animations(source,lambda c:{},257,28,1051,28,nodes,lambda a,b:True,selected_routes=selected)
        self.assertEqual(missing[0]['check'],'anim-missing')
    def test_constant_routes_do_not_borrow_unrelated_global_entry(self):
        source=lambda c:{35505:anim(35505,156)}
        nodes=[{'m_animId':759035010,'Children':[]}]
        got=g.compare_animations(source,lambda c:{},257,28,1051,28,nodes,lambda a,b:True,
                                 selected_routes={35010:{(759,35010)}})
        self.assertEqual([(x['level'],x['check']) for x in got],[('INFO','anim-unreachable')])
    def test_changed_cmsg_checks_only_new_missing_pairs(self):
        old=[{'Name':'Shared','CoreFingerprint':'core','Children':[{'m_animationName':'old_missing','SemanticFingerprint':'same'}]}]
        new=[{'Name':'Shared','CoreFingerprint':'core','Children':old[0]['Children']+[{'m_animationName':'private','SemanticFingerprint':'new'}]}]
        self.assertEqual(g.clip_membership(new,{'private.hkx'},old,set(),strict_changed_nodes=True),[])
        self.assertEqual([x['animationName'] for x in g.clip_membership(new,set(),old,set(),strict_changed_nodes=True)],['private'])
        self.assertEqual(g.clip_membership(new,{'private.hkx','old_missing.hkx'},old,set(),strict_changed_nodes=True),[])
    def test_default_assets_preserves_baseline_and_native_pairs(self):
        old=[{'Name':'Shared','FullFingerprint':'old','CoreFingerprint':'core','Children':[{'m_animationName':'old_missing','SemanticFingerprint':'same'}]}]
        new=[{'Name':'Shared','FullFingerprint':'new','CoreFingerprint':'core','Children':old[0]['Children']+[{'m_animationName':'private','SemanticFingerprint':'new'}]}]
        with tempfile.TemporaryDirectory() as td:
            root=Path(td);candidate=root/'candidate';base=root/'base';native=root/'native'
            for d in (candidate,base,native):
                (d/'chr').mkdir(parents=True);(d/'chr/c0000.behbnd.dcx').touch();(d/'chr/c0000.anibnd.dcx').touch()
            pk=SimpleNamespace(default_target_overlay=lambda:base)
            inventory=lambda path,*a,**kw:dict(Nodes=new if path.parent.parent==candidate else old)
            members=lambda path,*a:{'private.hkx':{}} if path.parent.parent==candidate else {}
            with patch.object(g,'graph_inventory',side_effect=inventory),patch.object(g,'native_animation_root',return_value=native),patch.object(g,'memberlist',side_effect=members):
                result=g.asset_gates(pk,candidate,base,root,skip=('anim-name-encoding','nameid-collision'))
                self.assertEqual(result,[])
                self.assertEqual(g.asset_gates(pk,candidate,base,root,skip=('anim-name-encoding','nameid-collision'),strict_changed_nodes=False),[])
    def test_shared_clip_inheritance_new_routes_and_removed_physical_members(self):
        child=lambda name,fp:{'m_animationName':name,'SemanticFingerprint':fp}
        node=lambda children,core='core':{'Name':'Shared','CoreFingerprint':core,'Children':children}
        old=[node([child('native_missing','old')])]
        new=[node([child('native_missing','old'),child('private_missing','new')])]
        got=g.clip_membership(new,set(),old,set())
        self.assertEqual([x['animationName'] for x in got],['private_missing'])
        self.assertEqual(g.clip_membership(new,{'private_missing.hkx'},old,set()),[])
        self.assertEqual(g.clip_membership(new,{'private_missing.hkx'},old,{'native_missing.hkx'}),[])
    def test_unchanged_pairs_ignore_core_multiplicity_and_child_fingerprint(self):
        child=lambda fp:{'m_animationName':'missing','SemanticFingerprint':fp}
        node=lambda children,core='core':{'Name':'Shared','CoreFingerprint':core,'Children':children}
        old=[node([child('old')])]
        self.assertEqual(g.clip_membership([node([child('changed')])],set(),old),[])
        self.assertEqual(g.clip_membership([node([child('old')],'changed')],set(),old),[])
        self.assertEqual(g.clip_membership([node([child('old'),child('old')])],set(),old),[])
        self.assertEqual(g.clip_membership([node([child('old')])],set(),old+old),[])
        self.assertEqual(g.clip_membership([node([{'m_animationName':'missing'}])],set(),old),[])
    def test_reachable_private_missing_fallback_and_drift(self):
        source=lambda cat:{35010:anim(35010,156)} if cat==257 else {}
        nodes=[{'m_animId':35010,'Children':[]}]
        target=lambda cat:{35010:anim(35010,28)} if cat==28 else {}
        self.assertEqual(g.compare_animations(source,target,257,28,726,28,nodes,lambda a,b:False)[0]['check'],'anim-fallback')
        self.assertEqual(g.compare_animations(source,lambda cat:{},257,28,726,28,nodes,lambda a,b:False)[0]['check'],'anim-missing')
        target=lambda cat:{35010:anim(35010,726)} if cat==726 else {}
        self.assertEqual(g.compare_animations(source,target,257,28,726,28,nodes,lambda a,b:False)[0]['check'],'anim-physical-drift')
        self.assertEqual(g.compare_animations(source,target,257,28,726,28,nodes,lambda a,b:True),[])
    def test_unreachable_and_skill(self):
        source=lambda c:{32310:anim(32310),40000:anim(40000)}
        got=g.compare_animations(source,lambda c:{},716,28,725,28,[],lambda a,b:False)
        self.assertEqual([(x['level'],x['check']) for x in got],[('INFO','anim-unreachable')])
    def test_shared_route_and_import_chain(self):
        source=lambda c:{35010:anim(35010,156)}
        target=lambda c:{35010:anim(35010,156)}
        nodes=[{'m_animId':726035010,'Name':'AttackLeftHeavy2','Children':[{'m_animationName':'a725_035010'}]}]
        self.assertEqual(g.compare_animations(source,target,257,28,726,28,nodes,lambda a,b:True)[0]['check'],'anim-route-shared')
        native=[{'m_animId':35010,'Name':'AttackLeftHeavy2','Children':[{'m_animationName':'a725_035010'}]}]
        self.assertEqual(g.compare_animations(source,target,257,28,0,28,native,lambda a,b:True),[])
        taes={1:{10:{'ImportedAnimation':2000020}},2:{20:anim(20,3)}}
        self.assertEqual(g.resolve_physical(taes.get,1,10),(3,20))
    def test_standard_physical_import_is_direct_even_when_tae_swaps_back(self):
        taes={838:{
            32400:{'PhysicalImport':{'ImportsHKX':True,'ImportHKXSourceAnimID':838032210}},
            32210:{'PhysicalImport':{'ImportsHKX':True,'ImportHKXSourceAnimID':838032400}}}}
        self.assertEqual(g.resolve_physical(taes.get,838,32400),(838,32210))
        self.assertEqual(g.resolve_physical(taes.get,838,32210),(838,32400))
    def test_shared_tae_import_then_standard_hkx_does_not_follow_another_tae(self):
        taes={1:{10:{'ImportedAnimation':2000020}},2:{20:anim(20,3)},3:{20:anim(20,4)}}
        self.assertEqual(g.resolve_physical(taes.get,1,10),(3,20))
    def test_absent_source_hkx_is_reported_without_claiming_equivalence(self):
        source=lambda c:{33250:anim(33250,280)}
        target=lambda c:{33250:anim(33250,273)}
        nodes=[{'m_animId':33250,'Children':[]}]
        unknown=g.compare_animations(source,target,980,20,980,20,nodes,
                                     lambda a,b:False,source_exists=lambda pair:False)
        self.assertEqual([(x['level'],x['check']) for x in unknown],
                         [('FAIL','anim-physical-drift'),('INFO','anim-source-unresolved')])
        selected=g.compare_animations(source,target,980,20,980,20,nodes,
                                      lambda a,b:True,selected_routes={33250:{(980,33250)}},
                                      source_exists=lambda pair:False)
        self.assertEqual([(x['level'],x['check']) for x in selected],
                         [('FAIL','anim-physical-drift'),('INFO','anim-source-unresolved')])
        known=g.compare_animations(source,target,980,20,980,20,nodes,
                                   lambda a,b:False,source_exists=lambda pair:True)
        self.assertEqual([(x['level'],x['check']) for x in known],[('FAIL','anim-physical-drift')])
        missing=g.compare_animations(source,lambda c:{},980,20,980,20,nodes,
                                     lambda a,b:False,source_exists=lambda pair:False)
        self.assertEqual([(x['level'],x['check']) for x in missing],
                         [('FAIL','anim-missing'),('INFO','anim-source-unresolved')])

class HksAndNameIds(unittest.TestCase):
    def test_other_function_parameters_and_table_keys_do_not_declare_globals(self):
        source='function A(Ienv) Ienv(1) end function B() Ienv(1) end'
        self.assertEqual([x['function'] for x in h.undefined_calls(source,'')],['B'])
        self.assertEqual([x['identifier'] for x in h.undefined_calls('t = { Missing = 1 } function B() Missing() end','')],['Missing'])
        self.assertEqual(h.undefined_calls('Api = function() end function B() Api() end',''),[])
    def test_private_category_alias_is_resolved(self):
        native='function Ev(name) ExecEventAllBody(name) end function Old() Ev("Missing") end'
        source=native+' function New() local kind = env(GetEquipWeaponSpecialCategoryNumber,0) if kind == 726 then Ev("Missing") end end'
        self.assertTrue(any(x['level']=='FAIL' and x['function']=='New' for x in h.behavior_events(source,native,None,set())))
    def test_undefined_global_comment_and_member_calls(self):
        native='function Run() env(1) end'
        self.assertEqual(h.undefined_calls('function Run() -- Ienv()\n env(1) print("Ienv()") math.abs(1) end',native),[])
        fail=h.undefined_calls('function Run() Ienv(1) end',native)
        self.assertEqual(fail[0]['identifier'],'Ienv')
    def test_forwarded_event_and_private_branch(self):
        native='function Ev(name) ExecEventAllBody(name) end function Run() Ev("NativeMissing") end'
        source=native+' function Private() if GetEquipType(0,725,726) then Ev("NativeMissing") end end'
        items=h.behavior_events(source,native,None,set())
        self.assertTrue(any(x['level']=='FAIL' and x['function']=='Private' for x in items))
        self.assertTrue(any(x['level']=='WARN' and x['function']=='Run' for x in items))
        self.assertEqual(h.behavior_events(source,native,None,{'NativeMissing'}),[])
    def test_nameid_collision_and_append(self):
        self.assertTrue(g.check_nameids([('CHDFSkillSourceV5',809),('NRAXRightRoute',809)]))
        self.assertTrue(g.check_nameids([('One',1),('One',2)]))
        self.assertTrue(g.check_nameids([('One',1),('Two',2)],[('One',3)]))
        self.assertEqual(g.check_nameids([('One',1),('Two',2)],[('One',1)]),[])
        self.assertEqual(g.nameid_pairs(b'#\x95\r\nNum = 2\r\n1 = "One"\r\n2 = "L Foot_Target"'),[('One',1),('L Foot_Target',2)])

if __name__=='__main__':unittest.main()
