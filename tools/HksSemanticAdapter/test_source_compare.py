"""Regression: textual inputs must not enter the compiled mappingStatus path."""
import argparse
import json
import tempfile
import unittest
from pathlib import Path
import HksSemanticAdapter as adapter

class SourceCompareTests(unittest.TestCase):
    def compare(self, before, after, current=None):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for name, text in [('before', before), ('after', after), ('current', current)]:
                if text is not None:
                    (root / name).write_text(text, encoding='utf-8')
            args = argparse.Namespace(vanilla=str(root/'before'), author=str(root/'after'),
                current=str(root/'current') if current is not None else None,
                version='1.3.3.0', report=str(root/'report.json'))
            code = adapter.compare(args)
            return code, json.loads((root/'report.json').read_text(encoding='utf-8'))

    def test_source_change_with_conflicting_target(self):
        code, report = self.compare('function F() return 1 end', 'function F() return 2 end', 'function F() return 3 end')
        self.assertEqual(code, 0)
        self.assertEqual(report['delta']['functions'][0]['currentDisposition'], 'CONFLICT')
        self.assertFalse(report['semanticMapping']['compiledEquivalenceProven'])
        self.assertFalse(report['dEmitted'])

    def test_duplicate_names_keep_occurrences(self):
        code, report = self.compare('function F() return 1 end\nfunction F() return 2 end',
                                    'function F() return 1 end\nfunction F() return 3 end')
        self.assertEqual(code, 0)
        self.assertEqual([(x['name'], x['occurrence']) for x in report['delta']['functions']], [('F', 1)])

    def test_trivia_is_not_runtime_change(self):
        code, report = self.compare('function F() return 1 end', '-- heading\nfunction F()\n return 1 -- comment\nend')
        self.assertEqual(code, 0)
        self.assertEqual(report['delta']['functions'], [])

if __name__ == '__main__':
    unittest.main()
