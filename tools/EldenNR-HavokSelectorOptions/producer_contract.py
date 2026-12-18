"""Token-aware inventory of source-route writes and dynamic setter aliases."""
from __future__ import annotations
import hashlib
from pathlib import Path
from typing import Iterable


def _literal(token) -> str | None:
    if token.kind != 'string': return None
    s=token.value
    if len(s)>=2 and s[0] in ('"', "'") and s[-1]==s[0]:
        # Route identifiers contain no escapes. Escaped/long literals are treated
        # as dynamic and force a producer review rather than guessed decoding.
        return s[1:-1] if '\\' not in s[1:-1] else None
    return None


def writer_inventory(project: Path, text: str, source_variables: Iterable[str]) -> list[dict]:
    import compact_selectors as compact
    parser=compact.parser_module(project)
    tokens=parser.lex_hks(text)
    decls,_=parser.parse_function_declarations(tokens,parser.validate_source_blocks(tokens))
    sources=set(source_variables)
    entries=[]
    for i,token in enumerate(tokens):
        value=token.value
        marker=None;target=None
        if token.kind=='ident' and value in ('SetVariable','EldenNRVariantSetRoute'):
            if i and tokens[i-1].value=='function':continue
            if i+2<len(tokens) and tokens[i+1].value=='(':
                target=_literal(tokens[i+2])
                if target is not None and target not in sources:continue
                marker=value+('::literal' if target is not None else '::dynamic')
            else:
                marker=value+'::alias'
        elif token.kind=='string' and _literal(token) in ('SetVariable','EldenNRVariantSetRoute'):
            marker='setter-name-lookup'
        elif value in ('getfenv','setfenv','_G'):
            marker='dynamic-environment-access'
        elif value=='act' and i+2<len(tokens) and tokens[i+1].value=='(':
            op=tokens[i+2]
            numeric=None
            if op.kind=='number':
                try:numeric=int(op.value,0)
                except ValueError:
                    try:numeric=float(op.value)
                    except ValueError:pass
            if op.value=='SetHavokVariable' or numeric==148:
                marker='native-variable-write'
        if marker is None:continue
        containers=[d for d in decls if d['start']<=token.start<d['end']]
        owner=min(containers,key=lambda d:d['end']-d['start']) if containers else None
        if owner and owner['name']=='SetVariable':
            # The actual generated setter is tested independently, including its
            # original write, mirror writes, return and read-view independence.
            continue
        if owner:
            body=text[owner['start']:owner['end']].replace('\r\n','\n')
            owner_hash=hashlib.sha256(body.encode()).hexdigest()
            name=owner['name'] if owner['declarationKind']!='anonymous' else '<anonymous:'+owner_hash[:16]+'>'
        else:
            # Pin the complete top-level statement window, excluding line numbers.
            lo=max(0,i-4);hi=min(len(tokens),i+15)
            body=' '.join(t.value for t in tokens[lo:hi])
            owner_hash=hashlib.sha256(body.encode()).hexdigest();name='<top-level>'
        entries.append({'owner':name,'ownerSha256':owner_hash,'kind':marker,'literalTarget':target})
    return sorted(entries,key=lambda e:(e['owner'],e['kind'],e['literalTarget'] or '',e['ownerSha256']))
