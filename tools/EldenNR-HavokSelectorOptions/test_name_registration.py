"""Focused regression tests for private route-name registration.
Run with ELDENNR_TEST_WORK set to a task-local directory.
"""
from pathlib import Path
import os
import tempfile
import unittest
from compact_selectors import checked_route_names

PROJECT = Path(__file__).resolve().parents[2]

class NameRegistrationTests(unittest.TestCase):
    def setUp(self):
        root = os.environ.get('ELDENNR_TEST_WORK')
        if not root:
            raise RuntimeError('Set ELDENNR_TEST_WORK to task-local test storage')
        Path(root).mkdir(parents=True, exist_ok=True)
        self.tmp = tempfile.TemporaryDirectory(dir=root)
        self.path = Path(self.tmp.name)/'variablenameid.txt'
        self.plan = {'Mirrors': [
            {'SourceVariable': 'RouteA', 'NewVariable': 'NRCompact_testA'},
            {'SourceVariable': 'RouteA', 'NewVariable': 'NRCompact_testB'}]}

    def tearDown(self):
        self.tmp.cleanup()

    def table(self, names):
        raw = ('# preserved header\r\nNum = '+str(len(names))+'\r\n'+''.join(
            f'{i+1} = "{name}"\r\n' for i,name in enumerate(names))).encode('ascii')
        self.path.write_bytes(raw)
        return raw

    def check(self):
        return checked_route_names(PROJECT, self.plan, self.path)

    def test_complete_real_table_is_read_only(self):
        before = self.table(['RouteA','NRCompact_testA','NRCompact_testB'])
        rows, digest = self.check()
        self.assertEqual(len(rows),3)
        self.assertEqual(len(digest),64)
        self.assertEqual(self.path.read_bytes(),before)

    def test_all_private_names_missing(self):
        self.table(['RouteA'])
        with self.assertRaisesRegex(ValueError,'unregistered compact route variables'):
            self.check()

    def test_one_private_name_missing(self):
        self.table(['RouteA','NRCompact_testA'])
        with self.assertRaisesRegex(ValueError,'NRCompact_testB'):
            self.check()

    def test_source_variable_missing(self):
        self.table(['NRCompact_testA','NRCompact_testB'])
        with self.assertRaisesRegex(ValueError,'RouteA'):
            self.check()

    def test_duplicate_registration_rejected(self):
        self.table(['RouteA','NRCompact_testA','NRCompact_testA'])
        with self.assertRaisesRegex(ValueError,'Duplicate NameId'):
            self.check()

    def test_nonconsecutive_ids_rejected(self):
        self.path.write_bytes(b'Num = 2\n1 = "RouteA"\n3 = "NRCompact_testA"\n')
        with self.assertRaisesRegex(ValueError,'contiguous'):
            self.check()

    def test_wrong_count_rejected(self):
        self.path.write_bytes(b'Num = 4\n1 = "RouteA"\n')
        with self.assertRaisesRegex(ValueError,'contiguous'):
            self.check()

    def test_missing_table_rejected(self):
        with self.assertRaises(FileNotFoundError):
            self.check()

if __name__ == '__main__':
    unittest.main(verbosity=2)
