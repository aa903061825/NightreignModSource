# Keep both remapped attack IDs and the four references from the projectile table.
from pathlib import Path
import json, hashlib
M = Path(__file__).resolve().parent
read = lambda p: json.loads(p.read_bytes())
sha = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
REMAP = {('AtkParam_Pc', 99281203): 99282000, ('AtkParam_Pc', 99281204): 99282001}
REMAP_FIELDS = {('Bullet', 'atkId_Bullet'): 'AtkParam_Pc'}

audit = read(M / 'data/audit.json')
donor = M / 'after/regulation.bin'
assert audit['beforeSha256'].lower() == sha(M / 'before/regulation.bin')
assert audit['afterSha256'].lower() == sha(donor)
rows = []
for x in audit['paramDifferences']:
    table = x['memberName'].replace(chr(92), '/').rsplit('/', 1)[-1].removesuffix('.param')
    for r in x['rows']:
        assert r['occurrence'] == 0 and r['change'] in ('added', 'modified'), (table, r['rowId'], r['change'])
        if r['change'] == 'added':
            rid = REMAP.get((table, r['rowId']), r['rowId'])
            row = {'table': table, 'rowId': rid, 'occurrence': 0, 'operation': 'added', 'donor': str(donor),
                   'donorRowId': r['rowId'], 'donorOccurrence': r['afterOccurrence']}
            if r['afterName']: row['afterName'] = r['afterName']
        else:
            row = {'table': table, 'rowId': r['rowId'], 'occurrence': 0, 'operation': 'modified',
                   'fields': [{'field': f['field'], 'before': f['before'],
                               'after': REMAP.get((REMAP_FIELDS[(table, f['field'])], f['after']), f['after']) if (table, f['field']) in REMAP_FIELDS else f['after']}
                              for f in r['fields']]}
            if r['beforeName'] != r['afterName']:
                row['nameBefore'], row['nameAfter'] = r['beforeName'], r['afterName']
        rows.append(row)
assert sum(1 for r in rows for f in r.get('fields', []) if f['after'] in REMAP.values()) == 4
n_add = sum(r['operation'] == 'added' for r in rows)
assert n_add == 8 and len(rows) == 433, (n_add, len(rows))

(M / 'param-rows.json').write_text(json.dumps({'rows':rows},ensure_ascii=False, indent=2),encoding='utf8')
