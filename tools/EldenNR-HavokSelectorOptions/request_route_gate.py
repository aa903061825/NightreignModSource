#!/usr/bin/env python3
"""Verify producer-request preservation and actual descendant animation identity.

The graph proof treats unchanged native CMSG selection as an uninterpreted,
identical operation over identical ordered candidates. It therefore does not
invent offset semantics. A separate adversarial read-view test exposes HKS
translators that resample GetVariable; that test is NOT a live engine trace.
"""
from __future__ import annotations
import argparse
import collections
import hashlib
import json
from pathlib import Path
import sys
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
import compact_selectors as compact


def digest(value: Any) -> str:
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(',', ':'), ensure_ascii=False).encode()).hexdigest()


def functions(project: Path, text: str) -> tuple[Any, list, dict]:
    parser = compact.parser_module(project)
    tokens = parser.lex_hks(text)
    decls, _ = parser.parse_function_declarations(tokens, parser.validate_source_blocks(tokens))
    found: dict[str, list] = collections.defaultdict(list)
    for decl in decls:
        found[decl['name']].append(decl)
    return parser, tokens, found


def actual_setter_program(project: Path, text: str) -> tuple[str, dict[str, str]]:
    _, tokens, decls = functions(project, text)
    setters = decls.get('SetVariable', [])
    compact.need(len(setters) == 1 and setters[0]['parentFunctionId'] is None, 'unique top-level setter required')
    decl = setters[0]
    setter = text[decl['start']:decl['end']]
    starts = [i for i, tok in enumerate(tokens[:-2]) if tok.value == 'g_EldenNR_CompactRouteMapsV1'
              and tokens[i+1].value == '=' and tokens[i+2].value == '{']
    compact.need(len(starts) <= 1, 'ambiguous mirror table')
    table = ''
    if starts:
        i = starts[0]
        depth = 0
        for j in range(i+2, len(tokens)):
            if tokens[j].value == '{': depth += 1
            elif tokens[j].value == '}':
                depth -= 1
                if depth == 0:
                    table = text[tokens[i].start:tokens[j].end]
                    break
        compact.need(bool(table), 'unterminated route map')
    return table + '\n' + setter, {
        name: hashlib.sha256(text[rows[0]['start']:rows[0]['end']].encode()).hexdigest()
        for name, rows in decls.items() if len(rows) == 1}


def exercise_requests(program: str, plan: dict, domains: dict, names: set[str]) -> dict:
    from lupa.lua51 import LuaRuntime
    lua = LuaRuntime(unpack_returned_tuples=True)
    g = lua.globals()
    g.allowed = lua.table_from({n: True for n in names})
    lua.execute('''SetHavokVariable=148; actor=1; mode="same"; samples=0
state={[1]={},[2]={}}; writes={}; requestValue=0
function act(op,name,value)
 if op~=148 then error("wrong opcode") end
 if not allowed[name] then error("unregistered route variable "..name) end
 state[actor][name]=value; writes[#writes+1]={actor,name,value}
end
function GetVariable(name)
 samples=samples+1
 if mode=="zero-view" then return 0 end
 if mode=="forbidden-view" then error("mirror translator resampled a behavior view") end
 return state[actor][name]
end
function resetWrites() writes={};samples=0 end
''')
    lua.execute(program)
    grouped: dict[str, list] = collections.defaultdict(list)
    for m in plan['Mirrors']: grouped[m['SourceVariable']].append(m)
    checks = 0
    source_checks = 0
    resamples = 0
    failures = []
    witness = None
    boundary_checks = 0
    for source, mirrors in sorted(grouped.items()):
        valid = set(domains[source]['values'])
        # Every valid selector index, including currently unused slots, is checked.
        values = sorted(valid | {v for m in mirrors for v in range(m['OldCount'])})
        boundaries = sorted({-1, 0} | {v for m in mirrors for v in (m['OldCount']-1, m['OldCount'], m['OldCount']+1)})
        for actor in (1, 2, 1):
            for mode in ('same', 'zero-view', 'forbidden-view'):
                g.actor = actor; g.mode = mode
                for value in sorted(set(values + boundaries)):
                    g.resetWrites()
                    error = None
                    try:
                        returned = g.SetVariable(source, value)
                        if returned is not None: error = 'source setter return changed'
                    except Exception as exc:
                        error = str(exc).split('\n')[0]
                    source_checks += 1
                    resamples += int(g.samples)
                    original = g.writes[1] if len(g.writes) else None
                    if not original or original[1] != actor or original[2] != source or original[3] != value:
                        error = 'original actor/name/value write changed'
                    if len(g.writes) != len(mirrors)+1:
                        error = error or 'mirror write count differs'
                    for m in mirrors:
                        expected = (m['OldToNew'][value] if 0 <= value < m['OldCount']
                                    else value-m['OldCount']+m['NewCount'] if value >= m['OldCount'] else value)
                        actual = g.state[actor][m['NewVariable']]
                        checks += 1
                        boundary_checks += int(value in boundaries)
                        if error or actual != expected:
                            entry = {'source': source, 'request': value, 'actor': actor, 'readViewModel': mode,
                                     'mirror': m['NewVariable'], 'expected': expected, 'actual': actual, 'error': error}
                            if len(failures) < 120: failures.append(entry)
                            if source == 'CHDFT1ArtsRoute' and value == 2 and mode == 'zero-view' and m['NewVariable'] == 'NRCompact_0b73a15d7d6e4c7a':
                                witness = entry
    unrelated = next(n for n in sorted(names) if n not in grouped and not n.startswith('NRCompact_'))
    g.actor=2; g.mode='forbidden-view'; g.resetWrites(); g.SetVariable(unrelated, 42)
    unchanged = len(g.writes)==1 and g.writes[1][2]==unrelated and g.writes[1][3]==42 and g.samples==0
    return {'passed': not failures and resamples == 0 and unchanged, 'mirrorChecks': checks,
            'sourceWriteChecks': source_checks, 'boundaryStressChecks': boundary_checks,
            'getterCalls': resamples, 'unrelatedSetterUnchanged': unchanged,
            'counterexampleSamples': failures, 'stampConditionalCounterexample': witness,
            'modelScope': 'Adversarial read-view contract test, not observed native execution. The passing translator is independent of every read view.'}


def array_children(node: dict) -> list[dict]:
    rows = [e for e in node['GeneratorChildren'] if e['Path'].startswith('m_generators[')]
    return sorted(rows, key=lambda e: int(e['Path'].split('[')[1].split(']')[0]))


def chosen_binding(node: dict) -> dict | None:
    bindings = (node['Fields'].get('m_variableBindingSet') or {}).get('m_bindings', [])
    rows = [b for b in bindings if b.get('m_memberPath') == 'selectedGeneratorIndex']
    return rows[0] if len(rows) == 1 else None


class GraphProof:
    def __init__(self, before: dict, after: dict, plan: dict, domains: dict, appended_variables: list[str] | None = None):
        self.before = before; self.after = after
        self.a = {n['ObjectIndex']: n for n in before['Nodes']}
        self.b = {n['ObjectIndex']: n for n in after['Nodes']}
        self.plan = {n['Name']: n for n in plan['Nodes']}
        self.domains = domains
        self.appended_variables = list(appended_variables or [])
        self.mirror_names = {m['NewVariable'] for m in plan.get('Mirrors', [])}
        self.visited: set[tuple[int,int]] = set()
        self.failures: list[dict] = []
        self.counter = collections.Counter()
        self.leaves: dict[str, dict] = {}
        self.cmsgs: dict[tuple[int,int], dict] = {}
        self.alignment: dict[int,int] = {}
        self.reverse_alignment: dict[int,int] = {}

    def fail(self, kind: str, a: dict, b: dict, **extra):
        self.failures.append({'kind': kind, 'before': a['Key'], 'after': b['Key'], **extra})

    def pair(self, ai: int, bi: int):
        pair = (ai, bi)
        if pair in self.visited: return
        self.visited.add(pair)
        a, b = self.a[ai], self.b[bi]
        if a['Key'] != b['Key'] or a['Type'] != b['Type']:
            self.fail('generator-identity', a, b); return
        if ai in self.alignment and self.alignment[ai] != bi:
            self.fail('source-alias-split', a, b); return
        if bi in self.reverse_alignment and self.reverse_alignment[bi] != ai:
            self.fail('distinct-generators-aliased', a, b); return
        self.alignment[ai] = bi; self.reverse_alignment[bi] = ai
        self.counter[a['Type']] += 1
        policy = self.plan.get(a['Name']) if a['Type'] == 'hkbManualSelectorGenerator' else None
        if policy:
            aa, bb = array_children(a), array_children(b)
            ab, nb = chosen_binding(a), chosen_binding(b)
            if not ab or not nb or ab['m_variableIndex'].get('Name') != policy['SourceVariable'] or nb['m_variableIndex'].get('Name') != policy['NewVariable']:
                self.fail('selector-source-binding', a, b); return
            af, bf = dict(a['Fields']), dict(b['Fields'])
            for f in ('m_generators','m_variableBindingSet','m_selectedGeneratorIndex'):
                af.pop(f, None); bf.pop(f, None)
            if af != bf:
                self.fail('selector-nonrouting-fields', a, b); return
            ab = json.loads(json.dumps(a['Fields']['m_variableBindingSet']))
            for binding in ab['m_bindings']:
                if binding['m_memberPath']=='selectedGeneratorIndex':
                    binding['m_variableIndex']['Name'] = policy['NewVariable']
            if ab != b['Fields']['m_variableBindingSet']:
                self.fail('selector-extra-binding-change', a, b); return
            domain = self.domains[policy['SourceVariable']]['values']
            if any(v < 0 or v >= len(aa) for v in domain):
                self.fail('unproved-producer-domain', a, b, values=domain, oldCount=len(aa)); return
            if len(aa) != len(policy['OldToNew']) or len(bb) != len(policy['NewChildOldIndices']):
                self.fail('selector-slot-count', a, b); return
            initial = a['Fields']['m_selectedGeneratorIndex']
            expected_initial = policy['OldToNew'][initial] if 0<=initial<len(aa) else initial
            if b['Fields']['m_selectedGeneratorIndex'] != expected_initial:
                self.fail('selector-initial-index', a, b); return
            for index, edge in enumerate(aa):
                target = policy['OldToNew'][index]
                self.counter['producerSlotCases'] += 1
                self.pair(edge['ObjectIndex'], bb[target]['ObjectIndex'])
            # Transition generators are not selector slots.
            ea = {e['Path']:e for e in a['GeneratorChildren'] if not e['Path'].startswith('m_generators[')}
            eb = {e['Path']:e for e in b['GeneratorChildren'] if not e['Path'].startswith('m_generators[')}
        else:
            if a['Fields'] != b['Fields']:
                self.fail('generator-fields-or-final-animation', a, b); return
            ea = {e['Path']:e for e in a['GeneratorChildren']}
            eb = {e['Path']:e for e in b['GeneratorChildren']}
        if set(ea) != set(eb):
            self.fail('generator-edge-set', a, b); return
        for path in ea:
            self.pair(ea[path]['ObjectIndex'], eb[path]['ObjectIndex'])
        if a['Type'] == 'hkbClipGenerator':
            f = a['Fields']; key = digest(f)
            self.leaves[key] = {'node': a['Name'], 'physicalAnimation': f.get('m_animationName'),
                                'physicalInternalPath': (f.get('m_animationInternalId') or {}).get('Name'),
                                'completeClipFieldsSha256': key}
        if a['Type'] == 'CustomManualSelectorGenerator':
            f=a['Fields']
            self.cmsgs[pair] = {'node': a['Name'], 'logicalRequestAnimId': f['m_animId'],
                               'nativeOffsetType': f['m_offsetType'],
                               'orderedCandidateCount': len(array_children(a)),
                               'candidateRoots': [e['Key'] for e in array_children(a)],
                               'beforeObjectIndex': ai, 'afterObjectIndex': bi}

    def run(self) -> dict:
        an = collections.defaultdict(list); bn = collections.defaultdict(list)
        for n in self.a.values(): an[n['Key']].append(n)
        for n in self.b.values(): bn[n['Key']].append(n)
        # Include uncompressed siblings that consume any reviewed source variable.
        roots=[]
        for n in self.a.values():
            binding = chosen_binding(n)
            source = binding['m_variableIndex'].get('Name') if binding else None
            if n['Name'] in self.plan or source in self.domains:
                roots.append(n)
        for n in roots:
            matches=bn[n['Key']]
            if len(an[n['Key']]) != 1 or len(matches)!=1:
                self.fail('ambiguous-reviewed-root', n, matches[0] if matches else n); continue
            self.pair(n['ObjectIndex'], matches[0]['ObjectIndex'])
        changed=set(self.plan)
        def untouched(nodes):
            return collections.Counter((n['Key'], digest(n['Fields'])) for n in nodes if n['Name'] not in changed)
        unchanged = untouched(self.before['Nodes']) == untouched(self.after['Nodes'])
        tables = all(self.before[k]==self.after[k] for k in ('EventNames','AnimationNames','CharacterPropertyNames'))
        av={v['Name']:v for v in self.before['Variables']}
        bv={v['Name']:v for v in self.after['Variables']}
        from appended_variable_equivalence import compare_variables
        variable_proof = compare_variables(self.before, self.after, self.appended_variables, set(self.domains) | self.mirror_names)
        source_vars = variable_proof['passed']
        return {'passed': not self.failures and unchanged and tables and source_vars,
                'reviewedRootCount':len(roots), 'pairedGenerators':len(self.visited),
                'counts':dict(self.counter), 'unchangedNonCompactedNodeMultiset':unchanged,
                'unchangedNativeEventAnimationPropertyTables':tables,
                'unchangedOriginalVariables':source_vars,
                'appendedVariableIndexEquivalence':variable_proof,
                'diffCount':len(self.failures)+int(not unchanged)+int(not tables)+int(not source_vars),
                'diffs':self.failures, 'finalPhysicalClips':list(self.leaves.values()),
                'nativeLogicalRequests':list(self.cmsgs.values()),
                'proofScope':'Actual object-identity graph bisimulation, including bindings, aliases, native CMSG ordered candidates, defaults, complete clip fields and physical paths. Native selection is kept identical for every key, not reimplemented from node names.'}


def run(args) -> dict:
    before=compact.read_json(args.before); after=compact.read_json(args.after)
    plan=compact.read_json(args.plan); contract=compact.read_json(args.contract)
    compact.need(before['InputSha256']==plan['ExpectedInputSha256'], 'plan / before graph identity')
    compact.need(contract['sourceGraphSha256']==before['InputSha256'], 'contract / before graph identity')
    compact.need(contract['status']=='reviewed-integer-domains', 'producer domains not reviewed')
    text=args.hks.read_text(encoding='utf-8-sig')
    program, hashes = actual_setter_program(args.project, text)
    reviewed={name: expected==hashes.get(name) for name,expected in contract['writerFunctionsSha256'].items()}
    from producer_contract import writer_inventory
    actual_inventory=writer_inventory(args.project,text,contract['sources'])
    inventory_unchanged=actual_inventory==contract.get('writerInventory')
    names,_ = compact.checked_route_names(args.project,plan,args.name_table)
    requests=exercise_requests(program,plan,contract['sources'],{name for _,name in names})
    graph=GraphProof(before,after,plan,contract['sources'],getattr(args,'appended_variable',[])).run()
    plan_contract=(plan.get('ProducerContractSha256')==compact.sha(args.contract))
    result={'schema':'EldenNR.RequestRouteGate.v1',
            'passed':requests['passed'] and graph['passed'] and all(reviewed.values()) and plan_contract and inventory_unchanged,
            'hks':str(args.hks),'hksSha256':compact.sha(args.hks),'planSha256':compact.sha(args.plan),
            'beforeGraphSha256':before['InputSha256'],'afterGraphSha256':after['InputSha256'],
            'producerContractSha256':compact.sha(args.contract),'planPinsProducerContract':plan_contract,
            'producerFunctionsUnchanged':reviewed,'producerWriterInventoryUnchanged':inventory_unchanged,
            'actualWriterInventory':actual_inventory,'requestValuePreservation':requests,'finalClipGraph':graph,
            'liveGameplayVerified':False}
    compact.write_json(args.output,result)
    print(('REQUEST_ROUTE_GATE_PASS' if result['passed'] else 'REQUEST_ROUTE_GATE_REJECT'),
          'requestChecks='+str(requests['mirrorChecks']), 'getterCalls='+str(requests['getterCalls']),
          'graphDiffs='+str(graph['diffCount']), 'generators='+str(graph['pairedGenerators']),
          'clips='+str(len(graph['finalPhysicalClips'])), 'cmsgs='+str(len(graph['nativeLogicalRequests'])))
    return result


def main() -> int:
    ap=argparse.ArgumentParser(description=__doc__)
    for name in ('project','before','after','plan','contract','hks','name-table','output'):
        ap.add_argument('--'+name,type=Path,required=True)
    ap.add_argument('--appended-variable',action='append',default=[],help='Explicitly declared new tail append; original variables and compaction sources/mirrors cannot be relaxed.')
    args=ap.parse_args()
    try:
        return 0 if run(args)['passed'] else 1
    except Exception as exc:
        print('REQUEST_ROUTE_GATE_ERROR:',str(exc),file=sys.stderr)
        return 2


if __name__=='__main__':
    raise SystemExit(main())
