"""Focused offline tests for HKS integer representation; no game process used."""
import tempfile
import unittest
from pathlib import Path
from AuditNumericIds import audit

class NumericIdTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.root=Path(self.tmp.name)
        self.source=self.root/'input.hks';self.reference=self.root/'native.hks'
        header=bytearray(0xEE);header[:12]=bytes.fromhex('1b4c7561510e000408040400')
        self.reference.write_bytes(header)
    def tearDown(self):self.tmp.cleanup()
    def check(self,text,policy=None):
        self.source.write_text(text,encoding='utf8');before=self.source.read_bytes()
        result=audit(self.source,self.reference,policy or {'functions':['F']})
        self.assertEqual(self.source.read_bytes(),before)
        return result
    def test_exact_low_and_limit(self):
        r=self.check('function F() return 12002003, 16777216 end')
        self.assertEqual(r['status'],'PASS');self.assertEqual(r['numberBytes'],4)
    def test_large_rounded_id(self):
        r=self.check('function F() return 99981001 end')
        self.assertEqual(r['status'],'FAIL');self.assertEqual(r['failures'][0]['represented'],99981000)
    def test_large_exact_multiple(self):
        self.assertEqual(self.check('function F() return 99070200 end')['status'],'PASS')
    def test_arithmetic_domain_collision(self):
        r=self.check('function F() return 99070200 end',{'functions':['F'],'offsetDomains':[{'base':99070200,'minimum':0,'maximum':15}]})
        self.assertEqual(r['status'],'FAIL');self.assertFalse(r['offsetDomains'][0]['unique'])
    def test_safe_arithmetic_domain(self):
        r=self.check('function F() return 12000000 end',{'functions':['F'],'offsetDomains':[{'base':12000000,'minimum':0,'maximum':2031}]})
        self.assertEqual(r['status'],'PASS');self.assertTrue(r['offsetDomains'][0]['unique'])
    def test_scope_excludes_unchanged_function(self):
        self.assertEqual(self.check('function F() return 12000102 end\nfunction G() return 99981001 end')['status'],'PASS')
    def test_missing_scope_rejected(self):
        with self.assertRaises(ValueError):self.check('function G() return 1 end')
    def test_double_precision_reference(self):
        b=bytearray(self.reference.read_bytes());b[10]=8;self.reference.write_bytes(b)
        self.assertEqual(self.check('function F() return 99981001 end')['status'],'PASS')
    def test_comments_strings_not_integer_tokens(self):
        self.assertEqual(self.check('function F() -- 99981001\n return "99981001" end')['status'],'PASS')
    def test_private_tail_top_level_optional(self):
        text='local marker = 42652013\nfunction F() return 1 end'
        self.assertEqual(self.check(text)['status'],'PASS')
        result=self.check(text,{'functions':['F'],'includeTopLevel':True})
        self.assertEqual(result['status'],'FAIL')
        self.assertEqual(result['failures'][0]['function'],'<top-level>')
    def test_chdf_request_and_selection_precision(self):
        result=self.check('function F() return 42652015, 42652013, 8984011 end')
        self.assertEqual([(f['literal'],f['represented']) for f in result['failures']],[(42652015,42652016),(42652013,42652012)])
        self.assertEqual(self.check('function F() return 42652216, 42652208, 8984011 end')['status'],'PASS')

if __name__=='__main__':unittest.main()
