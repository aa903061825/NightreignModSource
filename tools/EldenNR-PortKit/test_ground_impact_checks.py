import unittest
import tempfile
import hashlib
from pathlib import Path
from ground_impact_checks import check


class Candidate:
    def __init__(self):
        self.rows = {10: {'cells': dict(isPenetrateChr=1, isPenetrateObj=1,
            isPenetrateMap=0, isAttackSFX=0, isDisableHitSfx_byChrAndObj=1,
            homingAngle=0, HitBulletID=20, sfxId_Bullet=30, sfxId_Hit=40, life=3)},
            20: {'cells': dict(sfxId_Bullet=-1, isEndlessHit=0,
            dmgHitRecordLifeTime=0, intervalCreateBulletId=-1, HitBulletID=-1,
            life=.05, **{'spEffectId'+str(i):0 for i in range(5)})}}
    def get(self, param, id): return self.rows.get(id)


class Report:
    def __init__(self):self.items=[]
    def add(self, level, code, owner, *args, **kwargs):self.items.append((level, code, owner))


class GroundImpactTests(unittest.TestCase):
    def setUp(self):
        self.candidate=Candidate();self.report=Report();self.nodes={('Bullet',10),('Bullet',20)}
        self.profile=dict(schema='EldenNR.GroundImpactProfile.v1',minimumArrowLife=3,
            maximumImpactLife=.05,arrows=[dict(id=10,impactId=20,flightSfxId=30,hitSfxId=40,terminalImpact=True)])
    def run_check(self):check(self.candidate,self.report,self.nodes,self.profile);return self.report.items
    def test_valid_ground_contract(self):self.assertEqual(self.run_check(),[])
    def test_actor_collision_and_missing_impact_are_rejected(self):
        self.candidate.rows[10]['cells'].update(isPenetrateChr=0,sfxId_Hit=-1)
        self.assertEqual(len(self.run_check()),2)
    def test_damage_volume_cannot_own_visual_or_repeat(self):
        self.candidate.rows[20]['cells'].update(sfxId_Bullet=40,life=1,intervalCreateBulletId=99)
        self.assertEqual(len(self.run_check()),3)
    def test_selected_rows_must_be_in_actual_closure(self):
        self.nodes.remove(('Bullet',20));self.assertEqual(self.run_check()[0][1],'ground-impact-scope')
    def test_duplicate_and_unknown_profile_fields_rejected(self):
        self.profile['arrows'].append(dict(self.profile['arrows'][0]))
        self.assertEqual(self.run_check()[0][1],'ground-impact-profile')
    def test_invalid_bounds_rejected(self):
        self.profile['maximumImpactLife']=float('nan')
        self.assertEqual(self.run_check()[0][1],'ground-impact-profile')
    def test_ground_declaration_rejects_unbound_enum_assumption(self):
        self.profile['terrainCollisionOnly']=True
        self.candidate.rows[10]['cells']['launchConditionType']=255
        self.assertEqual(self.run_check()[0][1], 'ground-impact-profile')
    def test_real_native_constructor_and_impact_conditions(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'native.bin';p.write_bytes(b'native-fixture')
            self.profile.update(terrainCollisionOnly=True,nativeTriggerSource=dict(regulationPath=str(p),sha256=hashlib.sha256(p.read_bytes()).hexdigest(),arrowBulletId=60,impactParentBulletId=61,impactBulletId=62))
            class Native:
                def fetch(self,wanted):assert wanted=={'Bullet':{60,61,62}}
                def get(self,param,id):return {'cells':{60:dict(launchConditionType=0),61:dict(HitBulletID=62),62:dict(launchConditionType=5)}[id]}
            self.candidate.rows[10]['cells']['launchConditionType']=0
            self.candidate.rows[20]['cells']['launchConditionType']=5
            check(self.candidate,self.report,self.nodes,self.profile,lambda *args:Native())
            self.assertEqual(self.report.items,[])
            self.report=Report();self.candidate.rows[10]['cells']['launchConditionType']=255;self.candidate.rows[20]['cells']['launchConditionType']=254
            check(self.candidate,self.report,self.nodes,self.profile,lambda *args:Native())
            self.assertEqual(len(self.report.items),2)
    def test_collision_declaration_cannot_be_false(self):
        self.profile['terrainCollisionOnly']=False
        self.assertEqual(self.run_check()[0][1], 'ground-impact-profile')
    def separate_visual(self):
        self.profile.update(schema='EldenNR.GroundImpactProfile.v2', minimumVisualLife=2,
            intervalBranches=[dict(carrierId=20,childId=50)])
        self.profile['arrows'][0].update(hitSfxId=-1,visualId=50,visualSfxId=40)
        self.candidate.rows[10]['cells']['sfxId_Hit']=-1
        self.candidate.rows[20]['cells'].update(intervalCreateBulletId=50,
            intervalCreateWaitTime=0,intervalCreateTimeMin=.03,intervalCreateTimeMax=.03)
        self.candidate.rows[50]={'cells':dict(atkId_Bullet=-1,sfxId_Bullet=40,sfxId_Hit=-1,
            sfxPostureType=1,HitBulletID=-1,intervalCreateBulletId=-1,initVellocity=0,
            gravityInRange=0,gravityOutRange=0,FollowType=0,EmittePosType=0,
            isPenetrateChr=1,isPenetrateObj=1,isPenetrateMap=1,hitRadius=0,
            isEndlessHit=0,spEffectIDForShooter=-1,life=2.1,**{'spEffectId'+str(i):0 for i in range(5)})}
        self.nodes.add(('Bullet',50))
    def test_separate_visual_valid_contract(self):
        self.separate_visual();self.assertEqual(self.run_check(),[])
    def test_visual_cannot_damage_or_end_with_damage(self):
        self.separate_visual();self.candidate.rows[50]['cells'].update(atkId_Bullet=999,life=.05)
        self.assertEqual(len(self.run_check()),2)
    def test_interval_must_complete_inside_short_carrier(self):
        self.separate_visual();self.candidate.rows[20]['cells'].update(intervalCreateTimeMin=.2,intervalCreateTimeMax=.2)
        self.assertEqual(self.run_check()[0][1],'ground-interval-window')
    def test_interval_cannot_fit_two_complete_cycles(self):
        self.separate_visual();self.candidate.rows[20]['cells'].update(intervalCreateTimeMin=.02,intervalCreateTimeMax=.02)
        self.assertEqual(self.run_check()[0][1],'ground-interval-window')
    def test_unknown_profile_field_rejected(self):
        self.profile['unexpected']=True
        self.assertEqual(self.run_check()[0][1],'ground-impact-profile')
    def test_declared_hit_layer_is_not_a_full_ground_producer(self):
        self.separate_visual()
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'native.bin';p.write_bytes(b'native-fixture')
            self.profile['visualSource']=dict(regulationPath=str(p),sha256=hashlib.sha256(p.read_bytes()).hexdigest(),producerBulletId=60,fxrId=71)
            class Native:
                def fetch(self,wanted):
                    assert wanted == {'Bullet': {60}}
                def get(self,param,id): return {'cells':dict(sfxId_Bullet=70,sfxId_Hit=71)}
            check(self.candidate,self.report,self.nodes,self.profile,lambda *args:Native())
            self.assertEqual(self.report.items[0][1],'ground-visual-source')
            self.profile['visualSource']['fxrId']=70
            self.report=Report()
            check(self.candidate,self.report,self.nodes,self.profile,lambda *args:Native())
            self.assertEqual(self.report.items,[])
    def test_changed_native_source_is_rejected(self):
        self.separate_visual()
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'native.bin';p.write_bytes(b'changed')
            self.profile['visualSource']=dict(regulationPath=str(p),sha256='0'*64,producerBulletId=60,fxrId=70)
            check(self.candidate,self.report,self.nodes,self.profile,lambda *args:None)
            self.assertEqual(self.report.items[0][1],'ground-visual-source')


if __name__=='__main__':unittest.main()
