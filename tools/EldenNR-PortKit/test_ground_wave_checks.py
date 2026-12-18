import unittest
from ground_wave_checks import validate, check

class GroundWaveTests(unittest.TestCase):
    def setUp(self):
        self.wave=dict(receiverId=10,mainArrowId=11,sideArrowId=12,arrowCount=3,
            impactIds=[20,21],attackId=30,radius=5.5,damageCorrection=200,
            statusCorrection=100,pullKnockback=-5,pullSpEffectId=470)
        self.rows={('Bullet',10):dict(HitBulletID=11,intervalCreateBulletId=12),
            ('Bullet',11):dict(numShoot=1),('Bullet',12):dict(numShoot=2),
            ('Bullet',20):dict(atkId_Bullet=30,hitRadius=5.5,hitRadiusMax=5.5,spreadTime=0),
            ('Bullet',21):dict(atkId_Bullet=30,hitRadius=5.5,hitRadiusMax=5.5,spreadTime=0),
            ('AtkParam_Pc',30):dict(**{f'atk{t}Correction':200 for t in ('Phys','Mag','Fire','Thun','Dark')},statusAilmentAtkPowerCorrectRate=100,knockbackDist=-5,spEffectId1=470,isArrowAtk=0)}
        class Candidate:
            def get(_,p,i):return {'cells':self.rows[(p,i)]} if (p,i) in self.rows else None
        self.candidate=Candidate();self.findings=[]
        class Report:
            def add(_,level,code,owner,*args,**kwargs):self.findings.append((code,owner))
        self.report=Report()
    def run_check(self):
        validate([self.wave]);check(self.candidate,self.report,set(self.rows),[self.wave]);return self.findings
    def test_valid_then_wrong_extra_arrow_count(self):
        self.assertEqual(self.run_check(),[])
        self.rows[('Bullet',12)]['numShoot']=3
        self.assertEqual(self.run_check(),[('ground-wave-contract','Bullet:12.numShoot')])
    def test_outward_damage_without_pull_is_rejected(self):
        self.rows[('AtkParam_Pc',30)].update(knockbackDist=1.2,spEffectId1=-1)
        self.assertEqual(len(self.run_check()),2)
    def test_growing_radius_is_rejected(self):
        self.rows[('Bullet',21)].update(hitRadius=10,hitRadiusMax=10,spreadTime=.05)
        self.assertEqual(len(self.run_check()),3)
    def test_one_arrow_requires_no_side_branch(self):
        self.wave.update(arrowCount=1,sideArrowId=-1,impactIds=[20])
        self.rows[('Bullet',10)]['intervalCreateBulletId']=-1
        self.assertEqual(self.run_check(),[])
        self.wave['sideArrowId']=12
        with self.assertRaises(ValueError):validate([self.wave])
    def set_audio(self):
        self.wave['audioRoute']=dict(mainVisualId=40,sideVisualId=41,mainGroundSfxId=100,
            silentGroundSfxId=101,mainFlightSfxId=102,silentFlightSfxId=103)
        self.rows[('Bullet',11)]['sfxId_Bullet']=102
        self.rows[('Bullet',12)]['sfxId_Bullet']=103
        self.rows[('Bullet',20)]['intervalCreateBulletId']=40
        self.rows[('Bullet',21)]['intervalCreateBulletId']=41
        self.rows[('Bullet',40)]=dict(sfxId_Bullet=100,numShoot=1,atkId_Bullet=-1)
        self.rows[('Bullet',41)]=dict(sfxId_Bullet=101,numShoot=1,atkId_Bullet=-1)
    def test_one_audible_main_with_silent_side_routes(self):
        self.set_audio();self.assertEqual(self.run_check(),[])
        self.rows[('Bullet',12)]['sfxId_Bullet']=102
        self.rows[('Bullet',21)]['intervalCreateBulletId']=40
        self.assertEqual(len(self.run_check()),2)
    def test_silent_visual_must_not_damage_or_repeat(self):
        self.set_audio();self.rows[('Bullet',41)].update(atkId_Bullet=30,numShoot=2)
        self.assertEqual(len(self.run_check()),2)
    def test_audio_route_rejects_shared_or_invalid_selectors(self):
        self.set_audio();self.wave['audioRoute']['silentGroundSfxId']=100
        with self.assertRaises(ValueError):validate([self.wave])
        self.wave['audioRoute']['silentGroundSfxId']=101
        self.wave['audioRoute']['sideVisualId']=False
        with self.assertRaises(ValueError):validate([self.wave])
    def test_one_arrow_audio_has_no_side_visual(self):
        self.set_audio();self.wave.update(arrowCount=1,sideArrowId=-1,impactIds=[20])
        self.wave['audioRoute']['sideVisualId']=-1
        self.rows[('Bullet',10)]['intervalCreateBulletId']=-1
        self.assertEqual(self.run_check(),[])

if __name__=='__main__':unittest.main()
