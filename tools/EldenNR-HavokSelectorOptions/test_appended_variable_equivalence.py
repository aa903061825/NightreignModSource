"""Regression/refusal checks for explicit post-compaction variable appends."""
import copy
import unittest
from appended_variable_equivalence import compare_variables

def graph(names):
    return {'VariableNames': names, 'Variables': [dict(Name=n, Index=i, Info={'type': 2, 'role': 0}, Bounds={'min': 0, 'max': 100}, Initial={'value': 0}) for i,n in enumerate(names)]}

class AppendTests(unittest.TestCase):
    def setUp(self):
        self.before=graph(['Source','NewTail'])
        self.after=graph(['Source','Mirror','NewTail'])
    def call(self, names=None, forbidden=None):
        return compare_variables(self.before,self.after,['NewTail'] if names is None else names,{'Source','Mirror'} if forbidden is None else forbidden)
    def test_explicit_suffix_indices(self):
        self.assertTrue(self.call()['passed'])
    def test_default_strict(self):
        self.assertFalse(self.call([])['passed'])
    def test_original_variable_index_change_rejected(self):
        self.after['Variables'][0]['Index']=99
        self.assertFalse(self.call()['passed'])
    def test_new_metadata_change_rejected(self):
        self.after['Variables'][-1]['Info']['type']=4
        self.assertFalse(self.call()['passed'])
    def test_new_initial_change_rejected(self):
        self.after['Variables'][-1]['Initial']['value']=7
        self.assertFalse(self.call()['passed'])
    def test_new_bounds_change_rejected(self):
        self.after['Variables'][-1]['Bounds']['max']=5
        self.assertFalse(self.call()['passed'])
    def test_wrong_record_index_rejected(self):
        self.after['Variables'][-1]['Index']=1
        with self.assertRaises(ValueError):self.call()
    def test_not_suffix_rejected(self):
        self.after=graph(['Source','NewTail','Mirror'])
        with self.assertRaises(ValueError):self.call()
    def test_source_declared_as_append_rejected(self):
        with self.assertRaises(ValueError):self.call(['Source'])
    def test_mirror_declared_as_append_rejected(self):
        with self.assertRaises(ValueError):self.call(['Mirror'])
    def test_duplicate_declaration_rejected(self):
        with self.assertRaises(ValueError):self.call(['NewTail','NewTail'])
    def test_missing_name_rejected(self):
        with self.assertRaises(ValueError):self.call(['Absent'])
    def test_no_append_original_gate_behavior(self):
        same=graph(['Source'])
        self.assertTrue(compare_variables(same,copy.deepcopy(same),[],{'Source'})['passed'])

if __name__=='__main__':unittest.main(verbosity=2)
