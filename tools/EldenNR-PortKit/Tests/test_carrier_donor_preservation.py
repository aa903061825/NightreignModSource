import copy,sys,unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parents[1]))
from sync import carrier_donor_preserved
class Reg:
    def __init__(self,rows):self.rows={key:[{'cells':cells}] for key,cells in rows.items()}
    def fetch(self,wanted):pass
    def get(self,t,i):return self.rows.get((t,i),[None])[0]
    def column(self,t,fields):return [{'id':i,'cells':v[0]['cells']} for (tt,i),v in self.rows.items() if tt==t]
class PK:
    @staticmethod
    def parse_root(key):a,b=key.split(':');return a,int(b)
class DonorPreservationTests(unittest.TestCase):
    def fixture(self):
        shared={('AttachEffectTableParam',30):{'attachEffectId':40,'chanceWeight':100},('AttachEffectParam',40):{'onHitSpEffect':50},('SpEffectParam',50):{'poizonAttackPower':20,'cycleOccurrenceSpEffectId':-1}}
        b=Reg({**shared,('EquipParamWeapon',200):{'rarity':2,'wepType':35},('EquipParamCustomWeapon',200):{'targetWeaponId':200,'swordArtsTableId':8,'attachEffectTableId_1':30,'attachEffectTableId_2':-1}})
        c=Reg(copy.deepcopy({**shared,('EquipParamWeapon',100):{'rarity':2,'wepType':35},('EquipParamCustomWeapon',100):{'targetWeaponId':100,'swordArtsTableId':9,'attachEffectTableId_1':30,'attachEffectTableId_2':60}}))
        chain=dict(carrierId=100,occurrence=0,slot='attachEffectTableId_1',tableId=30,attachEffectId=40)
        return b,c,chain,{'EquipParamWeapon:100':'EquipParamWeapon:200'}
    def prove(self,b,c,chain,donors):return carrier_donor_preserved(PK,c,b,100,chain,donors,{'SpEffectParam:50'})
    def test_exact_native_chain_and_owned_new_slot(self):
        b,c,chain,donors=self.fixture();self.assertTrue(self.prove(b,c,chain,donors))
        chain['slot']='attachEffectTableId_2';self.assertFalse(self.prove(b,c,chain,donors))
    def test_no_donor_or_changed_quality(self):
        b,c,chain,donors=self.fixture();self.assertFalse(self.prove(b,c,chain,{}))
        c.get('EquipParamWeapon',100)['cells']['rarity']=1;self.assertFalse(self.prove(b,c,chain,donors))
    def test_changed_pool_leaf_or_downstream_effect_is_not_inherited(self):
        for table,rid,field in [('AttachEffectTableParam',30,'chanceWeight'),('AttachEffectParam',40,'onHitSpEffect'),('SpEffectParam',50,'poizonAttackPower')]:
            b,c,chain,donors=self.fixture();c.get(table,rid)['cells'][field]+=1;self.assertFalse(self.prove(b,c,chain,donors))
    def test_existing_weapon_tier_change_uses_same_rarity_native_carrier(self):
        #  Scorpion's Stinger gold->purple: weapon already in base, no donor, carrier copied from a purple native.
        shared={('AttachEffectTableParam',30):{'attachEffectId':40,'chanceWeight':100},('AttachEffectParam',40):{'onHitSpEffect':50},('SpEffectParam',50):{'poizonAttackPower':20}}
        native={('EquipParamWeapon',20000):{'rarity':2,'wepType':35},('EquipParamCustomWeapon',20060):{'targetWeaponId':20000,'swordArtsTableId':8,'attachEffectTableId_1':30,'attachEffectTableId_2':-1}}
        b=Reg({**shared,**native,('EquipParamWeapon',10000):{'rarity':3,'wepType':35},('EquipParamCustomWeapon',10060):{'targetWeaponId':10000,'swordArtsTableId':9,'attachEffectTableId_1':70,'attachEffectTableId_2':-1}})
        c=Reg(copy.deepcopy({**shared,**native,('EquipParamWeapon',10000):{'rarity':2,'wepType':35},('EquipParamCustomWeapon',10060):{'targetWeaponId':10000,'swordArtsTableId':9,'attachEffectTableId_1':30,'attachEffectTableId_2':-1}}))
        chain=dict(carrierId=10060,occurrence=0,slot='attachEffectTableId_1',tableId=30,attachEffectId=40)
        prove=lambda:carrier_donor_preserved(PK,c,b,10000,chain,{},{'SpEffectParam:50'})
        self.assertTrue(prove())
        c.get('EquipParamWeapon',10000)['cells']['rarity']=3;self.assertFalse(prove())
        del b.rows[('EquipParamWeapon',10000)];c.get('EquipParamWeapon',10000)['cells']['rarity']=2;self.assertFalse(prove())
if __name__=='__main__':unittest.main()
