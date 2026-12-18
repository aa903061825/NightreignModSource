"""Require every explicitly mapped parameter row to exist in the candidate.

TAE/HKS roots can be outside the parameter walk. An identity mapping declares
physical native reuse and must be checked just like a private copy.
"""
from collections import defaultdict


def check(cand, rep, mapping):
    wanted = defaultdict(set)
    for (table, _source_id), target_id in mapping.items():
        if target_id < 0:
            continue
        wanted[table].add(target_id)
    if not wanted:
        return
    cand.fetch(wanted)
    for (table, source_id), target_id in sorted(mapping.items()):
        if target_id < 0:
            continue
        if cand.get(table, target_id) is None:
            rep.add('FAIL', 'mapped-row-missing', f'{table}:{source_id}',
                    f'Explicit mapping requires physical candidate row {table}:{target_id}; '
                    'TAE/HKS consumers and native reuse cannot rely on a missing row.', expected=target_id)

