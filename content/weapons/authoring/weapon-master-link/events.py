"""Expand the authored attack timings into the tab-separated event plan."""
import json
from pathlib import Path

root = Path(__file__).resolve().parent
data = json.loads((root / 'events.json').read_text('utf-8'))
with (root / 'plan.tsv').open('w', encoding='utf-8', newline='\n') as target:
    for bank, action, first, last, index in data['add']:
        print(bank, action, first, last, *data['types'][index], file=target, sep='\t')
