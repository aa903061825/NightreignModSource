"""Native saved ability authorization keeps a fully neutral marker payload."""
import copy
import json
from pathlib import Path
import sys
import unittest

TOOL = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOL))
import speffect_marker_guard as guard
import speffect_markers as factory

class SavedMarkerContractTests(unittest.TestCase):
    def contract(self):
        catalog = factory.load(factory.CATALOG)
        entry = {'id':99832003, 'semanticKey':'ironeye.poison-burst.acquired',
                 'purpose':'Actual acquired poison burst pursuit permission', 'role':'marker',
                 'producer':'Native passive Goods 9100024 pickup callback',
                 'lifecycle':'Native saved ability category 10; no innate grant',
                 'overrides':{'saveCategory':10,'iconId':20296,'spEffectTextId_1':9100024}}
        merged, _ = factory.declarations(catalog, {'schema':factory.DECL_SCHEMA,'markers':[entry]})
        return merged, entry

    def test_saved_marker_has_no_gameplay_or_child_payload(self):
        catalog, entry = self.contract()
        cells = factory.marker_cells(entry['semanticKey'], catalog)
        contract = {'schema':guard.SCHEMA,'reference':catalog['reference'],'markers':[entry]}
        self.assertEqual(guard.check_rows(contract,[{'id':entry['id'],'cells':cells}])['status'],'PASS')
        for f in ('stateInfo','changeHpPoint','poizonAttackPower'):
            self.assertEqual(cells[f],0)
        for f in ('cycleOccurrenceSpEffectId','atkOccurrenceSpEffectId','replaceSpEffectId'):
            self.assertEqual(cells[f],-1)
        self.assertEqual(cells['saveCategory'],10)

    def test_unknown_categories_and_presentation_rejected(self):
        catalog, entry = self.contract()
        for field, value in [('saveCategory',0),('saveCategory',11),('saveCategory',True),
                             ('iconId',-2),('spEffectTextId_1',2**31)]:
            bad = copy.deepcopy(entry); bad['overrides'][field] = value
            with self.assertRaises(ValueError):
                guard.validate_contract({'schema':guard.SCHEMA,'reference':catalog['reference'],'markers':[bad]})

    def test_saved_marker_cannot_hide_a_damage_modifier(self):
        catalog, entry = self.contract()
        bad = copy.deepcopy(entry); bad['overrides']['physicsAttackRate'] = 2
        with self.assertRaises(ValueError):
            guard.validate_contract({'schema':guard.SCHEMA,'reference':catalog['reference'],'markers':[bad]})

if __name__=='__main__': unittest.main()
