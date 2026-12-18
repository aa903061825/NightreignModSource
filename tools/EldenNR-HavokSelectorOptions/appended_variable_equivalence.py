"""Bounded named equivalence for explicitly declared post-compaction appends.

Original variables retain exact records. Only declared, non-route-source tail
appends may have different graph-local indices. Names, types, bounds, roles,
initial values and every name-resolved consumer are still compared by the gate.
"""
from __future__ import annotations

def compare_variables(before: dict, after: dict, appended: list[str], forbidden: set[str]) -> dict:
    if not isinstance(appended, list) or len(set(appended)) != len(appended):
        raise ValueError('APPENDED_VARIABLE: duplicate/invalid declaration')
    if set(appended) & forbidden:
        raise ValueError('APPENDED_VARIABLE: a compaction source/mirror is not a new append')
    av = {v['Name']: v for v in before['Variables']}
    bv = {v['Name']: v for v in after['Variables']}
    if len(av) != len(before['Variables']) or len(bv) != len(after['Variables']):
        raise ValueError('APPENDED_VARIABLE: duplicate graph variable name')
    if appended and (before['VariableNames'][-len(appended):] != appended
                     or after['VariableNames'][-len(appended):] != appended):
        raise ValueError('APPENDED_VARIABLE: declarations must be the exact ordered suffix in both graphs')
    changes = []; equal = True
    for name, old in av.items():
        current = bv.get(name)
        if name not in appended:
            equal = equal and old == current
            continue
        if current is None:
            raise ValueError('APPENDED_VARIABLE: declared append missing')
        for graph, row in ((before, old), (after, current)):
            index = row.get('Index')
            if type(index) is not int or not 0 <= index < len(graph['VariableNames']) or graph['VariableNames'][index] != name:
                raise ValueError('APPENDED_VARIABLE: record/index/name table disagree')
        equal = equal and {k: v for k, v in old.items() if k != 'Index'} == {k: v for k, v in current.items() if k != 'Index'}
        changes.append({'name': name, 'beforeGraphLocalIndex': old['Index'],
                        'afterGraphLocalIndex': current['Index'], 'namedMetadataComparedCompletely': True})
    if not set(appended) <= set(av) & set(bv):
        raise ValueError('APPENDED_VARIABLE: unknown declaration')
    return {'passed': bool(equal), 'declaredAppends': appended, 'rebindings': changes,
            'originalVariableRecordsStillExact': all(av[k] == bv.get(k) for k in av if k not in appended),
            'scope': 'Only exact declared tail-appended graph-local Index labels; all named metadata and consumers remain guarded.'}
