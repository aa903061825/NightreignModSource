"""Append declared source-bound HKS lexical closures after an exact final function.

Each statement remains an independent named semantic unit; local scope and capture
order are retained. No existing tail or shared function is replaced by this adapter.
"""
import math
import re
import hashlib
from pathlib import Path


def forwards_all_calls(parser,source,name,capture):
    """Unconditional call of the captured function with every argument, beside zero-argument helper calls only."""
    values=[x.value for x in parser.lex_hks(source)]
    if values[:5]!=['function',name,'(','...',')'] or values[-1]!='end':return False
    body=' '.join(values[5:-1])+' ';call=re.escape(capture)+r' \( \.\.\. \) ';helpers=r'(?:\w+ \( \) )*'
    return any(re.fullmatch(form,body) for form in (helpers+'return '+call,helpers+call+helpers,helpers+r'local (\w+) = '+call+helpers+r'return \1 '))


def wraps_pinned(parser,text,tokens,declared,assigned,name,source,norm):
    """A peer landed after this component's base: its later wrappers keep the pinned body running on every call.
    Each must capture the previous global and forward to it; a branch, dropped arguments or a reassignment conflicts."""
    rows=[x for x in declared if x['name']==name]
    pinned=[i for i,x in enumerate(rows) if norm(text[x['start']:x['end']])==norm(source)]
    if not pinned or pinned[-1]==len(rows)-1:return False
    depths=parser.source_block_depths(tokens)
    for previous,wrapper in zip(rows[pinned[-1]:],rows[pinned[-1]+1:]):
        if any(a['target']==name and a['scope']=='top-level' and previous['end']<=a['sourceStart']<wrapper['start'] for a in assigned):return False
        source_text=text[wrapper['start']:wrapper['end']];proven=False
        for i in range(previous['endIndex']+1,wrapper['startIndex']):
            # `local Capture = name`, or the private-global form `Capture = name` at statement start
            k=i+1 if tokens[i].value=='local' else i
            if depths[i]!=0 or tokens[k].kind!='ident' or [x.value for x in tokens[k+1:k+3]]!=['=',name] or tokens[k+3].value in ('.',':','(','[',','):continue
            if k==i and (i==0 or tokens[i-1].value in ('.',':','local',',')):continue
            capture=tokens[k].value
            reassigned=any(tokens[j].value==capture and tokens[j+1].value=='=' for j in range(len(tokens)-1) if j!=k)
            if not reassigned and forwards_all_calls(parser,source_text,name,capture):proven=True;break
        if not proven:return False
    return True


def apply_source_tail(parser, tasks, text, newline):
    norm=lambda s:[(t.kind,t.value) for t in parser.lex_hks(s)]
    def declarations(s):
        t=parser.lex_hks(s);d,_=parser.parse_function_declarations(t,parser.validate_source_blocks(t))
        return t,[x for x in d if x['parentFunctionId'] is None]
    applied=reused=0;conflicts=[]
    for task in tasks:
        if task['kind']!='HKS_SOURCE_TAIL':continue
        spec=task['spec'];units=spec['units'];prefix=spec['privatePrefix']
        numeric=spec.get('numericContract')
        if numeric is not None:
            from semantic_compose import component_path
            from text_audio_batch import load_module
            audit=load_module('eldennr_hks_tail_numeric_audit',Path(parser.__file__).with_name('AuditNumericIds.py'))
            if set(numeric)!={'payload','sha256'} or not re.fullmatch(r'[0-9a-f]{64}',numeric['sha256']):
                raise ValueError('HKS_NUMERIC_REFERENCE_IDENTITY_REQUIRED')
            reference=component_path(Path(task['componentRoot']),numeric['payload']).read_bytes()
            if hashlib.sha256(reference).hexdigest()!=numeric['sha256']:
                raise ValueError('HKS_NUMERIC_REFERENCE_CHANGED')
            result=audit.audit_source('\n\n'.join(u['source'] for u in units).encode('utf8'),reference,{'includeTopLevel':True},parser)
            if result['status']!='PASS':
                first=result['failures'][0]
                raise ValueError('HKS_NUMERIC_ID_NOT_EXACT: '+str(first))
        # One prefix, or a list when the private names already carry two (NRFC_ globals, NRFrameCache functions).
        prefix=tuple(prefix) if isinstance(prefix,list) else (prefix,)
        if not prefix or any(not isinstance(p,str) or not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]{3,}',p) for p in prefix):raise ValueError('Private HKS prefix required')
        seen=set();sources=[];locals=set();functions=set();globals_=set()
        for u in units:
            key=(u['kind'],u['name'])
            if key in seen:raise ValueError('Duplicate HKS tail semantic unit')
            seen.add(key);s=u['source'];t,d=declarations(s);v=[x.value for x in t];kind=u['kind'];name=u['name']
            if kind in ('function','local-function'):
                offset=1 if kind=='local-function' else 0
                if len(d)!=1 or d[0]['name']!=name or d[0]['startIndex']!=offset or d[0]['endIndex']!=len(t)-1 or (offset and v[0]!='local'):raise ValueError('Invalid complete tail function')
                if not name.startswith(prefix) and name not in spec['requiredFunctions']:raise ValueError('Undeclared shared function capture')
                functions.add(name)
            elif kind=='local':
                if v[:3]!=['local',name,'='] or not name.startswith(prefix) or len(v)<4:raise ValueError('Invalid private local declaration')
                if v[3]=='{':
                    if parser.matching_index(t,3,'{','}')!=len(t)-1 or any(x.kind=='ident' and x.value not in ('nil','true','false','TRUE','FALSE') for x in t[3:]):raise ValueError('Local table must be literal')
                elif len(v)!=4 or (v[3]!='nil' and v[3] not in spec['requiredFunctions']):raise ValueError('Local value must be nil or declared captured function')
                locals.add(name)
            elif kind=='global':
                # Private top-level global with a literal initial value. Functions earlier in the file may read it,
                # so a tail local cannot stand in; in c0000.hks an unset global reads as the truthy `dummy`.
                # Also a captured function or a literal table, same rules as a local (Lua 5.1 allows
                # 200 main-chunk locals; the weapon-port tails had filled that up, combo HKS never loaded).
                number=''.join(v[2:])
                literal=v[2:] in (['false'],['true'],['nil'],['{','}']) or (
                    re.fullmatch(r'-?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?',number) is not None and math.isfinite(float(number)))
                if v[:2]==[name,'='] and len(v)==3 and v[2] in spec['requiredFunctions']:literal=True
                elif v[:3]==[name,'=','{'] and not literal:
                    literal=parser.matching_index(t,2,'{','}')==len(t)-1 and not any(x.kind=='ident' and x.value not in ('nil','true','false','TRUE','FALSE') for x in t[2:])
                if v[:2]!=[name,'='] or not name.startswith(prefix) or not literal:raise ValueError('Invalid private global declaration')
                globals_.add(name)
            elif kind=='call':
                if len(v)!=4 or v[1]!='(' or v[3]!=')' or t[2].kind!='string' or v[0] not in functions or name!=v[0]+':'+v[2]:raise ValueError('Tail call requires prior private function and one literal argument')
                target=v[2][1:-1]+'_onUpdate'
                if target not in spec['requiredFunctions']:raise ValueError('Wrapper callback dependency missing')
            elif kind=='table-entry':
                if len(v)!=12 or v[1]!='[' or v[3:6]!=[']','=','{'] or v[-1]!='}' or not v[2].isdecimal() or name!=v[0]+'['+v[2]+']' or any(x not in ('TRUE','FALSE',',') for x in v[6:-1]):raise ValueError('Invalid boolean sparse entry')
            else:raise ValueError('Unsupported tail unit kind')
            sources.append(s)
        closure=(newline+newline).join(sources);declarations(closure)
        t,d=declarations(text);anchor=spec['anchorFunction'];matches=[x for x in d if x['name']==anchor['name']]
        if 'occurrence' in anchor:
            occurrence=anchor['occurrence']
            if not isinstance(occurrence,int) or isinstance(occurrence,bool) or occurrence<0:
                raise ValueError('HKS tail anchor occurrence requires a nonnegative integer')
            matches=matches[occurrence:occurrence+1]
        def conflict(reason):conflicts.append(dict(componentId=task['componentId'],unit=anchor['name'],reason=reason))
        if len(matches)!=1 or norm(text[matches[0]['start']:matches[0]['end']])!=norm(anchor['source']):conflict('SOURCE_TAIL_ANCHOR_CHANGED');continue
        at=matches[0]['end'];current=norm(text[at:]);wanted=norm(closure)
        if current==wanted:reused+=len(units);continue
        # Opt-in: later append-only blocks may follow the anchor; the closure then goes to the end of
        # file. Capture, private-name and table checks below still bind every shared dependency.
        if current and spec.get('appendAfterExistingTail') is True and current[-len(wanted):]==wanted:reused+=len(units);continue
        if current and spec.get('appendAfterExistingTail') is not True:conflict('SOURCE_TAIL_EXPECTED_EMPTY');continue
        bad=False
        binding=spec.get('requiredFunctionBinding')
        if binding not in (None,'LAST_TOP_LEVEL'):raise ValueError('Unsupported HKS requiredFunctionBinding')
        if binding:
            assigned=parser.source_assignments(t,parser.parse_function_declarations(t,parser.validate_source_blocks(t))[0])
        for name,source in spec['requiredFunctions'].items():
            matches=[x for x in d if x['name']==name]
            if binding and matches:
                # Opt-in: a tail capture reads the global in effect at end of file, i.e. the last top-level
                # declaration; earlier tails may already wrap it (N01 wraps ExecEvent*). A later top-level
                # reassignment of the name is not proven and conflicts.
                last=matches[-1]
                later=any(a['target']==name and a['scope']=='top-level' and a['sourceStart']>=last['end'] for a in assigned)
                matches=[] if later else [last]
            if len(matches)!=1 or norm(text[matches[0]['start']:matches[0]['end']])!=norm(source):
                if binding and matches and wraps_pinned(parser,text,t,d,assigned,name,source,norm):continue
                conflict('SOURCE_TAIL_CAPTURE_CHANGED:'+name);bad=True
        existing={x.value for x in t if x.kind=='ident'}
        if (locals|functions|globals_)&existing-{*spec['requiredFunctions']}:
            # References to the newly declared helper are allowed (also writes inside functions for a private
            # global); prior top-level definitions are not.
            declared={x['name'] for x in d}
            assignments=parser.source_assignments(t,parser.parse_function_declarations(t,parser.validate_source_blocks(t))[0])
            declared.update(x['target'] for x in assignments if x['scope']=='top-level')
            if (locals|functions|globals_)&declared-{*spec['requiredFunctions']}:conflict('SOURCE_TAIL_PRIVATE_DECLARATION_EXISTS');bad=True
        for u in units:
            if u['kind']=='table-entry':
                name=u['name'].split('[',1)[0];key=u['name'].split('[',1)[1][:-1]
                if any(t[i].value==name and [x.value for x in t[i+1:i+5]]==['[',key,']','='] for i in range(len(t)-4)):conflict('SOURCE_TAIL_TABLE_ENTRY_EXISTS');bad=True
        if bad:continue
        text=text+newline+newline+closure+newline;applied+=len(units)
    return text,applied,reused,conflicts
