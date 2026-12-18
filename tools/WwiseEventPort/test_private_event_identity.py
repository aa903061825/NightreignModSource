import importlib.util,sys,unittest
from pathlib import Path
from types import SimpleNamespace
P=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('private_closure',P/'Invoke-WwiseTypedPrivateClosure.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
def bank(ids):return SimpleNamespace(hirc={i:SimpleNamespace(object_type=t) for i,t in ids.items()})
class PrivateEventIdentityTests(unittest.TestCase):
 def test_explicit_event_identity_passes(self):m.validate_private_node_map(bank({1:4,2:2}),bank({3:2}),{1:1,2:4},[1])
 def test_undeclared_identity_rejected(self):
  with self.assertRaises(ValueError):m.validate_private_node_map(bank({1:4}),bank({}),{1:1},[])
 def test_action_cannot_preserve_identity(self):
  with self.assertRaises(ValueError):m.validate_private_node_map(bank({1:2}),bank({}),{1:1},[1])
 def test_occupied_target_event_rejected(self):
  with self.assertRaises(ValueError):m.validate_private_node_map(bank({1:4}),bank({1:4}),{1:1},[1])
 def test_duplicate_private_id_rejected(self):
  with self.assertRaises(ValueError):m.validate_private_node_map(bank({1:4,2:2}),bank({}),{1:5,2:5},[])
if __name__=='__main__':unittest.main()
