"""Check explicit SpEffect marker/packet contracts without editing a regulation.

Full marker rows are compared against a hash-attributed, reviewed reference row;
only declared receiver/lifetime/presentation overrides are permitted. This is
not a global zero-to-one rule and does not prove runtime reachability.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
import os
import struct
import sys
from pathlib import Path
from typing import Any

SCHEMA = 'EldenNR.SpEffectMarkerSafety.v1'
NEUTRAL_RATES = ('hpRecoverRate', 'soulRate', 'fallDamageRate', 'lifeReductionRate')
STRUCTURAL_OVERRIDES = frozenset({
    'effectEndurance', 'isDisableNetSync', 'effectTargetSelf', 'effectTargetFriend',
    'effectTargetEnemy', 'effectTargetPlayer', 'effectTargetAI', 'effectTargetLive',
    'effectTargetGhost', 'effectTargetOpposeTarget', 'effectTargetFriendlyTarget',
    'effectTargetSelfTarget', *('vowType'+str(i) for i in range(16)),
    'saveCategory', 'iconId', 'spEffectTextId_1', 'spCategory',
})
# Exclusive marker families: a non-zero spCategory in the native "remove previous" range makes a newer
# effect of the same category replace the older one (one marker per character). Markers may only use
# this range, and the factory recipe additionally refuses a category already used by any other row.
EXCLUSIVE_CATEGORY_RANGE = range(100, 1000)
# Native relic passives use 20: the apply chain dedupes it by effect ID only, so distinct markers coexist
# (exe 0x140511450). Entitlement markers granted
# through AttachEffectParam did nothing at category 0 and worked at 20.
NATIVE_SAME_ID_CATEGORY = 20


def same(a: Any, b: Any) -> bool:
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        if isinstance(a, bool) or isinstance(b, bool):
            return type(a) is type(b) and a == b
        if not math.isfinite(a) or not math.isfinite(b):
            return False
        if a == b:
            return True
        if isinstance(a, float) and isinstance(b, float):
            # SpEffectParam real cells are IEEE binary32. A calculated JSON
            # lifetime and the decoder's shortest float32 decimal must compare
            # as the stored value, without accepting adjacent float32 values.
            try:
                return struct.pack('<f', a) == struct.pack('<f', b)
            except (OverflowError, struct.error):
                return False
        # IDs, flags and mixed integer/real contracts remain exact.
        return a == b
    return type(a) is type(b) and a == b


def validate_contract(contract: dict) -> set[int]:
    if contract.get('schema') != SCHEMA:
        raise ValueError('Unsupported SpEffect marker safety contract')
    markers = contract.get('markers', [])
    packets = contract.get('packets', [])
    if not isinstance(markers, list) or not isinstance(packets, list) or not markers + packets:
        raise ValueError('An explicit nonempty row scope is required')
    reference = contract.get('reference', {})
    if markers:
        cells = reference.get('cells')
        provenance = reference.get('provenance', {})
        if not isinstance(cells, dict) or not cells:
            raise ValueError('Markers require a full reference row')
        if not provenance.get('regulationSha256') or not provenance.get('rationale'):
            raise ValueError('Reference provenance and rationale are required')
        for field in NEUTRAL_RATES:
            if not same(cells.get(field), 1):
                raise ValueError('Non-neutral reference rate: '+field)
        for field in ('changeHpRate', 'changeHpPoint', 'changeMpRate', 'changeMpPoint',
                      'changeStaminaRate', 'changeStaminaPoint', 'stateInfo'):
            if not same(cells.get(field), 0):
                raise ValueError('Non-marker reference field: '+field)
        for field in ('replaceSpEffectId', 'cycleOccurrenceSpEffectId', 'atkOccurrenceSpEffectId'):
            if not same(cells.get(field), -1):
                raise ValueError('Reference unexpectedly emits another effect: '+field)
    ids: set[int] = set()
    for entry in markers + packets:
        rid = entry.get('id')
        if type(rid) is not int or rid < 0 or rid in ids or not entry.get('purpose'):
            raise ValueError('Invalid, duplicate, or undocumented effect ID')
        ids.add(rid)
    for entry in markers:
        overrides = entry.get('overrides', {})
        allowed = STRUCTURAL_OVERRIDES | ({'vfxId'} if entry.get('role') == 'visual-marker' else set())
        if entry.get('role') not in ('marker', 'visual-marker') or not isinstance(overrides, dict):
            raise ValueError('Marker role or overrides missing')
        if set(overrides) - allowed or set(overrides) - set(reference['cells']):
            raise ValueError('Marker override may not change numerical/unknown fields')
        if 'spCategory' in overrides and (type(overrides['spCategory']) is not int
                or (overrides['spCategory'] not in (0, NATIVE_SAME_ID_CATEGORY) and overrides['spCategory'] not in EXCLUSIVE_CATEGORY_RANGE)):
            raise ValueError('Marker spCategory supports only 0, the native same-ID category 20, or an exclusive replace-previous category (100-999)')
        if 'saveCategory' in overrides and (type(overrides['saveCategory']) is not int or overrides['saveCategory'] not in (-1, 10)):
            raise ValueError('Marker saving supports only unsaved -1 or native ability category 10')
        for field in ('iconId', 'spEffectTextId_1'):
            if field in overrides and (type(overrides[field]) is not int or overrides[field] < -1 or overrides[field] > 0x7fffffff):
                raise ValueError('Invalid marker presentation ID: '+field)
    for entry in packets:
        cells = entry.get('requiredCells')
        if not isinstance(cells, dict) or not cells:
            raise ValueError('Packet requires explicit reviewed cell assertions')
        if set(NEUTRAL_RATES) - set(cells):
            raise ValueError('Packet must explicitly declare all four shared rates')
    return ids


def check_rows(contract: dict, rows: list[dict]) -> dict:
    wanted = validate_contract(contract)
    by_id: dict[int, list[dict]] = {}
    for row in rows:
        by_id.setdefault(row['id'], []).append(row)
    errors: list[dict] = []
    checks: list[dict] = []
    for entry in contract.get('markers', []) + contract.get('packets', []):
        rid = entry['id']
        selected = by_id.get(rid, [])
        if len(selected) != 1:
            errors.append({'id':rid, 'reason':'MISSING_OR_DUPLICATE_PHYSICAL_ROW', 'count':len(selected)})
            continue
        actual = selected[0]['cells']
        full = entry.get('role') in ('marker', 'visual-marker')
        expected = ({**contract['reference']['cells'], **entry.get('overrides', {})}
                    if full else entry['requiredCells'])
        if full and set(actual) != set(expected):
            errors.append({'id':rid, 'reason':'FULL_ROW_FIELD_SET_CHANGED',
                           'missing':sorted(set(expected)-set(actual)), 'extra':sorted(set(actual)-set(expected))})
        bad = [{'field':name, 'expected':value, 'actual':actual.get(name), 'present':name in actual}
               for name, value in expected.items() if name not in actual or not same(value, actual[name])]
        if bad:
            errors.append({'id':rid, 'reason':'CELL_CONTRACT_MISMATCH', 'cells':bad})
        checks.append({'id':rid, 'purpose':entry['purpose'], 'scope':'FULL_MARKER_ROW' if full else 'EXPLICIT_PACKET_FIELDS',
                       'fieldsChecked':len(expected), 'passed':not bad and (not full or set(actual)==set(expected))})
    return {'schema':SCHEMA, 'status':'FAIL' if errors else 'PASS', 'rowsRequested':len(wanted),
            'checks':checks, 'errors':errors, 'runtimeReachabilityProven':False,
            'gameplayValidated':False, 'mutation':False}


def write_json(path: Path, value: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name+'.tmp-'+str(os.getpid()))
    temporary.write_text(json.dumps(value,ensure_ascii=False,indent=2,allow_nan=False)+'\n',encoding='utf-8')
    temporary.replace(path)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--candidate', required=True)
    parser.add_argument('--contract', required=True)
    parser.add_argument('--game', choices=('nr','er'), default='nr')
    parser.add_argument('--out', required=True)
    args = parser.parse_args(argv)
    candidate, cp, output = map(lambda x:Path(x).resolve(), (args.candidate,args.contract,args.out))
    if output in (candidate,cp):
        parser.error('Report path must not overwrite an input')
    try:
        import portkit as pk
        contract = json.loads(cp.read_text(encoding='utf-8-sig'))
        wanted = validate_contract(contract)
        before = hashlib.sha256(candidate.read_bytes()).hexdigest()
        regulation = pk.Regulation(args.game, str(candidate))
        regulation.fetch({'SpEffectParam':wanted})
        rows = [row for (table,rid),group in regulation.rows.items()
                if table=='SpEffectParam' and rid in wanted for row in group]
        report = check_rows(contract,rows)
        after = hashlib.sha256(candidate.read_bytes()).hexdigest()
        if before != after:
            raise ValueError('Input changed during the check')
        report.update(candidate=str(candidate),candidateSha256=before,
                      contractSha256=hashlib.sha256(cp.read_bytes()).hexdigest(),inputUnchanged=True)
        write_json(output,report)
        print(f"{report['status']}|SpEffectMarkerSafety|Rows={len(wanted)}|Errors={len(report['errors'])}|Report={output}")
        return 0 if report['status']=='PASS' else 1
    except (OSError, ValueError, KeyError, TypeError) as exc:
        write_json(output,{'schema':SCHEMA,'status':'ERROR','error':str(exc),'gameplayValidated':False})
        print('ERROR|SpEffectMarkerSafety|'+str(exc),file=sys.stderr)
        return 2


if __name__ == '__main__':
    raise SystemExit(main())
