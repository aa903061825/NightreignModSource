"""Read-only native template survey. This command never writes a regulation."""
from pathlib import Path
import argparse
import math
from phase2_common import Inputs, save_json

p = argparse.ArgumentParser()
p.add_argument('--raw', type=Path, required=True)
p.add_argument('--report', type=Path, required=True)
a = p.parse_args()
x = Inputs(a.raw)
t = 'SpEffectParam'
rows = x.params[t].rows
report = {'status': 'PASS', 'sourceSha256': x.manifest['regulationSha256'], 'regulationWritten': False}
for key, fields in {
    'offense': ['physicsAttackPowerRate', 'magicAttackPowerRate', 'fireAttackPowerRate', 'thunderAttackPowerRate', 'darkAttackPowerRate'],
    'defense': ['physicsDiffenceRate', 'magicDiffenceRate', 'fireDiffenceRate', 'thunderDiffenceRate', 'darkDiffenceRate'],
}.items():
    candidates = []
    for row in rows:
        values = [x.value(t, row, f) for f in fields]
        if all(.5 < v < 1.5 and abs(v-1) > .0001 for v in values) and all(abs(v-values[0]) < .0001 for v in values):
            candidates.append({'id': row, 'name': x.names[t][row], 'fields': dict(zip(fields, values))})
    report[key] = candidates
    print(key, [(r['id'], r['name']) for r in candidates[:12]])
report['healCandidates'] = [{'id': row, 'name': x.names[t][row], 'hpRecoverRate': x.value(t, row, 'hpRecoverRate')}
                            for row in rows if 0 < x.value(t, row, 'hpRecoverRate') < 1]
print('heal', report['healCandidates'][:8])
report['conditionalDrain'] = []
for row in rows:
    if 0 < x.value(t, row, 'conditionHpRate') < 1 and (x.value(t, row, 'changeHpRate') > 0 or x.value(t, row, 'changeHpPoint') > 0):
        report['conditionalDrain'].append({'id': row, 'name': x.names[t][row],
            'fields': x.fields(t, row, ['changeHpRate', 'changeHpPoint', 'conditionHp', 'conditionHpRate', 'motionInterval'])})
print('conditionalDrain', report['conditionalDrain'][:6])
report['row651'] = {}
for field in x.schemas[t]['fields']:
    value = x.value(t, 651, field)
    if value not in (0, 1, -1):
        report['row651'][field] = value if not isinstance(value, float) or math.isfinite(value) else str(value)
print('row651', report['row651'])
save_json(a.report, report)
