"""Explicit source-bound chunk-tail placement for literal sparse table additions."""
import re


def apply_sparse_tail(parser,tasks,text,newline):
    from semantic_compose import identity
    from text_audio_batch import normalized
    applied=reused=0;conflicts=[]
    for task in tasks:
        if task['kind']!='HKS_SPARSE_TABLE' or 'insertionAtChunkEnd' not in task['spec']:continue
        spec=task['spec'];anchor=spec['insertionAtChunkEnd'];table=spec['table'];rows=spec['entries']
        if not isinstance(anchor,dict) or set(anchor)!={'afterFunction','sourceTokenSha256'} or not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*',table):
            raise ValueError('Explicit chunk-tail insertion requires a named function and token hash')
        keys=[r['refType'] for r in rows]
        if not rows or any(type(k) is not int or k<0 for k in keys) or len(set(keys))!=len(keys) or any(len(r['value'])!=3 or any(type(v) is not bool for v in r['value']) for r in rows):
            raise ValueError('Chunk-tail sparse entries require unique integer keys and boolean triples')
        tokens=parser.lex_hks(text);ends=parser.validate_source_blocks(tokens)
        declarations,_=parser.parse_function_declarations(tokens,ends);depths=parser.source_block_depths(tokens)
        matches=[d for d in declarations if d['name']==anchor['afterFunction'] and d['parentFunctionId'] is None and depths[d['startIndex']]==0]
        def conflict(reason):conflicts.append({'componentId':task['componentId'],'unit':table,'reason':reason})
        if len(matches)!=1 or identity(normalized(tokens[matches[0]['startIndex']:matches[0]['endIndex']+1]))!=anchor['sourceTokenSha256']:
            conflict('SPARSE_TAIL_ANCHOR_MISSING_OR_CHANGED');continue
        end=matches[0]['endIndex'];body=''.join(table+'['+str(r['refType'])+'] = {'+', '.join('TRUE' if v else 'FALSE' for v in r['value'])+'}'+newline for r in rows)
        tail=tokens[end+1:];expected=parser.lex_hks(body)
        if tail and normalized(tail)!=normalized(expected):
            conflict('SPARSE_TAIL_CONTAINS_OTHER_RUNTIME_STATEMENTS');continue
        starts=[i for i in range(end) if tokens[i].kind=='ident' and tokens[i].value==table and tokens[i+1].value=='=']
        if len(starts)!=1 or depths[starts[0]] or (starts[0] and tokens[starts[0]-1].value in ('local','.',':',',')) or tokens[starts[0]+2].value!='{':
            conflict('SPARSE_TAIL_TABLE_DECLARATION_UNPROVEN');continue
        opening=starts[0]+2;closing=parser.matching_index(tokens,opening,'{','}')
        current_keys=[];i=opening+1;valid=True
        while i<closing:
            if tokens[i].value in (',',';'):i+=1;continue
            if i+4>=closing or tokens[i].value!='[' or not re.fullmatch(r'\d+',tokens[i+1].value) or tokens[i+2].value!=']' or tokens[i+3].value!='=' or tokens[i+4].value!='{':valid=False;break
            current_keys.append(int(tokens[i+1].value));stop=parser.matching_index(tokens,i+4,'{','}')
            values=[t.value for t in tokens[i+5:stop]]
            if len(values)!=5 or values[1::2]!=[',',','] or any(v not in ('TRUE','FALSE') for v in values[::2]):valid=False;break
            i=stop+1
        if not valid or len(current_keys)!=len(set(current_keys)) or set(keys)&set(current_keys):
            conflict('SPARSE_TAIL_KEY_NOT_PROVEN_ABSENT_FROM_CONSTRUCTOR');continue
        for i in range(end+1):
            if tokens[i].kind!='ident' or tokens[i].value!=table or i==starts[0]:continue
            if i+1>=len(tokens) or tokens[i+1].value!='[':valid=False;break
            stop=parser.matching_index(tokens,i+1,'[',']');after=stop+1
            while after<len(tokens) and tokens[after].value=='[':after=parser.matching_index(tokens,after,'[',']')+1
            if after<len(tokens) and tokens[after].value=='=':
                if after!=stop+1 or stop!=i+3 or not re.fullmatch(r'\d+',tokens[i+2].value) or int(tokens[i+2].value) in keys:
                    valid=False;break
        if not valid:
            conflict('SPARSE_TAIL_PRIOR_WRITE_OR_TABLE_ESCAPE_UNPROVEN');continue
        if tail:reused+=len(rows)
        else:
            text=text.rstrip('\r\n')+newline+newline+'-- Source-bound private runtime table entries.'+newline+body
            applied+=len(rows)
    return text,applied,reused,conflicts
