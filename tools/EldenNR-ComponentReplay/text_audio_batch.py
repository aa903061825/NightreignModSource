"""Batch HKS recorded token/table edits and Wwise object deltas.

HKS parsing uses the existing HksSemanticAdapter lexer; Wwise container code is
the byte-identical accepted Batch2 library retained in adapters/wwise_bank.py.
"""
import collections
import importlib.util
import math
import re
from pathlib import Path
import struct
import subprocess
import sys

from semantic_compose import canonical, component_path, file_hash, identity, read_json


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


def normalized(tokens):
    return [(t.kind, t.value) for t in tokens]


def sparse_entries(parser, text):
    tokens = parser.lex_hks(text)
    entries = {}
    for index in range(len(tokens) - 5):
        if tokens[index].value != "[" or tokens[index + 2].value != "]" or tokens[index + 3].value != "=" or tokens[index + 4].value != "{":
            continue
        key = tokens[index + 1].value
        if not key.isdecimal() and tokens[index + 1].kind != 'ident':
            raise ValueError("Sparse table keys must be explicit integers or symbolic identifiers")
        end = parser.matching_index(tokens, index + 4, "{", "}")
        if key in entries:
            raise ValueError(f"Duplicate sparse table key {key}")
        entries[key] = text[tokens[index + 4].start:tokens[end].end]
    return entries


def token_matches(tokens, needle):
    values = normalized(tokens)
    first = needle[0] if needle else None
    return [i for i, v in enumerate(values) if v == first and values[i:i + len(needle)] == needle]


def hks_required_contracts(parser, tasks, text):
    """Check recorded dependencies without creating missing prerequisite rows."""
    tokens = parser.lex_hks(text)
    ends = parser.validate_source_blocks(tokens)
    declarations, _ = parser.parse_function_declarations(tokens, ends)
    conflicts = []
    for task in tasks:
        for requirement in task['spec'].get('requiredTables', []):
            table = requirement['table']
            starts = [i for i in range(len(tokens) - 2) if tokens[i].value == table and tokens[i + 1].value == '=' and tokens[i + 2].value == '{' and parser.enclosing_function(declarations, i) is None]
            if len(starts) != 1:
                conflicts.append({'componentId': task['componentId'], 'unit': table, 'reason': 'REQUIRED_HKS_TABLE_MISSING_OR_AMBIGUOUS'})
                continue
            opening = starts[0] + 2
            closing = parser.matching_index(tokens, opening, '{', '}')
            body = tokens[opening + 1:closing]
            for entry in requirement['entries']:
                key = str(entry['refType'])
                wanted = '{' + ', '.join('TRUE' if v else 'FALSE' for v in entry['value']) + '}'
                occurrences = [i for i in range(len(body) - 4) if body[i].value == '[' and body[i + 1].value == key and body[i + 2].value == ']' and body[i + 3].value == '=']
                actual = None
                if len(occurrences) == 1:
                    start = opening + 1 + occurrences[0]
                    end = parser.matching_index(tokens, start + 4, '{', '}')
                    actual = text[tokens[start + 4].start:tokens[end].end]
                if actual is None or normalized(parser.lex_hks(actual)) != normalized(parser.lex_hks(wanted)):
                    conflicts.append({'componentId': task['componentId'], 'unit': f'{table}[{key}]', 'reason': 'REQUIRED_HKS_ENTRY_CHANGED', 'expected': wanted, 'current': actual})
        for requirement in task['spec'].get('requiredFunctionTokens', []):
            function = requirement['function']
            matches = []
            for index in token_matches(tokens, normalized(parser.lex_hks(requirement['tokens']))):
                owner = parser.enclosing_function(declarations, index)
                if owner is not None and declarations[owner].get('name') == function: matches.append(index)
            if len(matches) != requirement.get('occurrences', 1):
                conflicts.append({'componentId': task['componentId'], 'unit': function, 'reason': 'REQUIRED_HKS_FUNCTION_CONTRACT_CHANGED', 'expectedOccurrences': requirement.get('occurrences', 1), 'actualOccurrences': len(matches)})
    return conflicts


def static_table_tokens(parser, source):
    """A closed literal table only; never evaluate HKS or accept expressions."""
    if source is None: return None
    if not isinstance(source,str): raise ValueError('Static table source must be text or absent null')
    tokens=parser.lex_hks(source); pos=0
    def value():
        nonlocal pos
        if pos>=len(tokens): raise ValueError('Incomplete static table literal')
        token=tokens[pos];pos+=1
        if token.value=='{':
            keys=set()
            while pos<len(tokens) and tokens[pos].value!='}':
                if pos+1>=len(tokens) or tokens[pos].kind!='ident' or tokens[pos+1].value!='=':
                    raise ValueError('Static table requires explicit named fields')
                key=tokens[pos].value
                if key in keys: raise ValueError('Duplicate static table field')
                keys.add(key);pos+=2;value()
                if pos<len(tokens) and tokens[pos].value in (',',';'):pos+=1
                elif pos>=len(tokens) or tokens[pos].value!='}':raise ValueError('Static table field separator required')
            if pos>=len(tokens):raise ValueError('Unclosed static table')
            pos+=1;return
        if token.value in ('true','false','nil','TRUE','FALSE') or token.kind=='string':return
        number=token.value
        if number=='-':
            if pos>=len(tokens):raise ValueError('Missing numeric literal')
            number+=''+tokens[pos].value;pos+=1
        if not re.fullmatch(r'-?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?',number) or not math.isfinite(float(number)):
            raise ValueError('Static tables cannot contain calls, references or expressions')
    if not tokens or tokens[0].value!='{':raise ValueError('Static table must start with a table constructor')
    value()
    if pos!=len(tokens):raise ValueError('Trailing static table tokens are not allowed')
    return normalized(tokens)


def merge_function_delta(parser, name, before, after, current):
    """Use the existing strict three-way merge, confined to one parsed function."""
    signatures = []
    for source in (before, after, current):
        if not isinstance(source, str):
            raise ValueError('FUNCTION_DELTA_REQUIRES_EXISTING_SOURCE_AND_TARGET')
        tokens = parser.lex_hks(source)
        declarations, _ = parser.parse_function_declarations(tokens, parser.validate_source_blocks(tokens))
        top = [d for d in declarations if d['parentFunctionId'] is None]
        if len(top) != 1 or top[0]['name'] != name or top[0]['startIndex'] != 0 or top[0]['endIndex'] != len(tokens) - 1:
            raise ValueError('FUNCTION_DELTA_REQUIRES_SINGLE_COMPLETE_DECLARATION')
        signatures.append(normalized(tokens[:top[0]['bodyStartIndex']]))
    if signatures[0] != signatures[1] or signatures[0] != signatures[2]:
        raise ValueError('FUNCTION_DELTA_SIGNATURE_CHANGED')
    adapter = load_module('eldennr_shared_hks_three_way', Path(__file__).parent / 'adapters/Invoke-HksThreeWayAdapter.py')
    lines = lambda s: (s.replace('\r\n', '\n').replace('\r', '\n').rstrip() + '\n').splitlines(keepends=True)
    merged, evidence = adapter.merge_lines(lines(before), lines(after), lines(current))
    result = ''.join(merged).rstrip()
    tokens = parser.lex_hks(result)
    declarations, _ = parser.parse_function_declarations(tokens, parser.validate_source_blocks(tokens))
    top = [d for d in declarations if d['parentFunctionId'] is None]
    if len(top) != 1 or top[0]['name'] != name or top[0]['startIndex'] != 0 or top[0]['endIndex'] != len(tokens) - 1:
        raise ValueError('FUNCTION_DELTA_RESULT_CHANGED_DECLARATION_BOUNDARY')
    return result, evidence


HKS_REGISTER_LIMIT = 200  # the game's Havok Script: nightreign.exe 1.3.3.0 rva 0x165ea0a cmp ebx,0xC8 (Lua 5.1 itself allows 250)


def lua51_registers(text):
    """(registers, first line) of the main chunk (line 0) and of every function. A big list literal at
    top level took the main chunk to 225; loadstring accepts that, the game does not load the script (T-pose)."""
    import struct
    import warnings
    with warnings.catch_warnings():
        warnings.simplefilter('ignore', RuntimeWarning)
        import lupa.lua51 as lua51
    lua = lua51.LuaRuntime(encoding=None).globals()
    dump = lua[b'string'][b'dump'](lua[b'loadstring'](text.encode('utf-8'), b'=hks'))
    width, form, found = dump[8], '<Q' if dump[8] == 8 else '<I', []

    def number(at):
        return struct.unpack_from('<i', dump, at)[0]

    def after_string(at):
        return at + width + struct.unpack_from(form, dump, at)[0]

    def function(at):
        at = after_string(at)
        found.append((dump[at + 11], number(at)))
        at += 12
        at += 4 + 4 * number(at)
        count, at = number(at), at + 4
        for _ in range(count):
            kind, at = dump[at], at + 1
            at = after_string(at) if kind == 4 else at + {0: 0, 1: 1, 3: 8}[kind]
        count, at = number(at), at + 4
        for _ in range(count):
            at = function(at)
        at += 4 + 4 * number(at)
        count, at = number(at), at + 4
        for _ in range(count):
            at = after_string(at) + 8
        count, at = number(at), at + 4
        for _ in range(count):
            at = after_string(at)
        return at

    if function(12) != len(dump):
        raise ValueError('HKS_LUA51_DUMP_UNREAD')
    return found


def lua51_compile_check(text, name):
    """The game compiles the HKS source under Lua 5.1 limits. combo reached 205 main-chunk locals
    ("main function has more than 200 local variables"); the whole script never loaded and the character T-posed
    without moving. Compile only, never run."""
    import warnings
    with warnings.catch_warnings():
        warnings.simplefilter('ignore', RuntimeWarning)  # free-threaded 3.14 re-enables the GIL for lupa
        import lupa.lua51 as lua51
    runtime = lua51.LuaRuntime(register_eval=False, register_builtins=False)
    error = runtime.eval('function(s, n) local f, e = loadstring(s, n); return e end')(text, '=' + Path(str(name)).name)
    if error:
        raise ValueError('HKS_LUA51_COMPILE_FAILED: ' + str(error))
    over = [(count, line) for count, line in lua51_registers(text) if count >= HKS_REGISTER_LIMIT]
    if over:
        raise ValueError(f'HKS_TOO_MANY_REGISTERS: (registers, line; 0 = main chunk) {over[:8]}, the game takes at most {HKS_REGISTER_LIMIT - 1}; put big tables in a function')


def hks_batch(project, group, target, output, inspect_only):
    parser = load_module("eldennr_hks_batch_parser", Path(project) / "tools/HksSemanticAdapter/HksSemanticAdapter.py")
    text = Path(target).read_bytes().decode("utf-8-sig")
    newline = "\r\n" if "\r\n" in text else "\n"
    applied = reused = 0
    function_merges = []
    conflicts = hks_required_contracts(parser, group['tasks'], text)
    if conflicts:
        return {'status': 'CONFLICT', 'conflicts': conflicts, 'applied': 0, 'reused': 0, 'writes': 0}
    insertion_anchors = {}
    for task in group['tasks']:
        if task['kind']!='HKS_GLOBALS': continue
        for op in task['spec']['globals']:
            name,before,after=op['name'],op.get('before'),op.get('after')
            if not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*',name): raise ValueError('HKS_GLOBALS requires a simple global name')
            table=op.get('valueType') in ('static-table','closed-literal-table')
            symbol=op.get('valueType')=='boolean-symbol'
            if table:
                parse_table=static_table_tokens
                if op.get('valueType')=='closed-literal-table':
                    from hks_literal_tables import closed_literal_table_tokens
                    parse_table=closed_literal_table_tokens
                before_key=parse_table(parser,before);after_key=parse_table(parser,after)
            elif symbol:
                if any(v not in (None,'TRUE','FALSE') for v in (before,after)): raise ValueError('HKS_GLOBALS boolean-symbol requires exact TRUE/FALSE tokens')
            elif any(v is not None and (type(v) not in (int,float) or not math.isfinite(v)) for v in (before,after)): raise ValueError('HKS_GLOBALS requires finite numeric scalar values or absent null')
            tokens=parser.lex_hks(text);declarations,_=parser.parse_function_declarations(tokens,parser.validate_source_blocks(tokens))
            found=[a for a in parser.source_assignments(tokens,declarations) if a['target']==name and a['scope']=='top-level' and a['blockDepth']==0]
            if len(found)>1:
                conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'AMBIGUOUS_GLOBAL_SCALAR'});continue
            current=None;start=end=None
            if found:
                a=found[0];i=a['tokenIndex'];rhs=''.join(t.value for t in tokens[a['rhsStartIndex']:a['rhsEndIndex']])
                if a['lhsTargetCount']!=1 or (i>1 and tokens[i-2].value in ('local','.',':',',')) or (symbol and rhs not in ('TRUE','FALSE')) or (not table and not symbol and not re.fullmatch(r'-?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?',rhs)):
                    conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'GLOBAL_ASSIGNMENT_IS_NOT_A_SINGLE_LITERAL'});continue
                if table:
                    try:current=parse_table(parser,text[tokens[a['rhsStartIndex']].start:tokens[a['rhsEndIndex']-1].end])
                    except ValueError:
                        conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'GLOBAL_ASSIGNMENT_IS_NOT_A_STATIC_TABLE'});continue
                elif symbol:current=rhs
                else:current=float(rhs) if any(c in rhs for c in '.eE') else int(rhs)
                start,end=tokens[i-1].start,a['sourceEnd']
            if current==(after_key if table else after): reused+=1;continue
            if current!=(before_key if table else before):
                conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'GLOBAL_SCALAR_PREIMAGE_CHANGED','before':before,'current':current,'after':after});continue
            replacement='' if after is None else name+' = '+str(after)
            if found: text=text[:start]+replacement+text[end:]
            else:
                anchor=task['spec'].get('insertionAnchor','global = {}');depths=parser.source_block_depths(tokens)
                hits=[i for i in token_matches(tokens,normalized(parser.lex_hks(anchor))) if depths[i]==0]
                if len(hits)!=1:
                    conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'GLOBAL_INSERTION_ANCHOR_AMBIGUOUS'});continue
                at=tokens[hits[0]].start;text=text[:at]+replacement+newline+text[at:]
            applied+=1
    for task in group['tasks']:
        if task['kind']!='HKS_FUNCTIONS': continue
        exact_bytes = task['spec'].get('preserveExactFunctionBytes', False)
        if not isinstance(exact_bytes, bool):
            raise ValueError('preserveExactFunctionBytes must be a boolean')
        insertion_separator = '\n\n' if exact_bytes else newline + newline
        # In-place replacements of distinct existing functions are written together, end of file first, so earlier
        # offsets stay valid and the file is parsed once instead of once per function (a 230-function recipe took
        # minutes). A repeated name or an insertion writes the pending ones first; the resulting text is the same.
        parsed=None;pending=[];pending_names=set()
        def write_pending(text):
            for start,end,replacement in sorted(pending,reverse=True): text=text[:start]+replacement+text[end:]
            pending.clear();pending_names.clear();return text
        for change in task['spec']['functions']:
            name=change['name'];before=change.get('before');after=change.get('after')
            if name in pending_names: text=write_pending(text)
            if parsed is None or parsed[0] is not text:
                tokens=parser.lex_hks(text);ends=parser.validate_source_blocks(tokens);declarations,_=parser.parse_function_declarations(tokens,ends)
                parsed=(text,tokens,declarations)
            _,tokens,declarations=parsed
            matches=[d for d in declarations if d['name']==name and d['parentFunctionId'] is None]
            if len(matches)>1:
                conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'DUPLICATE_GLOBAL_FUNCTION'});continue
            current=text[matches[0]['start']:matches[0]['end']] if matches else None
            def same(a,b):
                if exact_bytes: return a == b
                return a is None and b is None or a is not None and b is not None and normalized(parser.lex_hks(a))==normalized(parser.lex_hks(b))
            expected_decl=None
            for definition in (before,after):
                if definition is None: continue
                dt=parser.lex_hks(definition);de,_=parser.parse_function_declarations(dt,parser.validate_source_blocks(dt))
                top=[d for d in de if d['parentFunctionId'] is None]
                if len(top)!=1 or top[0]['name']!=name or top[0]['startIndex']!=0 or top[0]['endIndex']!=len(dt)-1:
                    raise ValueError('HKS_FUNCTIONS requires one complete named global function: '+name)
                expected_decl=top[0]
            if matches and expected_decl and matches[0]['declarationKind']!=expected_decl['declarationKind']:
                conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'FUNCTION_DECLARATION_KIND_CHANGED'});continue
            if same(current,after): reused+=1;continue
            if not any(same(current, value) for value in [before] + change.get('acceptedPreimages', [])):
                if exact_bytes:
                    conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'EXACT_FUNCTION_PREIMAGE_CHANGED'});continue
                if 'acceptedPreimages' in change:
                    conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'FUNCTION_CHAIN_PREIMAGE_CHANGED'});continue
                try:
                    after, evidence = merge_function_delta(parser, name, before, after, current)
                except (ValueError, RuntimeError) as error:
                    conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'FUNCTION_PREIMAGE_CHANGED','detail':str(error)});continue
                function_merges.append({'componentId':task['componentId'],'unit':name,'resolution':'GUARDED_FUNCTION_THREE_WAY',**evidence})
                if same(current, after): reused+=1;continue
            replacement=(after or '') if exact_bytes else (after or '').replace('\r\n','\n').replace('\n',newline).strip()
            if matches: pending.append((matches[0]['start'],matches[0]['end'],replacement));pending_names.add(name)
            else:
                if pending:
                    text=write_pending(text);tokens=parser.lex_hks(text)
                    declarations,_=parser.parse_function_declarations(tokens,parser.validate_source_blocks(tokens));parsed=(text,tokens,declarations)
                after_function=task['spec'].get('insertionAfterFunction')
                if after_function is not None:
                    if not isinstance(after_function,dict) or not after_function.get('name') or not after_function.get('source'):
                        raise ValueError('insertionAfterFunction requires a named complete source preimage')
                    anchors=[d for d in declarations if d['name']==after_function['name'] and d['parentFunctionId'] is None]
                    if len(anchors)!=1 or not same(text[anchors[0]['start']:anchors[0]['end']],after_function['source']):
                        conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'FUNCTION_AFTER_ANCHOR_MISSING_OR_CHANGED'});continue
                    at=anchors[0]['end']
                    following=after_function.get('followingSource')
                    if following:
                        expected=parser.lex_hks(following)
                        tail=parser.lex_hks(text[at:])
                        if not expected or normalized(tail[:len(expected)])!=normalized(expected):
                            conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'FUNCTION_AFTER_ANCHOR_TAIL_CHANGED'});continue
                        at+=tail[len(expected)-1].end
                    text=text[:at]+insertion_separator+replacement+text[at:]
                    applied+=1
                    continue
                anchor=task['spec'].get('insertionAnchor')
                if not anchor: raise ValueError('New global function requires an explicit insertionAnchor')
                hits=[i for i in token_matches(tokens,normalized(parser.lex_hks(anchor))) if parser.enclosing_function(declarations,i) is None]
                if len(hits)!=1:
                    conflicts.append({'componentId':task['componentId'],'unit':name,'reason':'FUNCTION_INSERTION_ANCHOR_AMBIGUOUS'});continue
                at=tokens[hits[0]].start;text=text[:at]+replacement+insertion_separator+text[at:]
            applied+=1
        text=write_pending(text)
    for task in group['tasks']:
        if task['kind']!='HKS_TRIVIA': continue
        for op in task['spec']['trivia']:
            before=op['before'].replace('\r\n','\n').replace('\n',newline);after=op['after'].replace('\r\n','\n').replace('\n',newline)
            if not before or parser.lex_hks(before) or parser.lex_hks(after): raise ValueError('HKS_TRIVIA requires a nonempty preimage and no runtime tokens on either side')
            tokens=parser.lex_hks(text);declarations,_=parser.parse_function_declarations(tokens,parser.validate_source_blocks(tokens))
            hits=[d for d in declarations if d['name']==op['anchorFunction'] and d['parentFunctionId'] is None]
            if len(hits)!=1:
                conflicts.append({'componentId':task['componentId'],'unit':op['anchorFunction'],'reason':'TRIVIA_ANCHOR_FUNCTION_AMBIGUOUS'});continue
            at=hits[0]['start'];prefix=text[:at]
            if prefix.endswith(before):
                start=at-len(before)
                if any(t.end>start and t.start<at for t in tokens): raise ValueError('Trivia edit overlaps a runtime token')
                text=text[:start]+after+text[at:];applied+=1
            elif after and prefix.endswith(after): reused+=1
            else: conflicts.append({'componentId':task['componentId'],'unit':op['anchorFunction'],'reason':'TRIVIA_PREIMAGE_CHANGED'})
    sparse = []
    hunks = []
    for task in group["tasks"]:
        if task["kind"] == "HKS_SPARSE_TABLE":
            if 'insertionAtChunkEnd' in task['spec']:continue
            for entry in task["spec"]["entries"]:
                wanted = "{" + ", ".join("TRUE" if v else "FALSE" for v in entry["value"]) + "}"
                sparse.append((task, task["spec"]["table"], str(entry["refType"]), None, wanted))
        elif task["kind"] == "HKS_HUNKS":
            for hunk in task["spec"]["hunks"]:
                owner = hunk["owner"].split("/", 1)[0]
                if "/private-refTypes" in hunk["owner"]:
                    before, after = sparse_entries(parser, hunk["before"]), sparse_entries(parser, hunk["after"])
                    for key in dict.fromkeys([*before, *after]):
                        if before.get(key) != after.get(key):
                            sparse.append((task, owner, key, before.get(key), after.get(key)))
                else:
                    hunks.append((task, owner, hunk))
    for task, table, key, before, after in sparse:
        tokens = parser.lex_hks(text)
        ends = parser.validate_source_blocks(tokens)
        declarations, _ = parser.parse_function_declarations(tokens, ends)
        starts = [i for i in range(len(tokens) - 2) if tokens[i].value == table and tokens[i + 1].value == "=" and tokens[i + 2].value == "{" and parser.enclosing_function(declarations, i) is None]
        if len(starts) != 1:
            conflicts.append({"componentId": task["componentId"], "unit": table, "reason": "AMBIGUOUS_GLOBAL_TABLE"})
            continue
        opening = starts[0] + 2
        closing = parser.matching_index(tokens, opening, "{", "}")
        body_tokens = tokens[opening + 1:closing]
        occurrences = [i for i in range(len(body_tokens) - 4) if body_tokens[i].value == "[" and body_tokens[i + 1].value == key and body_tokens[i + 2].value == "]" and body_tokens[i + 3].value == "="]
        external = [i for i in range(len(tokens)-5) if tokens[i].value == table and tokens[i+1].value == "[" and tokens[i+2].value == key and tokens[i+3].value == "]" and tokens[i+4].value == "=" and parser.enclosing_function(declarations, i) is None]
        if len(occurrences) + len(external) > 1:
            raise ValueError(f"Duplicate HKS table entry {table}[{key}]")
        old = None
        if occurrences:
            start = opening + 1 + occurrences[0]
            end = parser.matching_index(tokens, start + 4, "{", "}")
            old = text[tokens[start + 4].start:tokens[end].end]
        if external:
            start = external[0] + 1
            end = parser.matching_index(tokens, start + 4, "{", "}")
            old = text[tokens[start + 4].start:tokens[end].end]
        equal = lambda a, b: a is None and b is None or a is not None and b is not None and normalized(parser.lex_hks(a)) == normalized(parser.lex_hks(b))
        if equal(old, after):
            reused += 1
            continue
        if not equal(old, before) or after is None:
            conflicts.append({"componentId": task["componentId"], "unit": f"{table}[{key}]", "before": before, "current": old, "after": after, "reason": "SPARSE_TABLE_CONFLICT"})
            continue
        if occurrences or external:
            text = text[:tokens[start + 4].start] + after + text[tokens[end].end:]
        else:
            anchor_key = insertion_anchors.get(id(task), task['spec'].get('insertionAfterKey'))
            if anchor_key is not None:
                anchors = [i for i in range(len(body_tokens) - 4) if body_tokens[i].value == '[' and body_tokens[i + 1].value == str(anchor_key) and body_tokens[i + 2].value == ']' and body_tokens[i + 3].value == '=']
                if len(anchors) != 1:
                    conflicts.append({'componentId': task['componentId'], 'unit': f'{table}[{anchor_key}]', 'reason': 'HKS_INSERTION_ANCHOR_MISSING_OR_AMBIGUOUS'})
                    continue
                anchor_start = opening + 1 + anchors[0]
                anchor_end = parser.matching_index(tokens, anchor_start + 4, '{', '}')
                line_end = text.find('\n', tokens[anchor_end].end)
                if line_end < 0 or line_end >= tokens[closing].start:
                    conflicts.append({'componentId': task['componentId'], 'unit': table, 'reason': 'HKS_INSERTION_ANCHOR_NOT_LINE_SCOPED'})
                    continue
                insertion = f"    [{key}] = {after}," + newline
                text = text[:line_end + 1] + insertion + text[line_end + 1:]
                insertion_anchors[id(task)] = key
            else:
                has_elements = bool(body_tokens)
                prefix = "," if has_elements and body_tokens[-1].value not in (",", ";") else ""
                insertion = prefix + newline + f"    [{key}] = {after}," + newline
                text = text[:tokens[closing].start] + insertion + text[tokens[closing].start:]
        applied += 1
    parsed = None  # reused while the text is unchanged (already-present hunks), e.g. checking an accepted file
    for task, function, hunk in hunks:
        if parsed is None or parsed[0] is not text:
            tokens = parser.lex_hks(text)
            ends = parser.validate_source_blocks(tokens)
            declarations, _ = parser.parse_function_declarations(tokens, ends)
            parsed = (text, tokens, declarations)
        _, tokens, declarations = parsed
        # Restrict matching to the explicitly recorded function owner. Function
        # identity is validated again by the project parser after all edits.
        before = normalized(parser.lex_hks(hunk["before"]))
        after = normalized(parser.lex_hks(hunk["after"]))
        def in_owner(index):
            owner_index = parser.enclosing_function(declarations, index)
            return owner_index is not None and declarations[owner_index].get("name") == function
        seen_after = [i for i in token_matches(tokens, after) if in_owner(i)]
        if len(seen_after) == 1:
            reused += 1
            continue
        seen_before = [i for i in token_matches(tokens, before) if in_owner(i)]
        if len(seen_before) != 1:
            conflicts.append({"componentId": task["componentId"], "unit": hunk["owner"], "reason": "RECORDED_CALL_SITE_CHANGED"})
            continue
        start = seen_before[0]
        replacement = hunk["after"].replace("\r\n", "\n").replace("\n", newline).strip()
        text = text[:tokens[start].start] + replacement + text[tokens[start + len(before) - 1].end:]
        applied += 1
    if any(t['kind']=='HKS_FUNCTION_ALIASES' for t in group['tasks']):
        from hks_function_aliases import apply_aliases
        text,alias_applied,alias_reused,alias_conflicts=apply_aliases(parser,group['tasks'],text,newline)
        applied+=alias_applied;reused+=alias_reused;conflicts.extend(alias_conflicts)
    if any(t['kind']=='HKS_SPARSE_TABLE' and 'insertionAtChunkEnd' in t['spec'] for t in group['tasks']):
        from hks_sparse_tail import apply_sparse_tail
        text,tail_applied,tail_reused,tail_conflicts=apply_sparse_tail(parser,group['tasks'],text,newline)
        applied+=tail_applied;reused+=tail_reused;conflicts.extend(tail_conflicts)
    if any(t['kind']=='HKS_SOURCE_TAIL' for t in group['tasks']):
        from hks_source_tail import apply_source_tail
        text,tail_applied,tail_reused,tail_conflicts=apply_source_tail(parser,group['tasks'],text,newline)
        applied+=tail_applied;reused+=tail_reused;conflicts.extend(tail_conflicts)
    parser.validate_source_blocks(parser.lex_hks(text))
    if applied:
        lua51_compile_check(text, target)
    if conflicts:
        return {"status": "CONFLICT", "conflicts": conflicts, "applied": 0, "reused": reused, "writes": 0}
    if applied and not inspect_only:
        output.write_bytes(text.encode("utf-8"))
        ir = parser.source_semantic_ir(output, "1.3.3.0")
        if ir.get("status") != "PASS":
            raise ValueError("Final HKS did not pass the existing source parser")
    return {"status": "CHECKED" if inspect_only else ("APPLIED" if applied else "ALREADY_PRESENT"), "applied": applied, "reused": reused, "writes": int(bool(applied) and not inspect_only), 'functionMerges': function_merges}


def bank_semantics(lib, bank):
    return {"hirc": {str(k): lib.sha256(v.raw) for k, v in bank.hirc.items()}, "wem": {str(k): lib.sha256(v) for k, v in bank.wem.items()},
            "metadata": [(c.tag.hex(), lib.sha256(c.payload)) for c in bank.chunks if c.tag not in (b"HIRC", b"DIDX", b"DATA")]}


def wwise_id(name):
    value = 2166136261
    for byte in name.lower().encode("ascii"):
        value = ((value * 16777619) & 0xffffffff) ^ byte
    return value


def audio_batch(project, group, target, output, inspect_only):
    lib = load_module("eldennr_recorded_wwise", Path(__file__).with_name("adapters") / "wwise_bank.py")
    event_tasks = [t for t in group["tasks"] if t["kind"] == "WWISE_EVENTS"]
    preparation = None
    if event_tasks:
        preparation_key = identity({"target": file_hash(target), "tasks": event_tasks,
            "sources": [file_hash(component_path(Path(t["componentRoot"]), t["spec"]["payload"])) for t in event_tasks],
            "adapter": file_hash(Path(__file__).with_name("prepare_wwise_events.py"))})
        work = output.parent / ("typed-events-" + preparation_key[:24])
        work.mkdir(parents=True, exist_ok=True)
        request, report = work / "request.json", work / "report.json"
        import json
        request.write_text(json.dumps({"project": str(project), "work": str(work), "target": str(target), "tasks": [dict(t["spec"], componentId=t["componentId"], source=str(component_path(Path(t["componentRoot"]), t["spec"]["payload"]))) for t in event_tasks]}), encoding="utf-8")
        import sys
        python = Path(sys.executable)
        process = subprocess.run([str(python), "-B", "-X", "utf8", str(Path(__file__).with_name("prepare_wwise_events.py")), str(request), str(report)], capture_output=True, text=True, encoding="utf-8", errors="replace")
        (work / "preparation.log").write_text(process.stdout + process.stderr, encoding="utf-8")
        if process.returncode or not report.is_file():
            raise ValueError(f"Typed Wwise preparation failed: {work / 'preparation.log'}")
        preparation = read_json(report)
        if preparation["status"] != "PASS":
            return dict(preparation, applied=0, writes=0)
        prepared = Path(preparation["preparedBank"])
    else:
        prepared = Path(target)
    bank = lib.parse_bank(prepared)
    original_wem, original_order, original_data = dict(bank.wem), list(bank.didx_order), bank.data_payload
    applied = int(bank_semantics(lib, bank) != bank_semantics(lib, lib.parse_bank(Path(target)))) if event_tasks else 0
    reused = 0
    conflicts = []
    runtime_dependency_banks = []
    actor_mixer_unions = []
    union_after = {}
    for task in group["tasks"]:
        root = Path(task["componentRoot"])
        plan = task["spec"]
        if task["kind"] == "WWISE_EVENTS":
            continue
        else:
            objects, wems, metadata = plan["objects"], plan["wems"], plan["metadata"]
        for collection, entries in (("hirc", objects), ("wem", wems)):
            mapping = getattr(bank, collection)
            for entry in entries:
                old = mapping.get(entry["id"])
                old_bytes = old.raw if old is not None and collection == "hirc" else old
                if entry.get('actorMixerChildAppendUnion') is not None:
                    if collection != 'hirc':
                        raise ValueError('ActorMixer child append policy requires a HIRC owner')
                    from wwise_actor_mixer_union import prepare_object_union
                    entry, union_proof = prepare_object_union(project, root, entry, old_bytes, output.parent, lib)
                    actor_mixer_unions.append(union_proof)
                old_hash = lib.sha256(old_bytes) if old_bytes is not None else None
                if old_hash == entry["after"]:
                    reused += 1
                    continue
                if old_hash != entry["before"]:
                    union = None
                    if collection == "hirc" and old_bytes is not None and entry["after"] is not None:
                        from wwise_actor_mixer_union import stale_parent_union
                        union = stale_parent_union(project, root, entry, old_bytes, output.parent, lib)
                    if union is None:
                        conflicts.append({"componentId": task["componentId"], "unit": [collection, entry["id"]], "reason": "AUDIO_OBJECT_CONFLICT", "before": entry["before"], "current": old_hash, "after": entry["after"]})
                        continue
                    union_after[(entry["id"], entry["after"])] = union[0]["after"]
                    entry = union[0]
                    actor_mixer_unions.append(union[1])
                    if old_hash == entry["after"]:
                        reused += 1
                        continue
                if entry["after"] is None:
                    mapping.pop(entry["id"], None)
                else:
                    raw = entry["raw"] if "raw" in entry else component_path(root, entry["payload"]).read_bytes()
                    if lib.sha256(raw) != entry["after"]:
                        raise ValueError("Audio payload identity mismatch")
                    mapping[entry["id"]] = lib.parse_hirc(struct.pack("<I", 1) + raw)[1][entry["id"]] if collection == "hirc" else raw
                applied += 1
        for entry in metadata:
            tag = entry["tag"].encode("ascii")
            found = [c for c in bank.chunks if c.tag == tag]
            if len(found) > 1:
                raise ValueError("Ambiguous audio metadata tag")
            old_hash = lib.sha256(found[0].payload) if found else None
            if old_hash == entry["after"]:
                reused += 1
                continue
            if old_hash != entry["before"]:
                conflicts.append({"componentId": task["componentId"], "unit": ["metadata", entry["tag"]], "reason": "AUDIO_METADATA_CONFLICT"})
                continue
            if entry["after"] is None:
                bank.chunks = [c for c in bank.chunks if c.tag != tag]
            else:
                raw = component_path(root, entry["payload"]).read_bytes()
                if lib.sha256(raw) != entry["after"]:
                    raise ValueError("Audio metadata payload identity mismatch")
                if found:
                    found[0].payload = raw
                else:
                    bank.chunks.append(lib.Chunk(tag, raw))
            applied += 1
    if conflicts:
        return {"status": "CONFLICT", "applied": 0, "reused": reused, "conflicts": conflicts, "writes": 0}
    if any(t['spec'].get('layout') for t in group['tasks']):
        from wwise_layout import apply_layout
        result = apply_layout(project, group, target, output, bank, lib, inspect_only, union_after)
        if actor_mixer_unions:
            result['actorMixerChildUnions'] = actor_mixer_unions
        return result
    if applied and not inspect_only:
        # Sets: list membership was quadratic (14 s for cs_main's 65k objects).
        listed, indexed = set(bank.hirc_order), set(bank.didx_order)
        horder = [i for i in bank.hirc_order if i in bank.hirc] + [i for i in bank.hirc if i not in listed]
        worder = [i for i in bank.didx_order if i in bank.wem] + [i for i in bank.wem if i not in indexed]
        if bank.wem == original_wem:
            # Object-only edits preserve exact offsets, including shared or
            # repeated DATA ranges whose positions cannot be recovered by find.
            didx = next((c.payload for c in bank.chunks if c.tag == b'DIDX'), b'')
            data = original_data
        else:
            retained_order = [i for i in original_order if bank.wem.get(i) == original_wem[i]]
            retained = {i: original_wem[i] for i in retained_order}
            didx, data = lib.build_didx_and_data(worder, bank.wem, original_data, retained_order, retained)
        output.write_bytes(lib.serialize_bank(bank, lib.build_hirc_payload(horder, bank.hirc), didx, data))
        if any(t['spec'].get('validateRuntimeGraph') for t in group['tasks']):
            from wwise_state_groups import decode
            from wwise_node_delta import index_nodes
            from wwise_runtime_graph import inspect_graph, order_nodes
            nodes = index_nodes(decode(Path(project), output, output.parent/'runtime-order'))
            selected = {r['id'] for t in group['tasks'] for r in t['spec'].get('objects', []) if r['after'] is not None}
            consumers = [c for t in group['tasks'] for c in t['spec'].get('runtimeConsumers', [])]
            dependency_paths = sorted({p for t in group['tasks'] for p in t['spec'].get('dependencyBanks', [])})
            runtime_nodes = {}
            if dependency_paths:
                physical_parts = Path(group['physicalPath']).parts
                runtime_root = Path(target).resolve()
                for expected in reversed(physical_parts):
                    if runtime_root.name.casefold() != expected.casefold():
                        raise ValueError('Audio target path does not end with its declared physicalPath')
                    runtime_root = runtime_root.parent
                for dependency in dependency_paths:
                    dependency_path = runtime_root / Path(dependency)
                    if not dependency_path.is_file():
                        raise ValueError('Declared audio runtime dependency bank is missing: '+dependency)
                    dependency_nodes = index_nodes(decode(Path(project), dependency_path, output.parent/('runtime-dependency-'+identity([dependency,file_hash(dependency_path)])[:24])))
                    for object_id, node in dependency_nodes.items():
                        if object_id in runtime_nodes and canonical(runtime_nodes[object_id]) != canonical(node):
                            raise ValueError('Declared audio dependency banks contain a conflicting HIRC object: '+str(object_id))
                        runtime_nodes.setdefault(object_id, node)
                    runtime_dependency_banks.append({'physicalPath': dependency, 'sha256': file_hash(dependency_path), 'nodes': len(dependency_nodes)})
            runtime_nodes.update(nodes)
            graph = inspect_graph(runtime_nodes, selected, consumers)
            if graph['errors']:
                raise ValueError('Assembled audio runtime graph errors: '+str(graph['errors']))
            horder = order_nodes(horder, graph['dependencies'])
            output.write_bytes(lib.serialize_bank(bank, lib.build_hirc_payload(horder, bank.hirc), didx, data))
            reread = lib.parse_bank(output)
            if reread.hirc_order != horder:
                raise ValueError('Serialized audio runtime order differs')
        if bank_semantics(lib, lib.parse_bank(output)) != bank_semantics(lib, bank):
            raise ValueError("Serialized audio objects/media/metadata differ from the assembled bank")
    return {"status": "CHECKED" if inspect_only else ("APPLIED" if applied else "ALREADY_PRESENT"), "applied": applied, "reused": reused, "writes": int(bool(applied) and not inspect_only), "typedEventPreparation": preparation, "runtimeDependencyBanks": runtime_dependency_banks, **({'actorMixerChildUnions': actor_mixer_unions} if actor_mixer_unions else {})}
