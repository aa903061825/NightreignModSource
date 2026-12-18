import hashlib,json,tempfile,unittest
from pathlib import Path
import SourceFunctionPatch as P

class AnonymousRelocationTests(unittest.TestCase):
 def test_named_edit_preserves_later_anonymous_callback(self):
  with tempfile.TemporaryDirectory() as temp:
   root=Path(temp);src=root/'in.hks';out=root/'out.hks'
   src.write_text('function First()\n return 1\nend\nregister(function(x) return x + 2 end)\n')
   _,ds=P.parse(src.read_text());d=ds[0]
   config={'input':str(src),'expectedInputSha256':hashlib.sha256(src.read_bytes()).hexdigest(),'functions':[{'name':'First','expectedBodyTokenHash':d['bodyTokenHash'],'prepend':'local added = 3\nlocal second = 4'}]}
   policy=root/'policy.json';policy.write_text(json.dumps(config));P.run(policy,out,root/'report.json')
   _,after=P.parse(out.read_text());self.assertNotEqual(ds[1]['name'],after[1]['name'])
   self.assertEqual(ds[1]['bodyTokenHash'],after[1]['bodyTokenHash'])
   self.assertTrue(out.read_text().endswith('register(function(x) return x + 2 end)\n'))

if __name__=='__main__':unittest.main()
