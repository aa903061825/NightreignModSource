"""Withdrawal must not change any adjacent or conditionally executed source."""
import contextlib, hashlib, io, json, tempfile, unittest
from pathlib import Path
import SourceFunctionPatch as patch

class RemoveAssignmentTests(unittest.TestCase):
    def attempt(self, source, expected=None):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);src=root/'source.hks';src.write_bytes(source.encode())
            config=dict(input=str(src),expectedInputSha256=hashlib.sha256(src.read_bytes()).hexdigest(),
                removeTableAssignments=[dict(table='T',key=255,expectedValueTokens=expected or ['{','FALSE',',','FALSE','}'])])
            req=root/'request.json';req.write_text(json.dumps(config));out=root/'out.hks'
            with contextlib.redirect_stdout(io.StringIO()):patch.run(req,out,root/'report.json')
            return out.read_text()
    def test_preserves_every_other_byte_and_function(self):
        source='T = {}\nfunction F() return 1 end\nT[255] = {FALSE, FALSE}\nT[259] = {TRUE}\n'
        self.assertEqual(self.attempt(source),source.replace('T[255] = {FALSE, FALSE}',''))
    def test_rejects_nested_assignment(self):
        with self.assertRaisesRegex(ValueError,'top-level'):
            self.attempt('T = {}\nif X then\nT[255] = {FALSE, FALSE}\nend\n')
    def test_rejects_stale_value(self):
        with self.assertRaisesRegex(ValueError,'preimage'):
            self.attempt('T = {}\nT[255] = {TRUE, FALSE}\n')
    def test_rejects_duplicate_assignment(self):
        with self.assertRaisesRegex(ValueError,'ambiguous'):
            self.attempt('T = {}\nT[255] = {FALSE, FALSE}\nT[255] = {FALSE, FALSE}\n')
    def test_rejects_shared_line(self):
        with self.assertRaisesRegex(ValueError,'standalone'):
            self.attempt('T = {}\nT[255] = {FALSE, FALSE}; Other()\n')

if __name__=='__main__':unittest.main()
