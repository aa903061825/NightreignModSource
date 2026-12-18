"""Read-only fixed-arity and hot-table source checks; engine behavior is not inferred."""
from __future__ import annotations

import hashlib
from functools import lru_cache
import json
import re
import sys
from collections import Counter, deque
from pathlib import Path

ADAPTER = Path(__file__).resolve().parents[1] / 'HksSemanticAdapter'
sys.path.insert(0, str(ADAPTER))
import HksSemanticAdapter as hks

LIMIT = 32
HOT = ('GetEquipType', 'IsNodeActive', 'EldenNREquipCategoryIn')


def parse(source):
    tokens = hks.lex_hks(source)
    ends = hks.validate_source_blocks(tokens)
    decls, _ = hks.parse_function_declarations(tokens, ends)
    return tokens, decls, ends


def split_arguments(tokens, opening, ends):
    closing = hks.matching_index(tokens, opening, '(', ')')
    arguments, start, i = [], opening + 1, opening + 1
    pairs = {'(': ')', '[': ']', '{': '}'}
    while i < closing:
        value = tokens[i].value
        if value == 'function':
            i = ends[i] + 1
            continue
        if value in pairs:
            i = hks.matching_index(tokens, i, value, pairs[value]) + 1
            continue
        if value == ',':
            arguments.append(tokens[start:i])
            start = i + 1
        i += 1
    if start < closing:
        arguments.append(tokens[start:closing])
    elif arguments:
        raise ValueError('Empty trailing call argument')
    return arguments, closing


def calls(tokens, decls, ends, names=None):
    headers = set()
    for d in decls:
        headers.update(range(d['startIndex'], d['bodyStartIndex']))
    result = []
    for i, token in enumerate(tokens[:-1]):
        if token.kind != 'ident' or i in headers or (names is not None and token.value not in names):
            continue
        if tokens[i + 1].value != '(':
            continue
        args, close = split_arguments(tokens, i + 1, ends)
        result.append({'name': token.value, 'index': i, 'line': token.line,
                       'args': args, 'close': close})
    return result


def is_expanding_call(tokens):
    """Recognize a complete postfix-call expression, excluding parentheses/unary/operators."""
    if not tokens:
        return False
    i, last_call = 0, False
    if tokens[0].kind == 'ident':
        i = 1
    elif tokens[0].value == '(':
        i = hks.matching_index(tokens, 0, '(', ')') + 1
    else:
        return False
    while i < len(tokens):
        value = tokens[i].value
        if value in ('.', ':') and i + 1 < len(tokens) and tokens[i + 1].kind == 'ident':
            i += 2
            last_call = False
        elif value == '[':
            i = hks.matching_index(tokens, i, '[', ']') + 1
            last_call = False
        elif value == '(':
            i = hks.matching_index(tokens, i, '(', ')') + 1
            last_call = True
        elif value == '{':
            i = hks.matching_index(tokens, i, '{', '}') + 1
            last_call = True
        elif tokens[i].kind == 'string':
            i += 1
            last_call = True
        else:
            return False
    return last_call


def alias_initialization(tokens, declaration):
    """Only the exact leading type-guarded native node alias constructor is exempt."""
    start = declaration['bodyStartIndex']
    name = 'g_EldenNRNativeKitNodeAliases'
    prefix = ['if', 'type', '(', name, ')', '~=', '"table"', 'then', name, '=', '{']
    if [x.value for x in tokens[start:start + len(prefix)]] != prefix:
        return set()
    opening = start + len(prefix) - 1
    closing = hks.matching_index(tokens, opening, '{', '}')
    if tokens[closing + 1].value != 'end':
        return set()
    return set(range(opening, closing + 1))


def constant_constructor(tokens, opening, closing):
    permitted = {'{', '}', '[', ']', '=', ',', ';', '-', 'true', 'false', 'nil'}
    return all(x.value in permitted or x.kind in ('number', 'string')
               for x in tokens[opening:closing + 1])


def guarded_constructor(tokens, ends, declaration, opening):
    # Report suppression requires a type(table) guard of the same global being assigned.
    for i in range(declaration['bodyStartIndex'], opening):
        if tokens[i].value != 'if':
            continue
        p = tokens[i:i + 11]
        if len(p) < 11:
            continue
        values = [x.value for x in p]
        if (values[:3] == ['if', 'type', '('] and values[4:8] == [')', '~=', '"table"', 'then']
                and values[3] == values[8] and values[9:11] == ['=', '{']):
            close = hks.matching_index(tokens, i + 10, '{', '}')
            if i + 10 <= opening <= close:
                return True
    return False


def request_blend_issues(source, tokens, decls, ends):
    """Detect dispatch fed by the optional, unforwarded GetAttackRequest blend.

    Native callers legitimately omit the second argument for pure classification.
    Follow exact parameter forwarding into a real half-blend emitter instead of
    banning those native calls or pretending a two-argument harness is the caller.
    """
    named = {d['name']: d for d in decls if d['parentFunctionId'] is None}
    request = named.get('GetAttackRequest')
    if not request or 'blend_type' not in request['parameters']:
        return []
    all_calls = list(calls(tokens, decls, ends))
    sinks = {'ExecEventHalfBlend', 'ExecEventHalfBlendNoReset'}

    def flows(name, position, seen):
        if (name, position) in seen or len(seen) > 12:
            return False
        d = named.get(name)
        if not d or position >= len(d['parameters']):
            return False
        parameter = d['parameters'][position]
        for call in all_calls:
            if not d['bodyStartIndex'] <= call['index'] < d['endIndex']:
                continue
            # A locally supplied/defaulted value is not this missing argument.
            if any(tokens[i].value == parameter and tokens[i+1].value == '='
                   for i in range(d['bodyStartIndex'], call['index']-1)):
                continue
            for arg_index, arg in enumerate(call['args']):
                if len(arg) != 1 or arg[0].value != parameter:
                    continue
                if call['name'] in sinks and arg_index == 1:
                    return True
                if flows(call['name'], arg_index, seen | {(name, position)}):
                    return True
        return False

    position = request['parameters'].index('blend_type')
    if not flows('GetAttackRequest', position, set()):
        return []
    issues = []
    for call in all_calls:
        if call['name'] != 'GetAttackRequest' or len(call['args']) > position:
            continue
        if call['args'] and (is_expanding_call(call['args'][-1]) or
                            any(t.value == '...' for t in call['args'][-1])):
            continue
        parents = [d for d in decls if d['bodyStartIndex'] <= call['index'] < d['endIndex']]
        parent = min(parents, key=lambda d: d['endIndex']-d['startIndex']) if parents else None
        issues.append(dict(check='request-blend-argument', line=call['line'],
                           function=parent['name'] if parent else '<top-level>',
                           message='GetAttackRequest omits blend_type, but its current body forwards that nil into a half-blend emitter. Classify the request here and dispatch from ExecAttack with its real blend argument.'))
    return issues


def analyze(source):
    tokens, decls, ends = parse(source)
    errors = request_blend_issues(source, tokens, decls, ends)
    def error(check, token, message):
        parents = [d for d in decls if d['start'] <= token.start < d['end']]
        owner = min(parents, key=lambda d: d['end'] - d['start'])['name'] if parents else '<top-level>'
        errors.append({'check': check, 'line': token.line, 'function': owner, 'message': message})
    selected = calls(tokens, decls, ends, set(HOT[:2]))
    inventories = {name: [] for name in HOT[:2]}
    for call in selected:
        name, args = call['name'], call['args']
        entry = {'line': call['line'], 'argumentCount': len(args),
                 'arguments': [source[a[0].start:a[-1].end] if a else '' for a in args]}
        inventories[name].append(entry)
        token = tokens[call['index']]
        if name == 'GetEquipType' and not (1 <= len(args) <= LIMIT + 1):
            error('fixed-arity', token, 'GetEquipType needs hand and at most 32 categories')
        if name == 'IsNodeActive' and len(args) != 1:
            error('fixed-arity', token, 'IsNodeActive needs exactly one argument')
        for argument in args:
            if any(t.value == '...' for t in argument):
                error('dynamic-argument', token, 'Vararg expansion in checked call')
            if any(t.value == 'unpack' and k + 1 < len(argument) and argument[k + 1].value == '('
                   for k, t in enumerate(argument)):
                error('dynamic-argument', token, 'unpack in checked call')
        if args and is_expanding_call(args[-1]):
            error('dynamic-argument', token, 'Final function-call argument can expand multiple values')
    for name in HOT:
        matches = [d for d in decls if d['name'] == name]
        if len(matches) != 1:
            errors.append({'check': 'hot-function', 'line': None, 'function': name, 'message': f'Expected one {name} definition'})
            continue
        d = matches[0]
        exempt = alias_initialization(tokens, d) if name == 'IsNodeActive' else set()
        for i in range(d['bodyStartIndex'], d['endIndex']):
            if tokens[i].value == '{' and i not in exempt:
                error('hot-function-table', tokens[i], f'{name} contains a per-call table constructor')
    # Conservative named direct-call graph. Dynamic callbacks are not resolved.
    named = {d['name']: d for d in decls if d['declarationKind'] == 'named'}
    graph = {name: set() for name in named}
    for call in calls(tokens, decls, ends):
        parents = [d for d in decls if d['bodyStartIndex'] <= call['index'] < d['endIndex']]
        if parents:
            parent = min(parents, key=lambda d: d['endIndex'] - d['startIndex'])
            if parent['name'] in graph and call['name'] in named:
                graph[parent['name']].add(call['name'])
    reachable, queue = set(), deque(['Update'] if 'Update' in named else [])
    while queue:
        name = queue.popleft()
        if name in reachable:
            continue
        reachable.add(name)
        queue.extend(graph[name] - reachable)
    reports = []
    for name in sorted(reachable):
        d = named[name]
        for i in range(d['bodyStartIndex'], d['endIndex']):
            if tokens[i].value != '{':
                continue
            close = hks.matching_index(tokens, i, '{', '}')
            if constant_constructor(tokens, i, close) and not guarded_constructor(tokens, ends, d, i):
                reports.append({'function': name, 'line': tokens[i].line,
                                'constructor': source[tokens[i].start:tokens[close].end],
                                'execution': 'Allocates whenever this source expression executes; branch frequency unknown'})
    summaries = {}
    for name, entries in inventories.items():
        counts = Counter(e['argumentCount'] - (name == 'GetEquipType') for e in entries)
        summaries[name] = {'callsExcludingDefinition': len(entries),
                           'callsIncludingDefinition': len(entries) + sum(d['name'] == name for d in decls),
                           'categoryOrNodeArgumentDistribution': dict(sorted(counts.items()))}
    return {'schema': 'EldenNR.PortKit.HksAllocation.v1',
            'status': 'FAIL' if errors else 'PASS', 'errors': errors,
            'callSummary': summaries, 'calls': inventories,
            'updateReachableFunctionCount': len(reachable),
            'constantTablesReportOnly': reports,
            'reportBoundary': 'Conservative named direct calls from Update; dynamic dispatch unresolved. Conditional constructors are possible allocations, not measured per-frame counts.',
            'gameplayVerified': False}


def run(source_path, output_path, base=None, behbnd=None, nameid=None, native=None, skip=()):
    source_path, output_path = Path(source_path), Path(output_path)
    if source_path.resolve() == output_path.resolve():
        raise ValueError('Report cannot overwrite source')
    raw = source_path.read_bytes()
    report = analyze(raw.decode('utf-8-sig'))
    report['items'] = additional_gates(source_path, base, behbnd, nameid, native, skip, output_path.parent / (output_path.stem + '-cache'))
    report['errors'].extend(x for x in report['items'] if x['level'] == 'FAIL')
    report['status'] = 'FAIL' if report['errors'] else 'PASS'
    report.update(source=str(source_path.resolve()), sourceSha256=hashlib.sha256(raw).hexdigest())
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps({k: report[k] for k in ('status', 'callSummary', 'updateReachableFunctionCount')}))
    return 1 if report['errors'] else 0


LUA_BUILTINS = set('assert collectgarbage dofile error gcinfo getfenv getmetatable ipairs load loadfile loadstring next pairs pcall print rawequal rawget rawset require select setfenv setmetatable tonumber tostring type unpack xpcall newproxy module'.split())
NATIVE_HKS = Path(__file__).resolve().parent / 'data/vanilla-c0000.hks'

def undefined_calls(source, native):
    tokens, decls, ends = parse(source)
    nt, nd, ne = parse(native)
    native_calls = {c['name'] for c in calls(nt, nd, ne)
                    if not c['index'] or nt[c['index']-1].value not in ('.',':')}
    declarations = {d['name'] for d in decls if d['declarationKind']=='named'}
    local_ranges=[]
    for d in decls:
        local_ranges.extend((name,d['bodyStartIndex'],d['endIndex']) for name in d['parameters'])
    # A parameter/local in another function never declares a global API. A
    # bare assignment declares a global only when that name is not local in
    # the enclosing lexical scope. Table keys and member assignments do not.
    blocks={};stack=[]
    for i,t in enumerate(tokens):
        if t.value in ('for','while'):stack.append((t.value+'_header',i))
        elif t.value=='do':
            kind,start=stack.pop() if stack and stack[-1][0].endswith('_header') else ('do',i)
            stack.append((kind.replace('_header',''),start))
        elif t.value in ('function','if','repeat'):stack.append((t.value,i))
        elif t.value in ('end','until'):
            _,start=stack.pop();blocks[start]=i
    for i,t in enumerate(tokens):
        if t.value!='local':continue
        j=i+1
        if j<len(tokens) and tokens[j].value=='function':j+=1
        enclosing=[(a,b) for a,b in blocks.items() if a<i<b]
        end=min(enclosing,key=lambda pair:pair[1]-pair[0])[1] if enclosing else len(tokens)
        while j<len(tokens) and tokens[j].kind=='ident':
            local_ranges.append((tokens[j].value,i,end));j+=1
            if j>=len(tokens) or tokens[j].value!=',':break
            j+=1
    for i,t in enumerate(tokens[:-1]):
        if t.kind!='ident' or tokens[i+1].value!='=':continue
        if i and tokens[i-1].value in ('.',':','[','{',','):continue
        if not any(name==t.value and a<=i<b for name,a,b in local_ranges):declarations.add(t.value)
    items=[]
    for call in calls(tokens,decls,ends):
        i=call['index']; name=call['name']
        if i and tokens[i-1].value in ('.',':'): continue
        if name in declarations | native_calls | LUA_BUILTINS or any(n==name and a<=i<b for n,a,b in local_ranges): continue
        parent=[d for d in decls if d['bodyStartIndex'] <= i < d['endIndex']]
        items.append(dict(level='FAIL',check='hks-undefined-call',line=call['line'],identifier=name,
                          function=min(parent,key=lambda d:d['endIndex']-d['startIndex'])['name'] if parent else '<global>',
                          message='调用的全局标识符未声明，且不在原生调用集合或内建集合'))
    return items

@lru_cache(maxsize=8)
def event_calls(source):
    import ast
    tokens, decls, ends = parse(source)
    # Decompiled native HKS repeatedly reuses f0_local0. Keep declarations by
    # identity, then attach the following public alias to that exact closure.
    named={d['startIndex']:dict(d) for d in decls}
    lookup={}
    for key,d in named.items():
        lookup[d['name']]=key
        j=d['endIndex']+1
        if j+2<len(tokens) and tokens[j].kind=='ident' and tokens[j+1].value=='=' and tokens[j+2].value==d['name']:
            d['name']=tokens[j].value
            lookup[d['name']]=key
    cc=calls(tokens,decls,ends)
    byfunc={key:[] for key in named}
    for c in cc:
        parents=[d for d in decls if d['bodyStartIndex'] <= c['index'] < d['endIndex']]
        if parents:
            d=min(parents,key=lambda d:d['endIndex']-d['startIndex'])
            byfunc[d['startIndex']].append(c)
    result=[]
    def value(arg, bindings):
        if len(arg)!=1: return None
        if arg[0].kind=='string':
            try:return ast.literal_eval(arg[0].value)
            except (SyntaxError,ValueError):return None
        return bindings.get(arg[0].value)
    category_aliases={'sp_kind','rightSpecialKind','leftSpecialKind','category'}
    # Follow local names assigned from the actual equipment-category API (or
    # an already resolved alias), including wrappers used by current ports.
    for _ in range(4):
        for i,t in enumerate(tokens[:-2]):
            if t.kind!='ident' or tokens[i+1].value!='=':continue
            end=next((j for j in range(i+2,min(len(tokens),i+45)) if tokens[j].line>t.line or tokens[j].value in ('then','end',';')),min(len(tokens),i+45))
            rhs=tokens[i+2:end]
            # `x = function(a, b)`: the parameter names are not the assigned
            # value (an env shim `env = function(key, id, ...)` once made env,
            # and so every env(...) branch, a category alias).
            if rhs and rhs[0].value=='function':continue
            if any('GetEquipWeaponSpecialCategoryNumber'==v.value or v.value in category_aliases for v in rhs):category_aliases.add(t.value)
    private_ranges=[]; art_ranges=[]; speffect_ranges=[]
    blocks={};stack=[]
    for i,t in enumerate(tokens):
        if t.value in ('for','while'):stack.append((t.value+'_header',i))
        elif t.value=='do':
            if stack and stack[-1][0].endswith('_header'):
                kind,start=stack.pop();stack.append((kind[:-7],start))
            else:stack.append(('do',i))
        elif t.value in ('function','if','repeat'):stack.append((t.value,i))
        elif t.value in ('end','until'):
            kind,start=stack.pop();blocks[start]=i
    for start,end in blocks.items():
        if tokens[start].value!='if':continue
        clauses=[start];j=start+1
        while j<end:
            if j in blocks:j=blocks[j]+1;continue
            if tokens[j].value in ('elseif','else'):clauses.append(j)
            j+=1
        for k,branch in enumerate(clauses):
            stop=clauses[k+1] if k+1<len(clauses) else end
            then=next((j for j in range(branch+1,stop) if tokens[j].value=='then'),branch)
            condition=tokens[branch:then]
            if any(t.kind=='number' and t.value.isdigit() and int(t.value)>=200 for t in condition) and any('Equip' in t.value or 'Category' in t.value or 'SpAtk' in t.value or t.value in category_aliases for t in condition):
                private_ranges.append((then,stop))
            # Only an exact positive art guard proves this whole clause is
            # unavailable. OR conditions, else clauses and selector rewrites
            # require the normal strict event check.
            values=[t.value for t in condition]
            if (len(values)==4 and values[0] in ('if','elseif') and
                    values[1:3]==['c_SwordArtsID','=='] and values[3].isdigit() and
                    not any(tokens[j].value=='c_SwordArtsID' and tokens[j+1].value=='='
                            for j in range(then+1,stop-1))):
                signature=[(t.kind,t.value) for t in tokens[branch+1:stop]]
                fingerprint=hashlib.sha256(json.dumps(signature).encode()).hexdigest()
                art_ranges.append((then,stop,int(values[3]),fingerprint))
            # Likewise an exact positive engine SpEffect guard: the clause can
            # only run while SpEffect N is active, which needs a SpEffectParam
            # row N (availability is decided against the effective regulation).
            if (len(values)==9 and values[0] in ('if','elseif') and
                    values[1:5]==['env','(','GetSpEffectID',','] and values[5].isdigit() and
                    values[6:9]==[')','==','TRUE']):
                signature=[(t.kind,t.value) for t in tokens[branch+1:stop]]
                fingerprint=hashlib.sha256(json.dumps(signature).encode()).hexdigest()
                speffect_ranges.append((then,stop,int(values[5]),fingerprint))
    context_cache={c['index']:any(a<c['index']<b for a,b in private_ranges) for c in cc}
    def private(c,d):return context_cache[c['index']]
    def visit(key,bindings,context,path,origin=None):
        if key in path or len(path)>6 or key not in named:return
        d=named[key];name=d['name']
        for c in byfunc[key]:
            args=[value(a,bindings) for a in c['args']]
            ctx=context or private(c,d)
            if c['name'].startswith('ExecEvent'):
                # A helper's own literal event is collected at its declaration;
                # forwarding traces resolve only the actual parameter binding.
                if origin and c['args'] and len(c['args'][0])==1 and c['args'][0][0].kind=='string':continue
                if args and isinstance(args[0],str):
                    item=dict(event=args[0],function=origin or name,emitterFunction=name,line=c['line'],privateCategoryBranch=ctx)
                    # A nested/deferred function does not inherit its caller's
                    # guard; forwarded parameters retain the strict fallback.
                    guarded=[r for r in art_ranges if d['bodyStartIndex']<=r[0]<c['index']<r[1]<=d['endIndex']]
                    if guarded and origin is None:
                        _,_,art,sha=min(guarded,key=lambda r:r[1]-r[0])
                        item.update(swordArtType=art,swordArtBranchSha256=sha)
                    effects=[r for r in speffect_ranges if d['bodyStartIndex']<=r[0]<c['index']<r[1]<=d['endIndex']]
                    if effects and origin is None:
                        _,_,effect,sha=min(effects,key=lambda r:r[1]-r[0])
                        item.update(spEffectGuard=effect,spEffectBranchSha256=sha)
                    result.append(item)
            elif c['name'] in lookup:
                target=lookup[c['name']]
                params=named[target]['parameters']
                passed=dict(zip(params,args))
                if any(isinstance(x,str) for x in passed.values()): visit(target,passed,ctx,path+[key],origin or name)
    for key in named:visit(key,{},False,[])
    unique={tuple(sorted(x.items())):x for x in result}
    return list(unique.values())

def behavior_events(source, native, base, events):
    current=event_calls(source); inherited={x['event'] for x in event_calls(native)}
    baseline={x['event'] for x in event_calls(base)} if base else inherited
    out=[]
    # These engine callbacks dispatch through EvasionCommonFunction rather than
    # spelling an equipment branch locally. The private paired-curved selector
    # is updated by GetConstVariable and remains active through the callback.
    paired_dispatch = all(re.search(r'\b'+str(c)+r'\b', source) for c in (725,726,738)) and 'NRCurvedRouteUpdate' in source
    paired_transitions = {'Jump_Land_To_Dash_onUpdate','Jump_Land_To_Sprint_onUpdate',
                          'Rolling_To_Dash_onUpdate','Rolling_To_Sprint_onUpdate'}
    for x in current:
        if x['event'] in events:continue
        if paired_dispatch and x['function'] in paired_transitions and x['event']=='W_AttackBothLightDash':
            x=dict(x,privateCategoryBranch=True,privateDispatchEvidence='NRCurvedRouteUpdate -> EvasionCommonFunction -> ExecAttack; 725/726/738')
        level='WARN' if x['event'] in inherited and x['event'] in baseline and not x['privateCategoryBranch'] else 'FAIL'
        out.append(dict(x,level=level,check='hks-behavior-event',nativeInherited=x['event'] in inherited,message='HKS 事件未在 Behavior 事件表注册'))
    return out

def additional_gates(source_path, base, behbnd, nameid, native, skip, work):
    from port_gates import graph_inventory,check_nameids,nameid_pairs,digest
    source=Path(source_path).read_text(encoding='utf-8-sig'); native_path=Path(native or NATIVE_HKS)
    vanilla=native_path.read_text(encoding='utf-8-sig'); items=[]
    if 'hks-undefined-call' not in skip:items.extend(undefined_calls(source,vanilla))
    inv=graph_inventory(behbnd,work,tables=True) if behbnd else None
    if inv and 'hks-behavior-event' not in skip:
        baseline=Path(base).read_text(encoding='utf-8-sig') if base else None
        items.extend(behavior_events(source,vanilla,baseline,set(inv['eventNames'])))
    if 'nameid-collision' not in skip:
        path=Path(nameid) if nameid else Path(source_path).parent.parent/'variablenameid.txt'
        bp=Path(base).parent.parent/'variablenameid.txt' if base else None
        if path.exists():items.extend(check_nameids(nameid_pairs(path.read_bytes()),nameid_pairs(bp.read_bytes()) if bp and bp.exists() else [],inv['variableNames'] if inv else []))
    items.append(dict(level='INFO',check='native-hks-authority',path=str(native_path),sha256=digest(native_path),message='原生 HKS 调用与事件集合来源'))
    return items
