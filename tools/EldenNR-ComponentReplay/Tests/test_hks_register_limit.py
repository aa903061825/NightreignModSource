import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import text_audio_batch as batch

LOCALS = ''.join(f'local v{n} = {n}\n' for n in range(170))
TABLE = 'NRList = {' + ','.join(str(n) for n in range(60)) + '}\n'


class HksRegisterLimit(unittest.TestCase):
    def test_big_list_at_top_level_is_refused(self):
        with self.assertRaisesRegex(ValueError, 'HKS_TOO_MANY_REGISTERS'):
            batch.lua51_compile_check(LOCALS + TABLE, 'c0000.hks')

    def test_same_list_in_a_function_passes(self):
        batch.lua51_compile_check(LOCALS + 'function NRFill()\n' + TABLE + 'end\nNRFill()\n', 'c0000.hks')

    def test_a_function_over_the_limit_is_refused_with_its_line(self):
        with self.assertRaisesRegex(ValueError, r'\(2\d\d, 1\)'):
            batch.lua51_compile_check('function NRBig()\n' + LOCALS + TABLE + 'end\n', 'c0000.hks')

    def test_too_many_locals_still_reported(self):
        with self.assertRaisesRegex(ValueError, 'HKS_LUA51_COMPILE_FAILED'):
            batch.lua51_compile_check(''.join(f'local v{n} = {n}\n' for n in range(205)), 'c0000.hks')


if __name__ == '__main__':
    unittest.main()
