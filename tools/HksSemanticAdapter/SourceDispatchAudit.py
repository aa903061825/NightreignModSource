"""Read-only dispatch audit of exact source callbacks in an isolated Lua VM.

Profiles name mandatory/optional functions and hash-bind a local engine-stub
harness. No source main chunk, I/O, OS, package or engine implementation runs.
Each harness result line is JSON-independent TSV: case ID, actual, expected.
This proves callback selection only; it does not claim game/compiled equivalence.
"""
import argparse,ctypes,hashlib,json,pathlib,re
from SourceFunctionPatch import parse
import HksSemanticAdapter as hks

def sha(raw):return hashlib.sha256(raw).hexdigest()

def callback_progress_contracts(selected,profile):
    """Opt-in bounded lexical guard check, not a global control-flow proof.

    A selected callback may not place a bare-return equality guard for the
    declared persistent latch before every declared native progress call.
    This deliberately checks the literal failure pattern; complex predicates,
    indirect calls and whether the engine resets a latch are not inferred.
    """
    contracts=profile.get('callbackProgressContracts',[])
    if not isinstance(contracts,list):raise ValueError('callbackProgressContracts must be an array')
    functions={row['name']:row for row in selected};rows=[];seen=set()
    for spec in contracts:
        if spec.get('schema')!='EldenNR.HksLatchedProgressContract.v1':raise ValueError('Unknown callback progress schema')
        name=spec['function'];latch=spec['latchVariable'];value=spec['latchedValueToken']
        calls=spec['progressFunctions'];key=(name,latch,value)
        if key in seen:raise ValueError('Repeated callback progress contract')
        seen.add(key)
        if name not in functions or not calls or len(set(calls))!=len(calls) or any(x not in functions for x in calls):
            raise ValueError('Progress contract must bind selected callback/progress functions')
        if not isinstance(latch,str) or not latch.isidentifier() or not isinstance(value,str):raise ValueError('Malformed latch selector')
        value_tokens=hks.lex_hks(value)
        if len(value_tokens)!=1 or value_tokens[0].value!=value:raise ValueError('latchedValueToken must be one literal/constant token')
        tokens=hks.lex_hks(functions[name]['source']);values=[x.value for x in tokens]
        positions={call:[i for i in range(len(values)-1) if values[i]==call and values[i+1]=='('] for call in calls}
        if any(not x for x in positions.values()):raise ValueError('Selected callback lacks a declared progress call')
        first=min(i for indexes in positions.values() for i in indexes)
        guards=[]
        for i in range(len(values)-6):
            row=values[i:i+7]
            if row in (['if',latch,'==',value,'then','return','end'],['if',value,'==',latch,'then','return','end']) and i<first:
                guards.append(dict(callbackLine=tokens[i].line,callbackTokenIndex=i))
        rows.append(dict(schema=spec['schema'],function=name,latchVariable=latch,latchedValueToken=value,
                         progressFunctions=calls,progressCallTokenIndexes=positions,blockingGuards=guards,
                         status='FAIL' if guards else 'PASS',
                         boundary='Literal equality then-bare-return before first declared progress call only; native callback scheduling and arbitrary control flow are not proved.'))
    return rows

def execute_lua51(code):
    """Opt-in existing Lua 5.1 runtime; source syntax is never rewritten."""
    import lupa.lua51 as lua51
    runtime=lua51.LuaRuntime(unpack_returned_tuples=True,register_eval=False,register_builtins=False)
    result=runtime.execute('dofile=nil;loadfile=nil;loadlib=nil;require=nil;io=nil;os=nil;package=nil;python=nil;debug=nil;coroutine=nil\n'+code)
    if not isinstance(result,str):raise ValueError('Harness must return TSV text')
    module=pathlib.Path(lua51.__file__)
    return result,dict(kind='LUPA_LUA51_V1',version=list(lua51.LUA_VERSION),module=str(module),sha256=sha(module.read_bytes()))

def isolated_literals(s,tokens,decls,p):
    """Only opt-in literal data travels with named callbacks; no main chunk."""
    stack=[];depths=[]
    for t in tokens:
        depths.append(len(stack));v=t.value
        if v in ('for','while'):stack.append(v+'_header')
        elif v=='do':
            if stack and stack[-1].endswith('_header'):stack[-1]=stack[-1][:-7]
            else:stack.append(v)
        elif v in ('function','if','repeat'):stack.append(v)
        elif v in ('end','until'):stack.pop()
    lines=s.splitlines()
    selected=[]
    names=p.get('literalTables',[])
    if len(names)!=len(set(names)):raise ValueError('Repeated literal table selector')
    for name in names:
        hits=[i for i,t in enumerate(tokens[:-2]) if t.value==name and tokens[i+1].value=='=' and tokens[i+2].value=='{' and depths[i]==0 and lines[t.line-1].startswith(name)]
        if len(hits)!=1:raise ValueError('Literal table missing or ambiguous: '+name)
        i=hits[0];end=hks.matching_index(tokens,i+2,'{','}')
        for j,t in enumerate(tokens[i+2:end+1],i+2):
            literal_key=t.value.isidentifier() and tokens[j+1].value=='='
            if t.value not in ('{','}','[',']','=',',',';','-','+') and not(literal_key or t.value.startswith(('"',"'")) or re.fullmatch(r'(?:0[xX][0-9a-fA-F]+|\d+(?:\.\d*)?(?:[eE][+-]?\d+)?)',t.value)):
                raise ValueError('Table is not isolated literal data: '+name)
        selected.append(dict(name=name,source=s[tokens[i].start:tokens[end].end]))
    if p.get('includeTopLevelNumericConstants',False):
        for i,t in enumerate(tokens[:-2]):
            if not(t.value.isidentifier() and tokens[i+1].value=='=' and depths[i]==0 and lines[t.line-1].startswith(t.value)):continue
            line=lines[t.line-1].split('--')[0].strip();m=re.fullmatch(r'([A-Za-z_]\w*)\s*=\s*(-?(?:0[xX][0-9a-fA-F]+|\d+(?:\.\d*)?(?:[eE][+-]?\d+)?))',line)
            if m and m[1]==t.value:selected.append(dict(name=t.value,source=line))
    return selected

def lua50_selected_compat(code):
    """Narrow syntax lowering for opt-in HKS callbacks, never changes game data."""
    tokens=hks.lex_hks(code);edits=[]
    for i,t in enumerate(tokens[:-2]):
        if t.value=='#':
            if not tokens[i+1].value.isidentifier() or tokens[i+2].value in ('[','.'):
                raise ValueError('HKS length lowering supports only a simple identifier')
            edits.append((t.start,tokens[i+1].end,'table.getn('+tokens[i+1].value+')'))
        if t.value=='{' and tokens[i+1].value=='...' and tokens[i+2].value=='}':
            edits.append((t.start,tokens[i+2].end,'arg'))
    for a,b,replacement in sorted(edits,reverse=True):code=code[:a]+replacement+code[b:]
    return code,len(edits)

def run(source,profile,report,lua_dll):
    if report.resolve() in (source.resolve(),profile.resolve(),lua_dll.resolve()):raise ValueError('Report cannot overwrite an input')
    raw=source.read_bytes(); s=raw.decode('utf-8-sig');tokens,decls=parse(s)
    p=json.loads(profile.read_text(encoding='utf-8-sig'))
    if p.get('schema')!='EldenNR.HksSourceDispatchAudit.v1':raise ValueError('Unknown profile schema')
    authorities=[]
    for authority in p.get('authorities',[]):
        path=pathlib.Path(authority['path']);digest=sha(path.read_bytes())
        if digest!=authority['sha256']:raise ValueError('Authority input changed: '+str(path))
        authorities.append(dict(path=str(path.resolve()),sha256=digest))
    harness=(profile.parent/p['harness']).resolve()
    if report.resolve()==harness:raise ValueError('Report cannot overwrite an input')
    if any(report.resolve()==pathlib.Path(x['path']).resolve() for x in p.get('authorities',[])):raise ValueError('Report cannot overwrite an input')
    hb=harness.read_bytes()
    if sha(hb)!=p['harnessSha256']:raise ValueError('Harness hash differs')
    tail_code='';tail_names=set();tail_originals=[]
    if p.get('capturedTail'):
        # Reuse the production adapter's complete lexical-closure checks. Only
        # declared literal/capture/function units run, never either main chunk.
        import sys
        replay=pathlib.Path(__file__).parents[1]/'EldenNR-ComponentReplay'
        sys.path.insert(0,str(replay))
        from hks_source_tail import apply_source_tail
        binding=p['capturedTail']
        refs={}
        for key in ('base','spec'):
            ref=binding[key];path=pathlib.Path(ref['path'])
            if not path.is_absolute() or sha(path.read_bytes())!=ref['sha256']:
                raise ValueError('Captured tail input changed: '+key)
            if path.resolve()==report.resolve():raise ValueError('Report cannot overwrite a tail input')
            refs[key]=path
        spec=json.loads(refs['spec'].read_text(encoding='utf-8-sig'))
        before=refs['base'].read_text(encoding='utf-8-sig').replace('\r\n','\n')
        task=dict(kind='HKS_SOURCE_TAIL',componentId='dispatch-audit',componentRoot=str(refs['spec'].parent),spec=spec)
        composed,_,_,conflicts=apply_source_tail(hks,[task],before,'\n')
        actual=s.replace('\r\n','\n')
        # Hash-bound append-only blocks another owner placed inside the captured tail (melee5 on 2.6.8:
        # NRVoice). Each occurs once and declares none of the audited/captured names; only the
        # postimage comparison projects it out, selection below still reads the real source.
        audited={u['name'] for u in spec['units']}|set(spec['requiredFunctions'])|set(p['functions'])|set(p.get('literalTables',[]))
        for block in binding.get('interleavedBlocks',[]):
            raw_block=pathlib.Path(block['path']).read_bytes()
            if sha(raw_block)!=block['sha256']:raise ValueError('Interleaved block changed')
            text=raw_block.decode('utf-8-sig').replace('\r\n','\n')
            if not text.strip() or actual.count(text)!=1:raise ValueError('Interleaved block missing or repeated')
            clash={d['name'] for d in parse(text)[1]}&audited
            clash|={n for n in audited if re.search(r'(?<![\w.])'+re.escape(n)+r'\s*=',text)}
            if clash:raise ValueError('Interleaved block declares audited names: '+','.join(sorted(clash)))
            actual=actual.replace(text,'',1)
        if conflicts or composed.replace('\r\n','\n')!=actual:
            raise ValueError('Actual source differs from complete captured-tail postimage')
        # Source hashes plus exact pre/postimages prove which definition each
        # local captures. Reject undeclared duplicate selection by default.
        tail_names={u['name'] for u in spec['units'] if u['kind'] in ('function','local-function')}
        for name,body in spec['requiredFunctions'].items():
            tail_originals.append(body)
        tail_code='\n'.join(tail_originals+[u['source'] for u in spec['units']])
    selected=[];optional=set(p.get('optionalFunctions',[]));names=p['functions']+list(optional)
    if len(names)!=len(set(names)):raise ValueError('Repeated function selector')
    for name in names:
        ds=[d for d in decls if d['name']==name]
        if not ds and name in optional:continue
        if name in tail_names:
            ds=[d for d in ds if d['parentFunctionId'] is None]
            if not ds:raise ValueError('Captured tail function missing: '+name)
            d=ds[-1]
        else:
            if len(ds)!=1 or ds[0]['parentFunctionId'] is not None:raise ValueError('Function missing or ambiguous: '+name)
            d=ds[0]
        selected.append(dict(name=name,bodyTokenHash=d['bodyTokenHash'],source=s[d['start']:d['end']]))
    if tail_names-set(names):raise ValueError('Every captured tail function must be selected')
    literals=isolated_literals(s,tokens,decls,p)
    dialect=p.get('syntaxLowering')
    if dialect not in (None,'HKS_SELECTED_LUA51_TO_LUA50_V1'):raise ValueError('Unknown syntax lowering')
    runtime_kind=p.get('luaRuntime','LUA50_DLL_V1')
    if runtime_kind not in ('LUA50_DLL_V1','LUPA_LUA51_V1'):raise ValueError('Unknown isolated Lua runtime')
    if runtime_kind=='LUPA_LUA51_V1' and dialect:raise ValueError('Lua 5.1 native runtime cannot use Lua 5.0 syntax lowering')
    code='\n'.join(x['source'] for x in literals)+'\n'+'\n'.join(x['source'] for x in selected if x['name'] not in tail_names)+'\n'+tail_code+'\n'+hb.decode('utf-8-sig')
    lowered=0
    if runtime_kind=='LUPA_LUA51_V1':
        result,runtime_identity=execute_lua51(code)
    else:
        dll=ctypes.CDLL(str(lua_dll.resolve()));dll.lua_open.restype=ctypes.c_void_p
        for n,args in [('lua_settop',[ctypes.c_void_p,ctypes.c_int]),('lua_close',[ctypes.c_void_p]),('luaL_loadbuffer',[ctypes.c_void_p,ctypes.c_char_p,ctypes.c_size_t,ctypes.c_char_p]),('lua_pcall',[ctypes.c_void_p,ctypes.c_int,ctypes.c_int,ctypes.c_int]),('lua_tostring',[ctypes.c_void_p,ctypes.c_int])]:getattr(dll,n).argtypes=args
        dll.lua_tostring.restype=ctypes.c_char_p;state=dll.lua_open()
        if not state:raise ValueError('Lua state unavailable')
        try:
            for n in ['luaopen_base','luaopen_string','luaopen_table','luaopen_math']:
                fn=getattr(dll,n);fn.argtypes=[ctypes.c_void_p];fn(state);dll.lua_settop(state,0)
            code='dofile=nil;loadfile=nil;loadlib=nil;require=nil;io=nil;os=nil;package=nil\n'+code
            if dialect:code,lowered=lua50_selected_compat(code)
            b=code.encode('utf8');rc=dll.luaL_loadbuffer(state,b,len(b),b'hash-bound-dispatch-audit')
            if not rc:rc=dll.lua_pcall(state,0,1,0)
            if rc:raise ValueError((dll.lua_tostring(state,-1)or b'Lua failure').decode())
            result=(dll.lua_tostring(state,-1)or b'').decode()
        finally:dll.lua_close(state)
        runtime_identity=dict(kind=runtime_kind,sha256=sha(lua_dll.read_bytes()))
    if runtime_identity.get('module') and report.resolve()==pathlib.Path(runtime_identity['module']).resolve():
        raise ValueError('Report cannot overwrite an input runtime module')
    cases=[]
    for line in result.splitlines():
        fields=line.split('\t')
        if len(fields)!=3 or not fields[0]:raise ValueError('Invalid harness result row')
        cases.append(dict(caseId=fields[0],actual=fields[1],expected=fields[2],status='PASS' if fields[1]==fields[2] else 'FAIL'))
    if not cases or len({x['caseId'] for x in cases})!=len(cases):raise ValueError('Empty or repeated harness cases')
    progress_contracts=callback_progress_contracts(selected,p)
    for contract in progress_contracts:
        case_id='callback-progress:'+contract['function']+':'+contract['latchVariable']
        if any(x['caseId']==case_id for x in cases):raise ValueError('Repeated progress/harness case')
        cases.append(dict(caseId=case_id,actual='BLOCKED' if contract['blockingGuards'] else 'UNBLOCKED',expected='UNBLOCKED',status=contract['status']))
    if source.read_bytes()!=raw:raise ValueError('Source mutated during read-only audit')
    fail=[x for x in cases if x['status']=='FAIL'];out=dict(schema='EldenNR.HksSourceDispatchAuditResult.v1',status='FAIL' if fail else 'PASS',source=str(source.resolve()),sourceSha256=sha(raw),profile=str(profile.resolve()),profileSha256=sha(profile.read_bytes()),harnessSha256=sha(hb),authorities=authorities,luaRuntime=runtime_identity,functions=[{k:v for k,v in x.items() if k!='source'} for x in selected],caseCount=len(cases),failureCount=len(fail),cases=cases,sourceUnchanged=True,engineApisSimulated=True,gameplayVerified=False)
    if runtime_kind=='LUA50_DLL_V1':out['luaDllSha256']=runtime_identity['sha256']
    if literals:out['literalInputs']=[dict(name=x['name'],sourceSha256=sha(x['source'].encode('utf-8'))) for x in literals]
    if progress_contracts:out['callbackProgressContracts']=progress_contracts
    if dialect:out['syntaxLowering']=dict(mode=dialect,edits=lowered,gameSourceChanged=False)
    report.parent.mkdir(parents=True,exist_ok=True);report.write_text(json.dumps(out,ensure_ascii=False,indent=2),encoding='utf8')
    print(json.dumps({k:out[k] for k in ['status','caseCount','failureCount']}));return bool(fail)

if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('--source',type=pathlib.Path,required=True);a.add_argument('--profile',type=pathlib.Path,required=True);a.add_argument('--report',type=pathlib.Path,required=True)
    a.add_argument('--lua-dll',type=pathlib.Path,default=pathlib.Path(__file__).parents[1]/'DSLuaDecompiler/LuaCompiler/LuaNative/lua502.dll');x=a.parse_args()
    raise SystemExit(1 if run(x.source,x.profile,x.report,x.lua_dll) else 0)
