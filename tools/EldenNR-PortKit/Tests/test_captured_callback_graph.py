import unittest,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parents[1]))
import hks_runtime_gates as gates

class CapturedCallbackGraphTests(unittest.TestCase):
    def test_original_body_stays_reachable_through_capture(self):
        source='function Update() Callback() end\nfunction Callback() Producer() end\nfunction Producer() end\nlocal Original = Callback\nfunction Callback() Original(); Extra() end\nfunction Extra() end'
        graph=gates.call_graph(source)
        self.assertEqual(graph['Original'],{'Producer'})
        self.assertTrue({'Original','Producer','Extra'}<=gates.reachable(graph,['Update']))
    def test_reassigned_alias_or_intervening_assignment_is_not_inferred(self):
        for middle,ending in [('Callback=Other\n',''),('','\nOriginal=Other')]:
            source='function Callback() Producer() end\n'+middle+'local Original = Callback\nfunction Callback() Original() end'+ending
            self.assertNotIn('Original',gates.call_graph(source))
    def test_private_global_capture_keeps_original_body(self):
        # weapon tails capture into private globals (Lua 5.1 caps main-chunk locals at 200)
        source='function Update() Callback() end\nfunction Callback() Producer() end\nfunction Producer() end\nOriginal = Callback\nfunction Callback() Original(); Extra() end\nfunction Extra() end'
        self.assertEqual(gates.call_graph(source)['Original'],{'Producer'})
        self.assertNotIn('Original',gates.call_graph('function Callback() Producer() end\nOriginal = Callback\nfunction Original() end'))
        self.assertNotIn('Original',gates.call_graph('function Callback() Producer() end\nOriginal = Callback\nfunction F()\n    Original = Other\nend'))
    def test_nested_capture_is_not_a_global_callable(self):
        self.assertNotIn('Original',gates.call_graph('function Callback() Producer() end\nfunction F() local Original = Callback end'))

if __name__=='__main__':unittest.main()
