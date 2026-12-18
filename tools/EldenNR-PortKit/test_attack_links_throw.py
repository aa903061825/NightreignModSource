import hashlib,json,tempfile,unittest
from pathlib import Path
from attack_links import check_attack_links

class Regulation:
    game='nr'
    def __init__(self,behavior=True,attack=True):
        self.rows={('EquipParamWeapon',3800000):{'cells':{'behaviorVariationId':8992}}}
        if behavior:self.rows[('BehaviorParam_PC',108992510)]={'cells':dict(variationId=8992,behaviorJudgeId=510,refType=0,refId=300510)}
        if attack:self.rows[('AtkParam_Pc',300510)]={'cells':{}}
    def fetch(self,wanted):pass
    def get(self,table,id_):return self.rows.get((table,id_))
class Report:
    def __init__(self):self.items=[]
    def add(self,level,*args,**kwargs):self.items.append(level)
class ThrowAttackLinksTests(unittest.TestCase):
    def check(self,reg,event_kinds=None):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);tae=root/'a23.tae';tae.write_bytes(b'typed critical fixture')
            dump=dict(Schema='EldenNR.TaeEventDumpTool.Tae.v1',Input=dict(Path=str(tae),Sha256=hashlib.sha256(tae.read_bytes()).hexdigest()),Tae=dict(Member='a23.tae',Animations=[dict(ID=31700,Events=[dict(Index=0,Type=304,Parameters=dict(BehaviorJudgeID=510))])]))
            (root/'dump.json').write_text(json.dumps(dump))
            entry=dict(weaponId=3800000,eventDump='dump.json',animations=[31700])
            if event_kinds is not None:entry['eventKinds']=event_kinds
            manifest=root/'links.json';manifest.write_text(json.dumps(dict(schema='EldenNR.PortKit.DirectWeaponAttackLinks.v1',entries=[entry])))
            report=Report();check_attack_links(reg,report,manifest);return report.items
    def test_type304_without_type1_parameters_passes(self):self.assertEqual(self.check(Regulation(),['throw']),['PASS'])
    def test_missing_behavior_or_attack_fails(self):
        self.assertIn('FAIL',self.check(Regulation(behavior=False),['throw']))
        self.assertIn('FAIL',self.check(Regulation(attack=False),['throw']))
    def test_default_direct_scope_is_unchanged(self):self.assertEqual(self.check(Regulation()),['FAIL'])
    def test_empty_unknown_and_duplicate_event_kinds_reject(self):
        for kinds in ([],['magic'],['throw','throw']):
            with self.subTest(kinds=kinds),self.assertRaises(ValueError):self.check(Regulation(),kinds)
if __name__=='__main__':unittest.main()
