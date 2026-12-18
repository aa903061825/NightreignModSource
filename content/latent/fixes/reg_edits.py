"""Blood Star magic damage 70 to 85. Bleed stays at 26."""
import sys, json
sys.path.insert(0, str(__import__('pathlib').Path(__file__).parent))
from head import *

A_ = 'AtkParam_Pc'
r = row(A_, 9795001); c = r['cells']
assert 'Blood Star' in r['name'] and c['atkMag'] == 70 and c['subCategory1'] == 250, (r['name'], c['atkMag'], c['subCategory1'])
groups = [{'operationId': 'blood-star-damage-85', 'logicalOwner': '血星的盟誓 血星命中',
           'rows': [{'table': A_, 'rowId': 9795001, 'occurrence': 0, 'operation': 'modified',
                     'fields': [{'field': 'atkMag', 'before': 70, 'after': 85}]}],
           'purpose': '血星的盟誓 每颗血星魔力伤害 70 → 85（出血累积 26 不变）'}]
out = {'base': SB['packageId'], 'regulation': str(head('regulation.bin')), 'regulationSha256': sha(head('regulation.bin')), 'groups': groups}
(W / 'data/reg-edits.json').write_text(json.dumps(out, ensure_ascii=False, indent=1), 'utf-8')
print(SB['packageId'], [(g['operationId'], r['rowId'], f['field'], f['before'], f['after']) for g in groups for r in g['rows'] for f in r['fields']])
