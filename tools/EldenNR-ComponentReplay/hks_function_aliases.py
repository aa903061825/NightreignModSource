"""Source-bound top-level function identities; never duplicate callback bodies.

Optional insertionBeforeFunction preserves an accepted top-level execution order.
The anchor and source callbacks are both exact token-bound definitions.
"""
import re

def apply_aliases(parser,tasks,text,newline):
    from semantic_compose import identity
    from text_audio_batch import normalized
    applied=reused=0;conflicts=[];additions=[];anchors={}
    tokens=parser.lex_hks(text);declarations,_=parser.parse_function_declarations(tokens,parser.validate_source_blocks(tokens))
    assignments=parser.source_assignments(tokens,declarations)
    def same_source(declaration,source):
        return normalized(parser.lex_hks(text[declaration['start']:declaration['end']]))==normalized(parser.lex_hks(source))
    for task in tasks:
        if task['kind']!='HKS_FUNCTION_ALIASES':continue
        anchor=task['spec'].get('insertionBeforeFunction');anchor_decl=None
        if anchor is not None:
            if not isinstance(anchor,dict) or not anchor.get('name') or not anchor.get('source'):
                raise ValueError('Alias insertionBeforeFunction requires a named complete source preimage')
            found=[d for d in declarations if d['name']==anchor['name'] and d['parentFunctionId'] is None]
            if len(found)!=1 or not same_source(found[0],anchor['source']):
                conflicts.append({'unit':anchor['name'],'reason':'ALIAS_INSERTION_ANCHOR_MISSING_OR_CHANGED'});continue
            anchor_decl=found[0]
        for row in task['spec']['aliases']:
            name,source=row['name'],row['source']
            if not all(re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*',x) for x in (name,source)):raise ValueError('Simple function identifiers required')
            ds=[d for d in declarations if d['name']==source and d['parentFunctionId'] is None]
            if len(ds)!=1 or identity(normalized(parser.lex_hks(text[ds[0]['start']:ds[0]['end']])))!=row['sourceTokenSha256']:
                conflicts.append({'unit':name,'reason':'SOURCE_CALLBACK_CHANGED'});continue
            if anchor_decl is not None and ds[0]['end']>=anchor_decl['start']:
                conflicts.append({'unit':name,'reason':'ALIAS_INSERTION_PRECEDES_SOURCE_CALLBACK'});continue
            if any(d['name']==name for d in declarations):
                conflicts.append({'unit':name,'reason':'ALIAS_IS_A_FUNCTION_DECLARATION'});continue
            found=[a for a in assignments if a['target']==name]
            if found:
                a=found[0];rhs=tokens[a['rhsStartIndex']:a['rhsEndIndex']]
                position=tokens[a['tokenIndex']-1].start
                if len(found)!=1 or a['scope']!='top-level' or a['blockDepth']!=0 or a['lhsTargetCount']!=1 or len(rhs)!=1 or rhs[0].value!=source or position<=ds[0]['end'] or (anchor_decl is not None and position>=anchor_decl['start']):
                    conflicts.append({'unit':name,'reason':'ALIAS_PREIMAGE_OR_ORDER_CHANGED'})
                else:reused+=1
            elif name in {n for n,s in additions}:
                if (name,source) not in additions or anchors[name]!=anchor:conflicts.append({'unit':name,'reason':'DECLARED_ALIAS_COLLISION'})
            else:additions.append((name,source));anchors[name]=anchor;applied+=1
    if additions and not conflicts:
        groups={}
        for name,source in additions:
            anchor=anchors[name];key=anchor['name'] if anchor else None
            group=groups.setdefault(key,{'anchor':anchor,'aliases':[]})
            group['aliases'].append((name,source))
        for group in groups.values():
            body=''.join(n+' = '+s+newline for n,s in group['aliases'])
            anchor=group['anchor']
            if anchor is None:
                text=text.rstrip('\r\n')+newline+newline+'-- Source-bound private runtime table entries.'+newline+body
            else:
                current=parser.lex_hks(text);ds,_=parser.parse_function_declarations(current,parser.validate_source_blocks(current))
                found=[d for d in ds if d['name']==anchor['name'] and d['parentFunctionId'] is None]
                if len(found)!=1 or not same_source(found[0],anchor['source']):raise ValueError('Alias anchor changed during insertion')
                at=found[0]['start'];text=text[:at]+body+newline+text[at:]
    return text,applied,reused,conflicts
