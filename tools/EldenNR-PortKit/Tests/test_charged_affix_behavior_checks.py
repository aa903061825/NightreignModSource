import copy
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from charged_affix_behavior_checks import check, SCHEMA

class Candidate:
    def __init__(self, rows): self.rows = rows
    def fetch(self, wanted): pass
    def get(self, param, rid):
        rows = self.rows.get((param, rid), [])
        return rows[0] if rows else None

class Report:
    def __init__(self): self.items = []
    def add(self, level, name, obj, message, **detail):
        self.items.append(dict(level=level, name=name, obj=obj, message=message, **detail))

def row(**c): return [{'cells':c}]

class AffixBehaviorTests(unittest.TestCase):
    def setUp(self):
        self.rows = {('EquipParamWeapon', 7260000):row(behaviorVariationId=2151,heroBehaviorVariationID=2150),
                     ('BehaviorParam_PC', 902151085):row(refType=1,refId=98881510),
                     ('Bullet',98881510):row(atkId_Bullet=7),
                     ('AtkParam_Pc',7):row(selfTarget=1,friendlyTarget=0,opposeTarget=0)}
        self.binding = dict(weaponId=7260000,mode='ordinary',variation=2151,judge=9085,state=2221,expectedBullet=98881510)
    def run_check(self, rows=None, bindings=None):
        report=Report()
        check(Candidate(self.rows if rows is None else rows),report,
              {'schema':SCHEMA,'bindings':[self.binding] if bindings is None else bindings})
        return report.items
    def test_native_complete_path(self):
        self.assertEqual([x['level'] for x in self.run_check()], ['PASS'])
    def test_reported_v4_missing_behavior(self):
        del self.rows['BehaviorParam_PC',902151085]
        result=self.run_check()
        self.assertEqual(result[0]['level'],'FAIL')
        self.assertEqual(result[0]['behaviorRow'],902151085)
    def test_hero_variation_is_bound_separately(self):
        self.binding.update(mode='hero',variation=2150)
        self.assertEqual(self.run_check()[0]['level'],'FAIL')
        self.rows['BehaviorParam_PC',902150085]=self.rows['BehaviorParam_PC',902151085]
        self.assertEqual(self.run_check()[0]['level'],'PASS')
    def test_stale_variation_fails(self):
        self.binding['variation']=2100
        self.assertEqual(self.run_check()[0]['level'],'FAIL')
    def test_missing_or_duplicate_bullet(self):
        for count in [0,2]:
            with self.subTest(count=count):
                rows=copy.deepcopy(self.rows)
                rows['Bullet',98881510]=rows['Bullet',98881510]*count
                self.assertEqual(self.run_check(rows)[0]['level'],'FAIL')
    def test_wrong_behavior_type_or_target(self):
        for fields in [dict(refType=0,refId=98881510),dict(refType=1,refId=123)]:
            self.rows['BehaviorParam_PC',902151085]=row(**fields)
            self.assertEqual(self.run_check()[0]['level'],'FAIL')
    def test_enemy_only_preparation_rejected(self):
        self.rows['AtkParam_Pc',7]=row(selfTarget=0,friendlyTarget=0,opposeTarget=1)
        self.assertEqual(self.run_check()[0]['level'],'FAIL')
    def test_empty_duplicate_and_invalid_profiles(self):
        for bindings in [[],[self.binding,self.binding],[dict(self.binding,judge=105)]]:
            with self.subTest(bindings=bindings):
                self.assertTrue(any(x['level']=='FAIL' for x in self.run_check(bindings=bindings)))
    def test_inherited_hero_variation(self):
        self.binding['mode']='hero'
        self.rows['EquipParamWeapon',7260000][0]['cells']['heroBehaviorVariationID']=-1
        self.assertEqual(self.run_check()[0]['level'],'PASS')

if __name__=='__main__': unittest.main()
