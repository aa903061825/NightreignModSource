import hashlib,json,tempfile,unittest
from pathlib import Path
import SourceFunctionPatch as patch

class GlobalNumberTests(unittest.TestCase):
 def run_case(self,source,before='0.35',after='0.2'):
  with tempfile.TemporaryDirectory() as directory:
   root=Path(directory);src=root/'in.hks';src.write_text(source,encoding='utf8')
   config=root/'plan.json';config.write_text(json.dumps({'input':str(src),'expectedInputSha256':hashlib.sha256(src.read_bytes()).hexdigest(),'globalNumberEdits':[{'name':'RATE','before':before,'after':after}]}))
   patch.run(config,root/'out.hks',root/'report.json')
   return (root/'out.hks').read_text()
 def test_preserves_other_source(self):
  source='-- RATE = 0.35\nRATE = 0.35\nfunction f() return RATE end\n'
  self.assertEqual(self.run_case(source),source.replace('\nRATE = 0.35','\nRATE = 0.2'))
 def test_rejects_unsafe_selectors(self):
  for source in ['RATE = 0.3\n','RATE = 0.35\nRATE = 0.35\n','function f()\nRATE = 0.35\nend\n','if true then\nRATE = 0.35\nend\n','local RATE = 0.35\n','RATE = 0.35 + 1\n']:
   with self.subTest(source=source),self.assertRaises(ValueError):self.run_case(source)
 def test_rejects_expressions(self):
  for after in ['0.2 + 1','nan','inf']:
   with self.subTest(after=after),self.assertRaises(ValueError):self.run_case('RATE = 0.35\n',after=after)

if __name__=='__main__':unittest.main()
