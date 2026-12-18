"""Real-file catalog regressions; no game launch or source writes."""
import copy, json, unittest
from pathlib import Path
from compare import Index
from identity_rules import attach_replacement_target
ROOT=Path(__file__).resolve().parents[2]
def read(p):return json.loads(p.read_text('utf-8-sig'))
class IdentityRegression(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  cls.items={i['sourceId']:i for i in read(ROOT/'Catalogs/ERR/catalog.json')['items'] if i['table']=='EquipParamWeapon'}
  cls.indices={r:Index(read(ROOT/f'Catalogs/ERR/comparison-{r}.json')) for r in ('native','current')}
 def test_exact_native_rotten_root(self):
  for x in self.indices.values():self.assertEqual(x.match(self.items[23150000])['rowId'],23150000)
 def test_affinity_is_not_rotten_root(self):
  self.assertNotEqual(self.indices['current'].match(self.items[23150000])['rowId'],23041700)
 def test_missing_root_never_falls_back_to_affinity(self):
  x=copy.deepcopy(self.indices['current']);del x.rows['EquipParamWeapon'][23150000]
  result=x.match(self.items[23150000]);self.assertFalse(result['exists'])
  self.assertIsNone(result['rowId']);self.assertEqual(result['requiredTargetId'],23150000)
 def test_source_identity_guard(self):
  item=copy.deepcopy(self.items[23150000]);item['sourceFields']['equipModelId']=754
  with self.assertRaises(ValueError):self.indices['current'].match(item)
 def test_target_identity_guard(self):
  x=copy.deepcopy(self.indices['current']);x.rows['EquipParamWeapon'][23150000]['cells']['equipModelId']=754
  with self.assertRaises(ValueError):x.match(self.items[23150000])
 def test_replacement_not_equivalence(self):
  item=copy.deepcopy(self.items[23160000]);x=self.indices['current'];attach_replacement_target(x,item)
  self.assertEqual(item['implementationTarget']['weaponId'],7250000)
  self.assertTrue(item['implementationTarget']['definitionVerified'])
  self.assertFalse(item['implementationTarget']['gameplayAccepted'])
  self.assertNotEqual(x.match(item)['rowId'],7250000)

