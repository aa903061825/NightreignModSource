#!/usr/bin/env python3
"""Pinned selector-slot compaction planning and token-aware HKS mirror integration.

Uses HavokGraphMergeTool's actual-object inventory and HksSemanticAdapter lexer.
Does not guess node identity from a name, edit native selectors, or claim a crash
cause. The native writer independently validates every preimage and readback.
"""
from __future__ import annotations
import argparse
import hashlib
import importlib.util
import json
import sys
from collections import defaultdict
from pathlib import Path


def need(ok: bool, message: str) -> None:
    if not ok:
        raise ValueError('COMPACT_SELECTORS: ' + message)


def sha(path: Path) -> str:
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def read_json(path: Path):
    return json.loads(path.read_bytes().decode('utf-8-sig'))


def write_json(path: Path, data) -> None:
    need(not path.exists(), 'output already exists: ' + str(path))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes((json.dumps(data, ensure_ascii=False, indent=2)+'\n').encode('utf-8'))


def endpoint_compact(children: list[int]) -> tuple[list[int], list[int]]:
    unique = list(dict.fromkeys(children))
    # Preserve both endpoint identities. This also preserves clamp-to-endpoint
    # and default-zero policies for invalid indices, rather than guessing one.
    if unique[-1] != children[-1]:
        if children[-1] != children[0]:
            unique.remove(children[-1])
        unique.append(children[-1])
    chosen = [children.index(x) for x in unique]
    chosen[-1] = len(children)-1
    mapping = [unique.index(x) for x in children]
    mapping[-1] = len(unique)-1
    assert mapping[0] == 0 and mapping[-1] == len(chosen)-1
    assert all(children[i] == children[chosen[mapping[i]]] for i in range(len(children)))
    return chosen, mapping


def make_plan(args) -> None:
    g = read_json(args.inventory)
    need(g['Schema'] == 'EldenNR.NamedSemanticGraph.v1', 'inventory schema')
    need(g['InputSha256'] == sha(args.input), 'inventory/input mismatch')
    need(g['RegistrySha256'] == sha(args.registry), 'inventory/registry mismatch')
    variables = set(args.variable)
    need(bool(variables), 'explicit source variables required')
    available = set(g['VariableNames'])
    need(variables <= available, 'unknown source variables')
    contract_path = getattr(args, 'producer_contract', None)
    need(contract_path is not None, 'reviewed producer contract is required')
    contract = read_json(contract_path)
    need(contract.get('schema') == 'EldenNR.SelectorProducerDomains.v1', 'producer contract schema')
    need(contract.get('sourceGraphSha256') == g['InputSha256'], 'producer contract / source graph mismatch')
    need(contract.get('status') == 'reviewed-integer-domains', 'unreviewed producer domains')
    domains = contract['sources']
    source_hks=Path(contract['sourceHks'])
    need(source_hks.is_file() and sha(source_hks)==contract['sourceHksSha256'], 'producer HKS identity')
    from producer_contract import writer_inventory
    need(writer_inventory(args.project if hasattr(args,'project') else Path(__file__).resolve().parents[2],
                          source_hks.read_text(encoding='utf-8-sig'),domains)==contract.get('writerInventory'),
         'producer writer inventory needs review')
    need(variables <= set(domains), 'missing producer variable domain')
    infos = {v['Name']: v for v in g['Variables']}
    for name in variables:
        value_type = infos[name]['Info']['m_type']
        need(value_type in (1, 2, 3), 'producer is not an integer: ' + name)
        bits = {1: 8, 2: 16, 3: 32}[value_type]
        values = domains[name]['values']
        need(values and all(type(v) is int and -(1 << (bits-1)) <= v < (1 << (bits-1)) for v in values),
             'producer domain needs an unproved native conversion: ' + name)
    nodes = []; mirrors = {}; skipped=[]
    name_counts = defaultdict(int)
    for n in g['Nodes']:
        if n['Type'] == 'hkbManualSelectorGenerator': name_counts[n['Name']]+=1
    for n in g['Nodes']:
        if n['Type'] != 'hkbManualSelectorGenerator': continue
        f=n['Fields']; bs=f.get('m_variableBindingSet') or {}; bindings=bs.get('m_bindings',[])
        selected=[b for b in bindings if b.get('m_memberPath')=='selectedGeneratorIndex']
        if len(selected)!=1: continue
        b=selected[0]; source=b['m_variableIndex'].get('Name')
        if source not in variables: continue
        edges=[x for x in n['GeneratorChildren'] if x['Path'].startswith('m_generators[')]
        edges.sort(key=lambda x:int(x['Path'].split('[')[1].split(']')[0]))
        children=[x['ObjectIndex'] for x in edges]
        if any(v < 0 or v >= len(children) for v in domains[source]['values']):
            skipped.append({'name': n['Name'], 'sourceVariable': source,
                            'reason': 'producer-domain-exceeds-selector-domain',
                            'values': domains[source]['values'], 'childCount': len(children)})
            continue
        if len(children)==len(set(children)): continue
        chosen,mapping=endpoint_compact(children)
        if len(chosen)==len(children):
            skipped.append({'name':n['Name'],'reason':'endpoint-preservation already minimal'});continue
        need(name_counts[n['Name']]==1, 'ambiguous selector '+n['Name'])
        need(not f['m_selectedIndexCanChangeAfterActivate'] and f['m_indexSelector'] is None,
             'live/custom selector '+n['Name'])
        need(not f['m_generatorPreDeleteIndex'] and len(bindings)==1 and bs['m_indexOfBindingToEnable']==-1,
             'indexed side effects '+n['Name'])
        need(b['m_bitIndex']==-1 and b['m_bindingType']==0, 'nonplain binding')
        signature=json.dumps([source,mapping],separators=(',',':'))
        key='NRCompact_'+hashlib.sha256(signature.encode()).hexdigest()[:16]
        m={'SourceVariable':source,'NewVariable':key,'OldToNew':mapping,
           'OldCount':len(children),'NewCount':len(chosen)}
        need(key not in mirrors or mirrors[key]==m, 'private hash collision')
        mirrors[key]=m
        nodes.append({'Name':n['Name'],'SourceVariable':source,'NewVariable':key,
                      'ExpectedChildObjectIndices':children,'NewChildOldIndices':chosen,'OldToNew':mapping})
    need(nodes, 'no eligible selectors')
    p={'Schema':'EldenNR.SelectorCompaction.v1','ExpectedInputSha256':sha(args.input),
       'ExpectedRegistrySha256':sha(args.registry),'Mirrors':sorted(mirrors.values(),key=lambda x:x['NewVariable']),
       'Nodes':sorted(nodes,key=lambda x:x['Name'])}
    p['ProducerContractPath'] = str(contract_path.resolve())
    p['ProducerContractSha256'] = sha(contract_path)
    write_json(args.output,p)
    write_json(args.output.with_suffix('.planning.json'), {'schema':'EldenNR.SelectorCompaction.Planning.v1',
        'inventory':str(args.inventory),'inventorySha256':sha(args.inventory),'requestedVariables':sorted(variables),
        'selectedNodes':len(nodes),'mirrors':len(mirrors),'skipped':skipped,
        'slotsBefore':sum(len(n['OldToNew']) for n in nodes),
        'slotsAfter':sum(len(n['NewChildOldIndices']) for n in nodes)})
    print('PLAN',len(nodes),'selectors',len(mirrors),'mirrors',len(skipped),'endpoint-minimal skipped')


def parser_module(project: Path):
    name='eldennr_compaction_hks_parser'
    spec=importlib.util.spec_from_file_location(name,project/'tools/HksSemanticAdapter/HksSemanticAdapter.py')
    need(spec is not None and spec.loader is not None,'semantic parser unavailable')
    module=importlib.util.module_from_spec(spec);sys.modules[name]=module;spec.loader.exec_module(module)
    return module


def lua_insert(plan: dict) -> str:
    groups=defaultdict(list)
    for m in plan['Mirrors']:groups[m['SourceVariable']].append(m)
    lines=['-- BEGIN EldenNR private compact route mirrors v1', 'g_EldenNR_CompactRouteMapsV1 = {']
    for source,rows in sorted(groups.items()):
        lines.append('    ['+json.dumps(source)+'] = {')
        for m in rows:
            lines.append('        {name='+json.dumps(m['NewVariable'])+', oldCount='+str(m['OldCount'])+
                ', newCount='+str(m['NewCount'])+', map={'+','.join(map(str,m['OldToNew']))+'}},')
        lines.append('    },')
    lines.extend(['}', '', '''function SetVariable(name, value)
    act(SetHavokVariable, name, value)
    local routes = g_EldenNR_CompactRouteMapsV1[name]
    if routes ~= nil then
        -- Translate the producer request; do not resample a behavior-view value.
        -- No per-character cached values: each invocation uses its current actor.
        local index = value
        for i = 1, #routes do
            local entry = routes[i]
            local mapped = index
            if index >= 0 and index < entry.oldCount then
                mapped = entry.map[index + 1]
            elseif index >= entry.oldCount then
                mapped = index - entry.oldCount + entry.newCount
            end
            act(SetHavokVariable, entry.name, mapped)
        end
    end
end''', '-- END EldenNR private compact route mirrors v1'])
    return '\n'.join(lines)


def integrate_hks(args) -> None:
    p=read_json(args.plan)
    need(p['Schema']=='EldenNR.SelectorCompaction.v1','plan schema')
    need(sha(args.input)==args.expected_sha256,'HKS preimage identity')
    need(not args.output.exists() and not args.report.exists(),'output exists')
    raw=args.input.read_bytes();bom=b'\xef\xbb\xbf' if raw.startswith(b'\xef\xbb\xbf') else b''
    text=raw[len(bom):].decode('utf-8');parser=parser_module(args.project)
    tokens=parser.lex_hks(text);ends=parser.validate_source_blocks(tokens);decl,_=parser.parse_function_declarations(tokens,ends)
    funcs=[d for d in decl if d['name']=='SetVariable']
    need(len(funcs)==1 and funcs[0]['parentFunctionId'] is None,'SetVariable identity/override')
    f=funcs[0];before=text[f['start']:f['end']]
    need([t.value for t in parser.lex_hks(before)]==[t.value for t in parser.lex_hks(
        'function SetVariable(name, value) act(SetHavokVariable, name, value) end')], 'setter contract changed')
    need('g_EldenNR_CompactRouteMapsV1' not in text and not any(m['NewVariable'] in text for m in p['Mirrors']), 'name collision')
    # Direct act(SetHavokVariable,...) bypasses would leave mirrored state stale.
    bypass=[]
    for i,t in enumerate(tokens):
        if t.value!='SetHavokVariable':continue
        is_definition=(i+1<len(tokens) and tokens[i+1].value=='=')
        inside=f['start']<=t.start<f['end']
        if not is_definition and not inside:bypass.append({'line':t.line,'token':t.index})
    need(not bypass,'direct Havok setter bypasses: '+str(bypass))
    contract_path=Path(p.get('ProducerContractPath',''))
    need(contract_path.is_file() and sha(contract_path)==p.get('ProducerContractSha256'), 'producer contract identity')
    contract=read_json(contract_path)
    for name,expected in contract['writerFunctionsSha256'].items():
        matches=[d for d in decl if d['name']==name]
        need(len(matches)==1 and hashlib.sha256(text[matches[0]['start']:matches[0]['end']].replace('\r\n','\n').encode()).hexdigest()==expected,
             'producer function needs renewed review: '+name)
    from producer_contract import writer_inventory
    need(writer_inventory(args.project,text,contract['sources'])==contract.get('writerInventory'),
         'new or changed source-route writer needs review')
    insert=lua_insert(p);out=text[:f['start']]+insert+text[f['end']:]
    out_tokens=parser.lex_hks(out);out_ends=parser.validate_source_blocks(out_tokens)
    out_decl,_=parser.parse_function_declarations(out_tokens,out_ends)
    # Anonymous display names contain source line numbers; compare their actual
    # source bytes, not a synthetic <anonymous@line> label shifted by insertion.
    old_signatures=[(d['declarationKind'], None if d['declarationKind']=='anonymous' else d['name'],
                     text[d['start']:d['end']]) for d in decl if d['name']!='SetVariable']
    new_signatures=[(d['declarationKind'], None if d['declarationKind']=='anonymous' else d['name'],
                     out[d['start']:d['end']]) for d in out_decl if d['name']!='SetVariable']
    need(old_signatures==new_signatures,'unrelated function changed')
    need((bom+(out[:f['start']]+before+out[f['start']+len(insert):]).encode('utf-8'))==raw, 'reverse delta bytes differ')
    args.output.parent.mkdir(parents=True,exist_ok=True);args.output.write_bytes(bom+out.encode('utf-8'))
    write_json(args.report, {'schema':'EldenNR.SelectorCompaction.Hks.v1','status':'PASS','input':str(args.input),
        'inputSha256':sha(args.input),'output':str(args.output),'outputSha256':sha(args.output),
        'planSha256':sha(args.plan),'originalFunction':before,'insertedLua':insert,
        'unchangedFunctions':len(old_signatures),'directSetterBypasses':bypass,'reverseDeltaByteIdentical':True,
        'rootFunctionCountUnchanged':len(decl)==len(out_decl),'gameplayVerified':False})
    print('HKS_PASS unchanged_functions='+str(len(old_signatures)))


def checked_route_names(project: Path, plan: dict, table: Path):
    """Validate the real engine-global name table, not a permissive Lua mock."""
    spec = importlib.util.spec_from_file_location('eldennr_compact_name_ids',
        project/'tools/HksSemanticAdapter/NameIdTable.py')
    need(spec is not None and spec.loader is not None, 'NameId parser unavailable')
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    raw = table.read_bytes(); _, rows = module.parse(raw)
    names = {name for _, name in rows}
    required = {m[key] for m in plan['Mirrors'] for key in ('SourceVariable', 'NewVariable')}
    missing = sorted(required - names)
    need(not missing, 'unregistered compact route variables: ' + ', '.join(missing))
    return rows, hashlib.sha256(raw).hexdigest()


def test_lua(args) -> None:
    from lupa.lua51 import LuaRuntime
    p=read_json(args.plan);h=read_json(args.integration);need(h['planSha256']==sha(args.plan),'integration/plan mismatch')
    registered_rows, name_table_sha = checked_route_names(args.project, p, args.name_table)
    need(sha(Path(h['output'])) == h['outputSha256'], 'integrated HKS bytes changed')
    lua=LuaRuntime(unpack_returned_tuples=True)
    lua.execute('''SetHavokVariable=148; actor=1; state={[1]={},[2]={}}; writes={}
function act(code,name,value)
 if code ~= 148 then error('wrong opcode') end
 if not allowed_names[name] then error('unregistered variable: '..name) end
 state[actor][name]=value;writes[#writes+1]={actor,name,value}
end
function GetVariable(name) return state[actor][name] end
function resetWrites() writes={} end
''')
    lua.globals().allowed_names=lua.table_from({name: True for _, name in registered_rows})
    lua.execute(h['insertedLua']);g=lua.globals();mirrors=defaultdict(list)
    for m in p['Mirrors']:mirrors[m['SourceVariable']].append(m)
    checks=0
    for name,rows in mirrors.items():
        values=sorted(set([-2147483648,-32768,-128,-1,0,127,255,999,32767,2147483647]+
            [v for m in rows for v in range(m['OldCount']+3)]))
        for actor in (1,2,1):
            g.actor=actor
            for value in values:
                g.resetWrites();result=g.SetVariable(name,value)
                need(result is None,'setter return changed')
                need(len(g.writes)==len(rows)+1,'original setter must run exactly once')
                need(g.writes[1][2]==name and g.writes[1][3]==value,'original write changed')
                for m in rows:
                    expected=m['OldToNew'][value] if 0<=value<m['OldCount'] else value-m['OldCount']+m['NewCount'] if value>=m['OldCount'] else value
                    need(g.state[actor][m['NewVariable']]==expected,'mirror result mismatch')
                    checks+=1
    unrelated=next(name for _,name in registered_rows if name not in mirrors and not name.startswith('NRCompact_'))
    g.actor=1;g.resetWrites();g.SetVariable(unrelated,42)
    need(len(g.writes)==1 and g.state[1][unrelated]==42,'unrelated setter changed')
    unknown='__EldenNR_Unregistered_Compaction_Test__'
    need(unknown not in {name for _,name in registered_rows},'test sentinel collision')
    rejected=lua.eval('function(n) return not pcall(act,148,n,0) end')(unknown)
    need(rejected,'unregistered writes were not rejected')
    need(sha(args.name_table)==name_table_sha,'name table changed during tests')
    proofs=0;invalid_proofs=0
    for n in p['Nodes']:
        old=n['ExpectedChildObjectIndices'];new=[old[i] for i in n['NewChildOldIndices']]
        for value in range(len(old)):
            need(old[value]==new[n['OldToNew'][value]],'object identity mismatch');proofs+=1
        # Exercise three conventional bounds policies without claiming which one
        # the game uses: strict rejection, endpoint clamp, and default-zero.
        for value in [-32768,-1,len(old),len(old)+1,32767]:
            mapped=value-len(old)+len(new) if value>=len(old) else value
            for mode in ('reject','clamp','zero'):
                def chosen(xs,index):
                    if 0<=index<len(xs):return xs[index]
                    if mode=='reject':return None
                    if mode=='zero':return xs[0]
                    return xs[0] if index<0 else xs[-1]
                need(chosen(old,value)==chosen(new,mapped),'invalid index policy changed');invalid_proofs+=1
    write_json(args.output, {'schema':'EldenNR.SelectorCompaction.LuaTests.v2','status':'PASS',
        'nameTable':str(args.name_table),'nameTableSha256':name_table_sha,'registeredNameCount':len(registered_rows),
        'registeredPrivateMirrorCount':len(p['Mirrors']),'undeclaredVariableWritesRejected':True,
        'luaVersion':lua.eval('_VERSION'),'mirroredWriteChecks':checks,'legalObjectIdentityChecks':proofs,
        'invalidPolicyChecks':invalid_proofs,'actorsAlternated':True,'unrelatedVariablePassThrough':True,
        'originalSetterCallCountPreserved':True,'planSha256':sha(args.plan),'integrationSha256':sha(args.integration),
        'limits':'Lua 5.1 with mocked game APIs; not gameplay or Havok allocator stability.'})
    print('LUA_PASS',checks,'writes',proofs,'legal inputs',invalid_proofs,'bounds policy checks')


def main() -> None:
    ap=argparse.ArgumentParser(description=__doc__);sub=ap.add_subparsers(dest='command',required=True)
    a=sub.add_parser('plan');a.add_argument('--inventory',type=Path,required=True);a.add_argument('--input',type=Path,required=True)
    a.add_argument('--registry',type=Path,required=True);a.add_argument('--variable',action='append',required=True);a.add_argument('--output',type=Path,required=True);a.set_defaults(run=make_plan)
    a.add_argument('--producer-contract',type=Path,required=True)
    a=sub.add_parser('integrate-hks');a.add_argument('--project',type=Path,required=True);a.add_argument('--plan',type=Path,required=True)
    a.add_argument('--input',type=Path,required=True);a.add_argument('--expected-sha256',required=True)
    a.add_argument('--output',type=Path,required=True);a.add_argument('--report',type=Path,required=True);a.set_defaults(run=integrate_hks)
    a=sub.add_parser('test-lua');a.add_argument('--project',type=Path,required=True);a.add_argument('--name-table',type=Path,required=True);a.add_argument('--plan',type=Path,required=True);a.add_argument('--integration',type=Path,required=True);a.add_argument('--output',type=Path,required=True);a.set_defaults(run=test_lua)
    args=ap.parse_args();args.run(args)


if __name__=='__main__':main()
