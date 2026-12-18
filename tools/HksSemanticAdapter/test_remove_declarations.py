"""Fail-closed source removal contracts and duplicate occurrence preservation."""
import contextlib,hashlib,io,json,tempfile,unittest
from pathlib import Path
import SourceFunctionPatch as patch

class RemovalTests(unittest.TestCase):
 def execute(self,source,setup):
  with tempfile.TemporaryDirectory() as folder:
   root=Path(folder);src=root/'in.hks';src.write_text(source,'utf-8')
   config=dict(input=str(src),expectedInputSha256=hashlib.sha256(src.read_bytes()).hexdigest(),functions=[])
   setup(config,patch.parse(source)[1]);cp=root/'config.json';cp.write_text(json.dumps(config),'utf-8')
   with contextlib.redirect_stdout(io.StringIO()):patch.run(cp,root/'out.hks',root/'report.json')
   return (root/'out.hks').read_text('utf-8'),json.loads((root/'report.json').read_text('utf-8'))
 def test_remove_first_occurrence_then_edit_second(self):
  def setup(c,d):
   c['removeFunctions']=[dict(name='F',expectedBodyTokenHash=d[0]['bodyTokenHash'])]
   c['functions']=[dict(name='F',occurrence=1,expectedBodyTokenHash=d[1]['bodyTokenHash'],tokenEdits=[dict(beforeTokens=['return','2'],afterSource='return 3')])]
  out,r=self.execute('function F() return 1 end\nfunction F() return 2 end\n',setup)
  self.assertNotIn('return 1',out);self.assertIn('return 3',out);self.assertTrue(r['unselectedFunctionBodiesUnchanged'])
 def test_scalar_removal_preserves_unrelated_bytes(self):
  source='FLAG = FALSE\n-- retained\nfunction F() return 2 end\n'
  out,r=self.execute(source,lambda c,d:c.update(removeGlobalAssignments=[dict(name='FLAG',expectedValue='FALSE')]))
  self.assertEqual(out,'\n-- retained\nfunction F() return 2 end\n')
 def test_rejects_stale_function(self):
  with self.assertRaisesRegex(ValueError,'preimage differs'):
   self.execute('function F() return 1 end',lambda c,d:c.update(removeFunctions=[dict(name='F',expectedBodyTokenHash='0'*64)]))
 def test_rejects_edit_remove_overlap(self):
  def setup(c,d):
   op=dict(name='F',expectedBodyTokenHash=d[0]['bodyTokenHash']);c['functions']=[op];c['removeFunctions']=[op]
  with self.assertRaisesRegex(ValueError,'overlaps'):self.execute('function F() return 1 end',setup)
 def test_rejects_nested_function_removal(self):
  with self.assertRaisesRegex(ValueError,'Nested function removal'):
   self.execute('function F() function G() return 1 end end',lambda c,d:c.update(removeFunctions=[dict(name='F',expectedBodyTokenHash=d[0]['bodyTokenHash'])]))
 def test_rejects_conditional_or_multistatement_scalar(self):
  for source in ['if true then\nFLAG = FALSE\nend','FLAG = FALSE; OTHER = 1']:
   with self.assertRaises(ValueError):self.execute(source,lambda c,d:c.update(removeGlobalAssignments=[dict(name='FLAG',expectedValue='FALSE')]))
 def test_rejects_ambiguous_scalar(self):
  with self.assertRaisesRegex(ValueError,'ambiguous'):
   self.execute('FLAG = FALSE\nFLAG = FALSE\n',lambda c,d:c.update(removeGlobalAssignments=[dict(name='FLAG',expectedValue='FALSE')]))
if __name__=='__main__':unittest.main()
