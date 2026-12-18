import unittest
from hks_allocation import analyze, parse, is_expanding_call

BASE = '''function IsNodeActive(node) return FALSE end
function EldenNREquipCategoryIn(kind,c1) return FALSE end
function GetEquipType(hand,c1) return FALSE end
function Update() end
'''


class HksAllocationTests(unittest.TestCase):
    def issues(self, tail):
        return analyze(BASE + tail)['errors']

    def test_counts_exclude_definition_comments_and_strings(self):
        r = analyze(BASE + '-- IsNodeActive(a,b)\nx="GetEquipType(...)"\nIsNodeActive("x")\nGetEquipType(0,1,2)')
        self.assertEqual(r['status'], 'PASS')
        self.assertEqual(r['callSummary']['GetEquipType']['callsExcludingDefinition'], 1)

    def test_category_limit(self):
        self.assertFalse(self.issues('GetEquipType(0,' + ','.join(map(str, range(32))) + ')'))
        self.assertTrue(self.issues('GetEquipType(0,' + ','.join(map(str, range(33))) + ')'))

    def test_node_zero_and_two_rejected(self):
        for call in ('IsNodeActive()', 'IsNodeActive(1,2)'):
            self.assertEqual(self.issues(call)[0]['check'], 'fixed-arity')

    def test_dynamic_varargs_unpack_and_final_calls(self):
        for call in ('GetEquipType(0,...)', 'IsNodeActive(unpack(xs))',
                     'GetEquipType(0,Engine())', 'IsNodeActive(obj:read())',
                     'IsNodeActive(functions[1]())', 'IsNodeActive(factory()())'):
            self.assertTrue(any(e['check'] == 'dynamic-argument' for e in self.issues(call)), call)

    def test_grouped_and_nonfinal_calls_are_single_valued(self):
        for call in ('GetEquipType(0,Engine(),1)', 'IsNodeActive((Engine()))',
                     'IsNodeActive(Engine() or 1)', 'IsNodeActive(-Engine())'):
            self.assertFalse(self.issues(call), call)

    def test_nested_arguments_split_structurally(self):
        r = analyze(BASE + 'GetEquipType(0,one(1,2),{1,2},(3+4),5)')
        self.assertEqual(r['calls']['GetEquipType'][0]['argumentCount'], 5)

    def test_only_exact_node_alias_type_guard_is_exempt(self):
        guarded = '''function IsNodeActive(node)
if type(g_EldenNRNativeKitNodeAliases) ~= "table" then
g_EldenNRNativeKitNodeAliases = {['a']={'b','c'}}
end
return FALSE end'''
        self.assertEqual(analyze(BASE.replace('function IsNodeActive(node) return FALSE end', guarded))['status'], 'PASS')
        for changed in (guarded.replace('type(g_EldenNRNativeKitNodeAliases) ~= "table"', 'g_EldenNRNativeKitNodeAliases == nil'),
                        guarded.replace('return FALSE', 'local scratch={} return FALSE')):
            self.assertTrue(any(e['check'] == 'hot-function-table' for e in analyze(BASE.replace('function IsNodeActive(node) return FALSE end', changed))['errors']))

    def test_each_hot_function_constructor_rejected(self):
        for name in ('GetEquipType', 'IsNodeActive', 'EldenNREquipCategoryIn'):
            text = BASE.replace('function ' + name + '(', 'function ' + name + '(', 1)
            tokens, decls, _ = parse(text)
            d = next(d for d in decls if d['name'] == name)
            p = tokens[d['bodyStartIndex']].start
            text = text[:p] + 'local t={} ' + text[p:]
            self.assertTrue(any(e['check'] == 'hot-function-table' for e in analyze(text)['errors']))

    def test_update_reachable_constant_tables_report_only(self):
        text = BASE.replace('function Update() end', 'function Update() Branch() end') + '''
function Branch() local t={1,{2,3}} end
function Unreachable() local t={4,5} end
'''
        r = analyze(text)
        self.assertEqual(r['status'], 'PASS')
        self.assertEqual({i['function'] for i in r['constantTablesReportOnly']}, {'Branch'})

    def test_guarded_constants_not_reported_but_conditional_allocations_are(self):
        text = BASE.replace('function Update() end', '''function Update()
if type(g_list) ~= "table" then g_list={1,2} end
if moving then local xs={3,4} end
end''')
        r = analyze(text)
        self.assertEqual([i['constructor'] for i in r['constantTablesReportOnly']], ['{3,4}'])

    def test_postfix_expansion_boundaries(self):
        for expr in ('foo()', 'o:f()', '(f)()', 'f{}', 'f"x"', 'f()[2]()'):
            self.assertTrue(is_expanding_call(parse(expr)[0]), expr)
        for expr in ('(foo())', 'foo()+1', 'foo().value', 'true and foo()'):
            self.assertFalse(is_expanding_call(parse(expr)[0]), expr)

if __name__ == '__main__':
    unittest.main()
