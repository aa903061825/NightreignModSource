"""Shared SpEffect marker construction, semantic lookup, and mandatory delta safety gate.

No game files are edited by this module. Recipes use ComponentReplay PARAM_ROWS.
Rows are compared by physical byte hashes; full marker fields are checked using
speffect_marker_guard. Inherited findings are reported, never silently repaired.
"""
from __future__ import annotations
import argparse
import copy
import hashlib
import json
import math
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Any
import speffect_marker_guard as guard

TOOL = Path(__file__).resolve().parent
CATALOG = TOOL / 'data' / 'speffect-markers.local.json'
SCHEMA = 'EldenNR.SharedSpEffectMarkers.v1'
DECL_SCHEMA = 'EldenNR.MarkerDeclarations.v1'
GATE_SCHEMA = 'EldenNR.MarkerBuildGate.v1'


def load(path: Path) -> dict:
    return json.loads(path.read_text(encoding='utf-8-sig'))


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def dump(path: Path, value: Any) -> None:
    guard.write_json(path, value)


def validate_catalog(catalog: dict) -> dict:
    if catalog.get('schema') != SCHEMA:
        raise ValueError('Unsupported shared marker catalog')
    entries = catalog.get('markers', [])
    guard.validate_contract({'schema':guard.SCHEMA, 'reference':catalog['reference'], 'markers':entries,'packets':catalog.get('packets',[])})
    keys: set[str] = set()
    for entry in entries:
        key = entry.get('semanticKey', '')
        if not re.fullmatch(r'[a-z][a-z0-9.-]+', key) or key in keys:
            raise ValueError('Missing or duplicate marker semantic key')
        keys.add(key)
        if not entry.get('producer') or not entry.get('lifecycle'):
            raise ValueError('Marker producer and lifecycle must be explicit')
    names: set[str] = set()
    for mech in catalog.get('mechanisms', []):
        words = mech.get('keywords')
        if (not re.fullmatch(r'[a-z][a-z0-9.-]+', mech.get('key', '')) or mech['key'] in names
                or not mech.get('how') or not words or any(not w or w != w.lower() for w in words)):
            raise ValueError('Invalid or duplicate reusable mechanism entry')
        names.add(mech['key'])
    return catalog


def mechanism_matches(text: str, catalog: dict) -> list[dict]:
    """Registered reusable mechanisms whose keywords occur in the text."""
    text = text.lower()
    return [m for m in catalog.get('mechanisms', []) if any(w in text for w in m['keywords'])]


def check_reuse(entry: dict, catalog: dict) -> None:
    """A new marker must not rebuild a registered condition mechanism."""
    text = ' '.join(str(entry.get(k, '')) for k in ('semanticKey', 'purpose', 'producer'))
    matches = mechanism_matches(text, catalog)
    if not matches:
        return
    keys = [m['key'] for m in matches]
    exception = entry.get('reuseException') or {}
    if exception.get('mechanism') in keys and exception.get('reason') and exception.get('evidence'):
        return
    raise ValueError('REUSE_EXISTING_MECHANISM: '+str(entry.get('semanticKey'))+' matches '
                     +', '.join(keys)+'; reuse it (see `mechanisms --query`) or declare '
                     'reuseException {mechanism, reason, evidence}')


def declarations(catalog: dict, document: dict | None) -> tuple[dict, list[dict]]:
    """Merge task-local declarations without allowing aliases to fork shared IDs."""
    catalog = copy.deepcopy(validate_catalog(catalog))
    if document is None:
        return catalog, []
    if document.get('schema') != DECL_SCHEMA:
        raise ValueError('Unsupported marker declarations')
    keys = {e['semanticKey']: e for e in catalog['markers']}
    ids = {e['id']: e for e in catalog['markers']}
    for entry in document.get('markers', []):
        key, rid = entry.get('semanticKey'), entry.get('id')
        if key in keys or rid in ids:
            existing = keys.get(key) or ids[rid]
            if entry != existing:
                raise ValueError('Shared semantic or physical ID redefined; resolve/reuse it instead')
            continue
        check_reuse(entry, catalog)
        catalog['markers'].append(copy.deepcopy(entry))
        keys[key] = entry
        ids[rid] = entry
    validate_catalog(catalog)
    exceptions = document.get('intentionalEffects', [])
    seen: set[int] = set()
    for entry in exceptions:
        if type(entry.get('id')) is not int or entry['id'] in ids or entry['id'] in seen:
            raise ValueError('Invalid effect exception ID; markers cannot have stat exceptions')
        seen.add(entry['id'])
        values = entry.get('fields', {})
        if not values or set(values) - set(guard.NEUTRAL_RATES):
            raise ValueError('Effect exceptions must enumerate exact protected rate fields')
        if not entry.get('reason') or not entry.get('evidence'):
            raise ValueError('Intentional rate override requires reason and evidence')
        if any(type(v) not in (int, float) or not math.isfinite(v) for v in values.values()):
            raise ValueError('Invalid intentional rate value')
    return catalog, exceptions


def resolve_marker(key: str, catalog: dict | None = None, requested_id: int | None = None) -> dict:
    catalog = validate_catalog(catalog or load(CATALOG))
    matches = [e for e in catalog['markers'] if e['semanticKey'] == key]
    if len(matches) != 1:
        raise ValueError('Unknown shared marker; declare a distinct state rather than guessing an ID: '+key)
    entry = matches[0]
    if requested_id is not None and requested_id != entry['id']:
        raise ValueError('Same state must reuse canonical ID '+str(entry['id']))
    return copy.deepcopy(entry)


def marker_cells(key: str, catalog: dict | None = None) -> dict:
    catalog = validate_catalog(catalog or load(CATALOG))
    entry = resolve_marker(key, catalog)
    cells = {**catalog['reference']['cells'], **entry.get('overrides', {})}
    contract = {'schema':guard.SCHEMA, 'reference':catalog['reference'], 'markers':[entry]}
    result = guard.check_rows(contract, [{'id':entry['id'], 'cells':cells}])
    if result['status'] != 'PASS':
        raise ValueError('Invalid generated marker '+key)
    return cells


def read_rows(candidate: Path, fields: list[str] | None, ids: Any = '*', hashes: bool = False) -> tuple[list[dict], str]:
    import portkit as pk
    request = {'param':'SpEffectParam', 'ids':ids, 'includeRowHash':hashes}
    if fields is not None:
        request['fields'] = fields
    data = pk.port_read({'game':'nr','regulation':str(candidate),
        'defs':str(pk.proj(pk.CONFIG['games']['nr']['defs'])), 'params':[request]})
    block = data['params']['SpEffectParam']
    if block.get('error') or block.get('unknownFields'):
        raise ValueError('SpEffect physical reader/schema error: '+str(block))
    rows = block['rows']
    if hashes and any(not row.get('rowDataSha256') for row in rows):
        raise ValueError('PortRead lacks physical row hashes; rebuild maintained PortRead')
    return rows, data['regulationSha256']


def unique(rows: list[dict]) -> dict[int, dict]:
    found: dict[int, dict] = {}
    for row in rows:
        if row['id'] in found:
            raise ValueError('Duplicate physical SpEffect ID: '+str(row['id']))
        found[row['id']] = row
    return found


def assess(catalog: dict, rows: list[dict], changed: set[int], exceptions: list[dict] = ()) -> dict:
    """Pure semantic checks; unchanged legacy failures remain explicit warnings."""
    by_id = unique(rows)
    known = {e['id']:e for e in catalog['markers']}
    packets = {e['id']:e for e in catalog.get('packets', [])}
    exception_map = {e['id']:e for e in exceptions}
    errors, inherited, checked = [], [], []
    for rid, row in by_id.items():
        cells = row['cells']
        issues = []
        # Both recipient filters must permit the intended recipient. An
        # enemy-only effect cannot be applied when its opponent gate is off
        # (Ruins: target markers never reached the struck enemy).
        if (rid in changed and cells.get('effectTargetEnemy') == 1
                and cells.get('effectTargetSelf') == 0 and cells.get('effectTargetFriend') == 0
                and cells.get('effectTargetOpposeTarget') == 0):
            issues.append({'id':rid,'reason':'ENEMY_ONLY_EFFECT_REJECTS_OPPONENT',
                           'fields':['effectTargetEnemy','effectTargetSelf','effectTargetFriend','effectTargetOpposeTarget']})
        if rid in known:
            entry = known[rid]
            result = guard.check_rows({'schema':guard.SCHEMA, 'reference':catalog['reference'], 'markers':[entry]}, [row])
            issues.extend(result['errors'])
            checked.append({'id':rid,'scope':'FULL_MARKER_ROW','semanticKey':entry['semanticKey']})
        elif rid in packets:
            bad = {f:{'actual':cells.get(f),'expected':v} for f,v in packets[rid]['requiredCells'].items()
                   if not guard.same(cells.get(f),v)}
            if bad:
                issues.append({'id':rid,'reason':'PACKET_NEUTRALITY','fields':bad})
            checked.append({'id':rid,'scope':'PACKET_RATE_FIELDS'})
        elif rid in changed:
            # A numerical effect may intentionally use non-neutral multipliers,
            # but a zero on one of these global channels must be explained.
            zero_fields = [f for f in guard.NEUTRAL_RATES if guard.same(cells.get(f),0)]
            allowed = exception_map.get(rid, {}).get('fields', {})
            unexpected = [f for f in zero_fields if f not in allowed or not guard.same(cells[f],allowed[f])]
            if unexpected:
                issues.append({'id':rid,'reason':'UNDECLARED_ZERO_GLOBAL_RATE','fields':unexpected})
            # Structurally marker-like rows must come through a declared state.
            differences = {f for f,v in cells.items() if not guard.same(v,catalog['reference']['cells'].get(f))}
            if set(cells)==set(catalog['reference']['cells']) and differences <= guard.STRUCTURAL_OVERRIDES | {'vfxId'}:
                issues.append({'id':rid,'reason':'UNDECLARED_NEUTRAL_MARKER','action':'declare semanticKey/producer/lifecycle'})
        if rid in exception_map:
            ex = exception_map[rid]
            if any(not guard.same(cells.get(f),v) for f,v in ex['fields'].items()):
                issues.append({'id':rid,'reason':'INTENTIONAL_OVERRIDE_VALUE_CHANGED'})
        (errors if rid in changed else inherited).extend(issues)
    return {'schema':GATE_SCHEMA,'status':'FAIL' if errors else 'PASS','changedRows':sorted(changed),
            'checks':checked,'errors':errors,'inheritedUnchangedFindings':inherited,
            'gameplayValidated':False,'runtimeReachabilityProven':False}


def detector_inventory(path: Path, marker_id: int, event_id: int) -> dict:
    import portkit as pk
    before = digest(path)
    data = pk.port_read({'eventState':{'path':str(path),'markerId':marker_id,'eventId':event_id,
        'oodlePath':str(pk.PROJECT/'tools/WitchyBND-3.0.1.0/oo2core_9_win64.dll')}})
    result = data.get('eventState')
    if result is None or result['sha256'] != before or digest(path) != before:
        raise ValueError('Event inventory unavailable or input changed')
    return result


def assess_detector(definition: dict, inventory: dict) -> list[dict]:
    errors = []
    event_id = definition['eventId']
    if inventory['events'] != [definition['event']]:
        errors.append({'reason':'SHARED_DETECTOR_LOGIC_OR_DUPLICATE_EVENT','eventId':event_id})
    writers = inventory['writers']
    if writers != definition['writers']:
        errors.append({'reason':'SHARED_STATE_HAS_FOREIGN_OR_CHANGED_WRITER','actual':writers})
    initializers = inventory['initializers']
    if len(initializers)!=1 or initializers[0]['eventId']!=0 or initializers[0]['args']!=definition['initializerArgs']:
        errors.append({'reason':'SHARED_DETECTOR_MUST_INITIALIZE_EXACTLY_ONCE','actual':initializers})
    return errors


RECEIPTS = TOOL.parents[1] / 'cache/MarkerGateReceipts-v1'


def receipt_key(candidate_sha: str, base_sha: str | None, events: Path | None, catalog_sha: str,
                declaration: dict | None, strict: bool) -> str:
    """Same bytes, rules and reader give the same verdict; cache by content."""
    import portkit as pk
    exe = pk.proj(pk.CONFIG['portRead'])
    defs = pk.proj(pk.CONFIG['games']['nr']['defs'])
    value = {'schema': GATE_SCHEMA, 'candidate': candidate_sha, 'base': base_sha,
             'events': digest(events) if events is not None else None, 'catalog': catalog_sha,
             'declaration': declaration, 'strict': strict, 'validator': digest(Path(__file__)),
             'guard': digest(Path(guard.__file__)), 'portkit': digest(Path(pk.__file__)), 'reader': digest(exe),
             'defs': sorted((p.name, p.stat().st_size, p.stat().st_mtime_ns) for p in defs.glob('*.xml'))}
    return hashlib.sha256(json.dumps(value, sort_keys=True, ensure_ascii=False).encode()).hexdigest()


def retirement_proofs(candidate, catalog, declaration):
    """Only centrally registered single-producer visuals can be retired by a restored map."""
    proofs = {}
    for key in (declaration or {}).get('retireMarkers', []):
        entry = next((e for e in catalog['markers'] if e['semanticKey'] == key), None)
        if not entry or entry['role'] != 'visual-marker' or not entry.get('retirementProof'):
            raise ValueError(f'No approved visual marker retirement for {key}')
        files = entry['retirementProof']['restoredFiles']
        row = entry['evidence']['rowDataSha256']
        if not files or not row or entry['id'] in proofs:
            raise ValueError(f'Incomplete or duplicate retirement for {key}')
        for rel, expected in files.items():
            path = (candidate.parent / rel).resolve()
            if not path.is_relative_to(candidate.parent.resolve()) or not path.is_file() or digest(path) != expected:
                raise ValueError(f'Retirement requires restored producer file: {rel}')
        proofs[entry['id']] = {'semanticKey': key, 'rowDataSha256': row, 'restoredFiles': files}
    return proofs


def gate(candidate: Path, base: Path | None, out: Path, catalog: dict | None = None,
         declaration: dict | None = None, strict: bool = False, events: Path | None = None,
         receipts: Path | None = None) -> dict:
    catalog_sha = digest(CATALOG)
    before = digest(candidate)
    retire = retirement_proofs(candidate, catalog or load(CATALOG), declaration)
    if retire and base is None:
        raise ValueError('Marker retirement requires a physical source regulation')
    receipt = None
    if receipts is not None and catalog is None:
        receipt = receipts / (receipt_key(before, digest(base) if base is not None else None, events,
                                          catalog_sha, declaration, strict) + '.json')
        if receipt.is_file():
            result = load(receipt)
            result.update(candidate=str(candidate), base=str(base) if base else None, reusedReceipt=receipt.name)
            dump(out, result)
            return result
    catalog, exceptions = declarations(catalog or load(CATALOG), declaration)
    rows, reader_sha = read_rows(candidate, [], hashes=True)
    ci = unique(rows)
    if reader_sha != before:
        raise ValueError('Candidate changed before marker inspection')
    base_sha = None
    if base is not None:
        base_sha = digest(base)
        br, bs = read_rows(base, [], hashes=True)
        if bs != base_sha:
            raise ValueError('Base changed before marker inspection')
        bi = unique(br)
        changed = {i for i,r in ci.items() if i not in bi or r['rowDataSha256'] != bi[i]['rowDataSha256']} | (set(bi)-set(ci))
    else:
        changed = set(ci)
    known = {e['id'] for e in catalog['markers']} | {e['id'] for e in catalog.get('packets',[])}
    # Strict package declarations also ensure inherited registered states stay safe.
    if strict:
        changed |= known & set(ci)
    wanted = sorted((changed | known) & set(ci))
    full, _ = read_rows(candidate, None, wanted)
    result = assess(catalog, full, changed, exceptions)
    declared_ids = {e['id'] for e in (declaration or {}).get('markers',[])}
    for rid in sorted(declared_ids-set(ci)):
        result['errors'].append({'id':rid,'reason':'DECLARED_MARKER_MISSING'})
    for rid in sorted((changed & known)-set(ci)):
        if rid in retire and bi[rid]['rowDataSha256'].lower() == retire[rid]['rowDataSha256'].lower():
            result.setdefault('retiredMarkers', []).append(retire[rid])
            continue
        result['errors'].append({'id':rid,'reason':'REGISTERED_STATE_REMOVED_WITHOUT_RETIRING_ITS_CONTRACT'})
    for rid in sorted(set(retire) - ((changed & known) - set(ci))):
        result['errors'].append({'id': rid, 'reason':'RETIREMENT_REQUIRES_ACTUAL_REMOVAL'})
    definition = catalog.get('combatDetector')
    if definition and definition['markerId'] in ci and events is not None:
        inventory = detector_inventory(events,definition['markerId'],definition['eventId'])
        result['errors'].extend(assess_detector(definition,inventory))
        result['sharedDetector'] = {'eventId':definition['eventId'],'eventSha256':inventory['sha256'],
            'writers':inventory['writers'],'initializerCount':len(inventory['initializers'])}
    elif definition and definition['markerId'] in ci:
        result['errors'].append({'reason':'SHARED_DETECTOR_EVENT_INPUT_REQUIRED'})
    result['status'] = 'FAIL' if result['errors'] else 'PASS'

    if digest(candidate) != before or (base is not None and digest(base) != base_sha):
        raise ValueError('Input changed during marker safety gate')
    if digest(CATALOG) != catalog_sha:
        raise ValueError('Shared marker catalog changed during the check')
    if retire:
        retirement_proofs(candidate, catalog, declaration)
    result.update(candidate=str(candidate),candidateSha256=before,base=str(base) if base else None,
                  baseSha256=base_sha,catalogSha256=catalog_sha,inputUnchanged=True,
                  validatorSha256=digest(Path(__file__)),referenceGuardSha256=digest(Path(guard.__file__)),
                  physicalRows=len(ci),fullRowsRead=len(full),strictRegisteredStates=strict)
    dump(out,result)
    if receipt is not None:
        dump(receipt,result)
    return result


def replay_field_names(fields: list[dict]) -> list[dict]:
    """Translate two reviewed physical aliases into ComponentReplay's NR schema.

    PortRead/marker contracts retain Paramdex names. The replay writer prefers
    the maintained CLI definition: the same s32 is named quaternaryIconId and
    the six-bit tail at 0x241b is split into six one-bit fields. Do not discard
    either value or rely on row-zero defaults for the newly named flags.
    """
    schema = TOOL.parent/'Nightreign-Regulation-CLI/dist/win-x64/schemas/NR/Defs/SpEffectParam.xml'
    defs = [e.attrib['Def'] for e in ET.parse(schema).findall('.//Field')]
    tail = ['dedupeAccumuTrigger','unknown_241b_4','syncTotalHp',
            'unknown_241b_6','dispDartDebuffStacks','unknown_241b_8']
    if 's32 quaternaryIconId' not in defs or any('u8 '+n+':1' not in defs for n in tail):
        raise ValueError('Unreviewed ComponentReplay SpEffect alias layout')
    start = defs.index('u8 dedupeAccumuTrigger:1')
    if defs[start:start+6] != ['u8 '+n+':1' for n in tail]:
        raise ValueError('SpEffect six-bit alias order changed')
    out=[]
    for field in fields:
        name=field['field']
        if name=='darkDiffence':
            out.append({**field,'field':'quaternaryIconId'})
        elif name=='unknown_241b_3':
            if any(type(field[k]) is not int or not 0<=field[k]<=63 for k in ('before','after') if k in field):
                raise ValueError('Six-bit marker value outside physical layout')
            for bit,n in enumerate(tail):
                out.append({**field,'field':n,**{k:(field[k]>>bit)&1 for k in ('before','after') if k in field}})
        else:
            out.append(copy.deepcopy(field))
    return out


def check_exclusive_categories(base: Path, entries: list[dict], ids: set[int]) -> None:
    """An exclusive marker category must belong to the declared markers only, or applying a marker would
    silently remove a real effect of that category (and vice versa)."""
    wanted = {e['overrides']['spCategory'] for e in entries if e.get('overrides', {}).get('spCategory')}
    if not wanted:
        return
    rows, _ = read_rows(base, ['spCategory'])
    clash = sorted({(r['id'], r['cells']['spCategory']) for r in rows if r['cells']['spCategory'] in wanted and r['id'] not in ids})
    if clash:
        raise ValueError('Marker spCategory already used by other effects: '+', '.join(f'{rid}:{cat}' for rid, cat in clash[:10]))


def make_recipe(base: Path, catalog: dict, selected: list[str] | None = None, include_packets: bool = False) -> dict:
    entries = [resolve_marker(key,catalog) for key in selected] if selected else catalog['markers']
    ids = {e['id'] for e in entries}
    if include_packets:
        ids |= {e['id'] for e in catalog.get('packets',[])}
    data, sha = read_rows(base,None,sorted(ids|{0}))
    index = unique(data)
    check_exclusive_categories(base, entries, ids)
    operations = []
    for entry in entries:
        expected = marker_cells(entry['semanticKey'],catalog)
        actual = index.get(entry['id'])
        donor = actual or index.get(0)
        if donor is None or set(donor['cells']) != set(expected):
            raise ValueError('Full marker schema differs; re-review reference for this NR version')
        fields = [{'field':f, **({'before':actual['cells'][f]} if actual else {}), 'after':v}
                  for f,v in expected.items() if actual is None or not guard.same(actual['cells'][f],v)]
        if fields:
            op = {'table':'SpEffectParam','rowId':entry['id'],'occurrence':0,
                  'operation':'PATCH' if actual else 'ADD','fields':replay_field_names(fields)}
            if not actual:
                op.update(donor=str(base),donorRowId=0,afterName=entry['purpose'])
            operations.append(op)
    if include_packets:
        for entry in catalog.get('packets',[]):
            actual = index.get(entry['id'])
            if actual is None:
                raise ValueError('Cannot synthesize a numerical packet from a marker template')
            fields = [{'field':f,'before':actual['cells'][f],'after':v} for f,v in entry['requiredCells'].items()
                      if not guard.same(actual['cells'][f],v)]
            if fields:
                operations.append({'table':'SpEffectParam','rowId':entry['id'],'occurrence':0,'operation':'PATCH','fields':replay_field_names(fields)})
    return {'schema':'EldenNR.MarkerFactoryRecipe.v1','baseSha256':sha,'catalogSha256':digest(CATALOG),
            'rows':operations,'markers':entries,'idReservationPerformed':False,'mutation':False}


def main(argv: list[str] | None = None) -> int:
    parser=argparse.ArgumentParser(description=__doc__)
    sub=parser.add_subparsers(dest='command',required=True)
    p=sub.add_parser('resolve');p.add_argument('semantic_key');p.add_argument('--id',type=int)
    p=sub.add_parser('mechanisms');p.add_argument('--query',help='feature text; lists matching reusable mechanisms')
    p=sub.add_parser('recipe');p.add_argument('--base',required=True);p.add_argument('--out',required=True)
    p.add_argument('--state',action='append');p.add_argument('--declarations');p.add_argument('--include-packets',action='store_true')
    p=sub.add_parser('gate');p.add_argument('--candidate',required=True);p.add_argument('--base');p.add_argument('--out',required=True)
    p.add_argument('--declarations');p.add_argument('--strict',action='store_true');p.add_argument('--events')
    p.add_argument('--no-receipt',action='store_true',help='recheck even when these exact inputs already have a verdict')
    a=parser.parse_args(argv)
    try:
        if a.command=='resolve':
            print(json.dumps(resolve_marker(a.semantic_key,requested_id=a.id),ensure_ascii=False));return 0
        if a.command=='mechanisms':
            cat=validate_catalog(load(CATALOG))
            found=mechanism_matches(a.query,cat) if a.query else cat.get('mechanisms',[])
            print(json.dumps(found,ensure_ascii=False,indent=2));return 0
        out=Path(a.out).resolve()
        inputs=[Path(getattr(a,k)).resolve() for k in ('base','candidate','declarations') if getattr(a,k,None)]
        if out in inputs or out==CATALOG.resolve():
            raise ValueError('Output must not overwrite an input or catalog')
        if a.command=='recipe':
            cat,_=declarations(load(CATALOG),load(Path(a.declarations)) if a.declarations else None)
            result=make_recipe(Path(a.base).resolve(),cat,a.state,a.include_packets);dump(out,result)
            print('PASS|MarkerFactory|Rows='+str(len(result['rows']))+'|Output='+str(out));return 0
        receipts=None if a.no_receipt else RECEIPTS
        result=gate(Path(a.candidate).resolve(),Path(a.base).resolve() if a.base else None,out,
                        declaration=load(Path(a.declarations)) if a.declarations else None,strict=a.strict,
                        events=Path(a.events).resolve() if a.events else None,receipts=receipts)
        print(result['status']+'|MarkerBuildGate|Errors='+str(len(result.get('errors',[])))+'|Report='+str(out))
        return 0 if result['status']=='PASS' else 1
    except (ValueError,OSError,KeyError,TypeError) as exc:
        if getattr(a,'out',None) and 'out' in locals() and out not in locals().get('inputs',[]) and out!=CATALOG.resolve():
            dump(out,{'schema':GATE_SCHEMA,'status':'ERROR','error':str(exc),'gameplayValidated':False})
        print('ERROR|MarkerBuildGate|'+str(exc),file=sys.stderr);return 2


if __name__=='__main__':
    raise SystemExit(main())
