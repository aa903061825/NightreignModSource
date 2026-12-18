import contextlib
import hashlib
import io
import json
import tempfile
import unittest
from pathlib import Path
import SourceFunctionPatch as patch


class FunctionReplacementTests(unittest.TestCase):
    source = 'prefix=1\r\nfunction Target(...)\r\n    return 1\r\nend\r\n-- unchanged\r\nfunction Other() return 2 end\r\n'

    def contract(self):
        d = patch.parse(self.source)[1][0]
        return {'expectedInputSha256': hashlib.sha256(self.source.encode()).hexdigest(),
                'functions': [{'name': 'Target', 'expectedBodyTokenHash': d['bodyTokenHash'],
                               'replacementSource': 'function Target(x)\n return x\nend',
                               'expectedAfterSignatureTokens': ['function','Target','(','x',')']}],
                'addedFunctions': [{'name':'Helper','expectedAbsent':True,
                                   'source':'function Helper(x) return x end',
                                   'insertBefore':'Target','expectedAnchorBodyTokenHash':d['bodyTokenHash']}]}

    def run_contract(self, c):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root/'input.hks').write_bytes(self.source.encode())
            c['input'] = str(root/'input.hks')
            (root/'contract.json').write_text(json.dumps(c), encoding='utf-8')
            with contextlib.redirect_stdout(io.StringIO()):
                patch.run(root/'contract.json',root/'output.hks',root/'report.json')
            return (root/'output.hks').read_bytes().decode(),json.loads((root/'report.json').read_text())

    def test_replaces_inserts_and_preserves_unselected_bytes(self):
        out,report = self.run_contract(self.contract())
        self.assertEqual([d['name'] for d in patch.parse(out)[1]], ['Helper','Target','Other'])
        before = patch.extract_function_source(self.source,'Target')
        replacement = 'function Helper(x) return x end\n\nfunction Target(x)\n return x\nend'
        self.assertEqual(out, self.source.replace(before,replacement))
        self.assertTrue(report['nonselectedSourceBytesPreserved'])

    def test_signature_change_needs_exact_contract(self):
        c=self.contract();del c['functions'][0]['expectedAfterSignatureTokens']
        with self.assertRaisesRegex(ValueError,'signature change'):self.run_contract(c)

    def test_stale_anchor_rejected(self):
        c=self.contract();c['addedFunctions'][0]['expectedAnchorBodyTokenHash']='0'*64
        with self.assertRaisesRegex(ValueError,'anchor'):self.run_contract(c)

    def test_wrong_replacement_identity_rejected(self):
        c=self.contract();c['functions'][0]['replacementSource']='function Wrong(x) return x end'
        with self.assertRaisesRegex(ValueError,'selected name'):self.run_contract(c)

    def test_extraction_is_byte_exact_and_hash_guarded(self):
        body=patch.extract_function_source(self.source,'Target')
        self.assertEqual(body,'function Target(...)\r\n    return 1\r\nend')
        with self.assertRaisesRegex(ValueError,'preimage'):patch.extract_function_source(self.source,'Target','0'*64)
        with self.assertRaisesRegex(ValueError,'unique'):patch.extract_function_source(self.source,'Missing')

if __name__=='__main__':unittest.main()
