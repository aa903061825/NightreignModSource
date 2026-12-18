"""Typed animation values are reused across rebases by member content, not binder path."""
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import port_gates as g

PAIR = (32, 30000)
CLIP = 'a032_030000.hkx'


class AnimationSemanticCache(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(); self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        (self.root / 'chr').mkdir()
        self.bank = self.root / 'chr/c0000_a3x.anibnd.dcx'; self.bank.write_bytes(b'bank')
        (self.root / 'chr/c0000.anibnd.dcx').write_bytes(b'tae')
        self.members = {CLIP: {'Sha256': 'AA' * 32}, 'a00_lo.compendium': {'Sha256': 'BB' * 32}}
        self.runs, self.decodes = [], []
        reader = self

        class Semantic:
            @staticmethod
            def semantic(xml):
                reader.decodes.append(Path(xml))
                return ('hkaAnimation', ('record', None, (('integer', 7), ('real', 0x3F800000), None, ('string', ''))))

        def run(args):
            self.runs.append(args)
            Path(args[1]).with_suffix('.xml').write_text('<xml/>')

        def extract(binder, name, work):
            dest = Path(work) / 'members' / name; dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(b'member'); return dest

        for target, value in [('SEMANTIC_CACHE', self.root / 'cache'), ('memberlist', lambda b, w: self.members),
                              ('run', run), ('extract', extract), ('semantic_module', lambda: Semantic)]:
            p = patch.object(g, target, value); p.start(); self.addCleanup(p.stop)

    def physical(self, work):
        return g.AnimationReader(None, [self.root], self.root / work).physical(PAIR)

    def test_next_rebase_reuses_typed_values_without_extract_or_convert(self):
        first = self.physical('round-1')
        self.assertEqual((len(self.runs), len(self.decodes)), (1, 1))
        second = self.physical('round-2')
        self.assertEqual((len(self.runs), len(self.decodes)), (1, 1))
        self.assertEqual(second, first)
        self.assertIsInstance(second[1][2], tuple)

    def test_changed_member_or_compendium_bytes_decode_again(self):
        self.physical('round-1')
        self.members[CLIP] = {'Sha256': 'CC' * 32}
        self.physical('round-2')
        self.members['a00_lo.compendium'] = {'Sha256': 'DD' * 32}
        self.physical('round-3')
        self.assertEqual(len(self.runs), 3)

    def test_registry_and_reader_identity_are_part_of_the_key(self):
        member, comp = self.members[CLIP], self.members['a00_lo.compendium']
        self.assertNotEqual(g.semantic_key(member, comp, g.NRREG), g.semantic_key(member, comp, g.ERREG))
        nr = g.semantic_key(member, comp, g.NRREG)
        with patch.object(g, 'digest', side_effect=lambda p: 'changed' if Path(p) == g.HAVOK_SEMANTIC else g._digest_real(p)):
            self.assertNotEqual(g.semantic_key(member, comp, g.NRREG), nr)

    def test_unreadable_entry_is_decoded_and_replaced(self):
        first = self.physical('round-1')
        entry = next((self.root / 'cache').rglob('*.marshal.z')); entry.write_bytes(b'torn')
        self.assertEqual(self.physical('round-2'), first)
        self.assertEqual(len(self.runs), 2)
        self.assertEqual(g.load_semantic(entry.stem.split('.')[0]), (first, True))

    def test_entries_unused_for_a_week_are_dropped_and_hits_refresh_age(self):
        import os, time
        self.physical('round-1')
        used = next((self.root / 'cache').rglob('*.marshal.z'))
        stale = used.parent.parent / 'ff' / ('ff' * 32 + '.marshal.z'); stale.parent.mkdir(); stale.write_bytes(b'old')
        week = time.time() - 8 * 86400
        for p in (used, stale): os.utime(p, (week, week))
        self.physical('round-2')  # hit refreshes the used entry
        g._prune_semantic_cache.cache_clear()
        self.members[CLIP] = {'Sha256': 'EE' * 32}
        self.physical('round-3')  # first store of a process prunes
        self.assertTrue(used.exists())
        self.assertFalse(stale.exists())

    def test_member_without_recorded_digest_is_not_cached(self):
        self.members[CLIP] = {}
        self.physical('round-1'); self.physical('round-2')
        self.assertEqual(len(self.runs), 2)
        self.assertFalse((self.root / 'cache').exists())


g._digest_real = g.digest

if __name__ == '__main__':
    unittest.main()
