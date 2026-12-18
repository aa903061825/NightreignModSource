"""Conservative availability proof for unchanged, positively guarded art clauses.

Unknown selectors keep the strict failure. This recognizes the native art
reader, optional pure numeric remaps, and explicit constant overrides only;
it is not a general HKS reachability analysis or a list of ignored events.
"""
from functools import lru_cache
import re
import hks_allocation as h
import hks_runtime_gates as runtime
import port_gates as g


def _values(source):
    return [t.value for t in h.hks.lex_hks(source)]


def _remap(body, raw):
    tokens = _values(body)
    if len(tokens) < 8 or tokens[:1] != ['function'] or tokens[2] != '(' or tokens[4] != ')':
        return None
    arg = tokens[3]
    if tokens[-3:] != ['return', arg, 'end']:
        return None
    clauses = tokens[5:-3]; mapping = {}
    while clauses:
        part, clauses = clauses[:8], clauses[8:]
        if (len(part) != 8 or part[:3] != ['if', arg, '=='] or
                part[4:6] != ['then', 'return'] or part[7] != 'end' or
                not part[3].isdigit() or not part[6].isdigit()):
            return None
        mapping.setdefault(int(part[3]), int(part[6]))
    return {mapping.get(v, v) for v in raw}


@lru_cache(maxsize=1)
def _native_reader():
    source = h.NATIVE_HKS.read_text(encoding='utf-8-sig')
    return ' '.join(_values(runtime.functions(source)['GetSwordArtInfo']))


_DELEGATING_READER = re.compile(
    r'function GetSwordArtInfo \( \) local (?P<art>\w+) , (?P<hand>\w+) = (?P<alias>\w+) \( \) '
    r'if (?P<guard>.+) then return (?:(?P<remap>\w+) \( )?env \( (?:GetSwordArtID|326) , \w+ \)(?P<close> \))? , \w+ end '
    r'return (?P=art) , (?P=hand) end')


def _native_reader_body(source, funcs, raw):
    """(innermost reader, remapped values) after peeling tail overrides that only keep the captured
    result or re-read an engine art (melee-c leftHandSkillPriority). They cannot publish a new value."""
    tokens, decls, _ = h.parse(source)
    versions = sorted((d for d in decls if d.get('parentFunctionId') is None and d['name'] == 'GetSwordArtInfo'),
                      key=lambda d: d['start'])
    if not versions:
        return None
    assignments = h.hks.source_assignments(tokens, decls); mapped = set()
    while len(versions) > 1:
        match = _DELEGATING_READER.fullmatch(' '.join(_values(source[versions[-1]['start']:versions[-1]['end']])))
        if match is None or bool(match['remap']) != bool(match['close']):
            return None
        if {'then', 'return', 'function', '=', 'end'} & set(match['guard'].split()):
            return None
        alias = [a for a in assignments if a['target'] == match['alias']]
        if len(alias) != 1:
            return None
        a = alias[0]; i = a['tokenIndex']
        if (a['scope'] != 'top-level' or a['blockDepth'] != 0 or a['lhsTargetCount'] != 1
                or a['rhsEndIndex']-a['rhsStartIndex'] != 1 or tokens[a['rhsStartIndex']].value != 'GetSwordArtInfo'
                # `local Alias = GetSwordArtInfo` or the private-global capture form (Lua 5.1 local cap)
                or i < 1 or (i >= 2 and tokens[i-2].value in ('.', ':', ','))
                or any(d['name'] == match['alias'] for d in decls)
                or not versions[-2]['end'] <= a['sourceStart'] < versions[-1]['start']):
            return None
        if match['remap']:
            values = _remap(funcs.get(match['remap'], ''), raw)
            if values is None:
                return None
            mapped.update(values)
        versions.pop()
    return source[versions[0]['start']:versions[0]['end']], mapped


def selector_values(source, raw):
    """Return an overestimate of selector values, or None when not provable."""
    funcs = runtime.functions(source)
    unwrapped = _native_reader_body(source, funcs, raw)
    if unwrapped is None:
        return None
    reader, mapped = unwrapped
    text = ' '.join(_values(reader)); possible = set(raw) | {0} | mapped
    unresolved = False

    def strip_remap(match):
        nonlocal unresolved
        name, inner = match.group(1), match.group(2)
        mapped = _remap(funcs.get(name, ''), raw)
        if mapped is None:
            unresolved = True
        else:
            possible.update(mapped)
        return inner

    # Match wrappers of the exact native engine art read, never arbitrary
    # functions that happen to contain a familiar identifier.
    text = re.sub(r'(\w+) \( (env \( (?:GetSwordArtID|326) , \w+ \)) \)', strip_remap, text)
    text = re.sub(r'\bGetSwordArtID\b', '326', text)
    if unresolved or text != _native_reader():
        return None
    tokens, decls, _ = h.parse(source)
    if any('c_SwordArtsID' in d['parameters'] for d in decls):
        return None
    writes = 0; reader_used = False
    for i, token in enumerate(tokens[:-2]):
        if token.value != 'c_SwordArtsID':
            continue
        # Member/array writes and shadowing are outside this proof.
        if i and tokens[i-1].value in ('.', ':', 'local'):
            return None
        if tokens[i+1].value != '=':
            j = i+1
            while j+1 < len(tokens) and tokens[j].value == ',' and tokens[j+1].kind == 'ident':
                j += 2
            if tokens[j].value == '=':
                return None
            continue
        if i and tokens[i-1].value == ',':
            return None
        writes += 1
        rhs = tokens[i+2]
        following = tokens[i+3].value if i+3 < len(tokens) else ''
        if following in ('+', '-', '*', '/', '%', '^', '..', 'and', 'or', '(', '[', '.', ':', ','):
            return None
        if rhs.kind == 'number' and rhs.value.isdigit():
            possible.add(int(rhs.value))
            continue
        parents = [d for d in decls if d['bodyStartIndex'] <= i < d['endIndex']]
        if not parents:
            return None
        owner = min(parents, key=lambda d: d['endIndex']-d['startIndex'])
        prefix = tokens[owner['bodyStartIndex']:i]
        # The native GetConstVariable capture may use a decompiler's alias.
        captures = [j for j in range(len(prefix)-8)
                    if prefix[j].value == 'local' and prefix[j+1].value == rhs.value and
                    prefix[j+2].value == ',' and prefix[j+3].kind == 'ident' and
                    [t.value for t in prefix[j+4:j+8]] == ['=', 'GetSwordArtInfo', '(', ')']]
        if len(captures) != 1:
            return None
        tail = prefix[captures[0]+8:]
        # No call or reassignment can intervene between the captured result
        # and its publication (the native hand assignment is allowed).
        if any(t.value == '(' for t in tail) or any(t.value == rhs.value for t in tail):
            return None
        reader_used = True
    if not writes or not reader_used:
        return None
    # The existing missing-name fallback and *_onUpdate wrapper cannot write
    # this selector or its reader. Other dynamic global access stays unknown.
    if any(t.value.strip('\"\'') in ('setfenv', 'loadstring', 'rawset', '__newindex') for t in tokens):
        return None
    for i, token in enumerate(tokens):
        if token.value != '_G':
            continue
        if ([t.value for t in tokens[max(0,i-2):i]] == ['setmetatable', '('] and
                [t.value for t in tokens[i+1:i+4]] == [',', 'global', ')']):
            continue
        if (i+6 < len(tokens) and tokens[i+1].value == '[' and tokens[i+2].kind == 'ident' and
                [t.value for t in tokens[i+3:i+5]] == ['.', '.'] and tokens[i+5].kind == 'string' and
                tokens[i+5].value.strip('\"\'') == '_onUpdate' and tokens[i+6].value == ']'):
            continue
        return None
    return possible


def availability(pk, roots, source):
    path = g.effective_file(roots, 'regulation.bin')
    if path is None:
        return None
    rows = pk.Regulation('nr', str(path)).column('SwordArtsParam', ['swordArtsType'])
    if not rows or any('swordArtsType' not in row['cells'] for row in rows):
        return None
    raw = {int(row['cells']['swordArtsType']) for row in rows}
    values = selector_values(source, raw)
    if values is None:
        return None
    return dict(values=sorted(values), regulation=str(path), regulationSha256=g.digest(path),
                rowCount=len(rows), selectorProof='NATIVE_READER_PURE_REMAPS_CONSTANT_OVERRIDES')
