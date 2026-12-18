"""Hash-locked UTF-8 HKS function/token edits, function aliases and table entries.
This does not decompile bytecode or infer a merge. It preserves every unrelated
source byte, parses both sides with HksSemanticAdapter, and rejects stale selectors.
"""
from pathlib import Path
import argparse,hashlib,json,os
import HksSemanticAdapter as hks

def sha(b): return hashlib.sha256(b).hexdigest()
def parse(s):
 t=hks.lex_hks(s); ends=hks.validate_source_blocks(t);d,_=hks.parse_function_declarations(t,ends);return t,d

def extract_function_source(s, name, expected_body_token_hash=None):
 """Return one structurally selected function without changing any source byte."""
 _,decls=parse(s);matches=[d for d in decls if d['name']==name]
 if len(matches)!=1:raise ValueError('Extracted function must be unique')
 d=matches[0]
 if expected_body_token_hash is not None and d['bodyTokenHash']!=expected_body_token_hash:
  raise ValueError('Extracted function token preimage differs')
 return s[d['start']:d['end']]

def signature_tokens(t,d):
 return [x.value for x in t[d['startIndex']:d['bodyStartIndex']]]

def declaration_identity(d):
 # Anonymous labels encode source line numbers, not runtime function names.
 # Earlier edits can move these lines while preserving every token. Order,
 # parameters and the body-hash checks below still bind each declaration.
 name=d['name']
 if name.startswith('<anonymous@') and name.endswith('>'):name='<anonymous>'
 return name,d.get('parameters')

def run(config:Path, output:Path, report:Path):
 c=json.loads(config.read_text(encoding='utf-8-sig'));src=Path(c['input']);raw=src.read_bytes()
 if sha(raw)!=c['expectedInputSha256']:raise ValueError('Input SHA-256 differs')
 if output.resolve()==src.resolve():raise ValueError('In-place HKS writes are forbidden')
 if raw.startswith(b'\x1bLua'):raise ValueError('This operation requires UTF-8 HKS source')
 bom=raw.startswith(b'\xef\xbb\xbf');s=raw.decode('utf-8-sig');t,decls=parse(s);edits=[];ledger=[];seen=set();removed=[];changed_signatures={};inserted_decls={}
 for op in c.get('functions',[]):
  key=(op['name'],op.get('occurrence',0))
  if key in seen:raise ValueError('Repeated function selector')
  seen.add(key);matches=[d for d in decls if d['name']==key[0]]
  if key[1]>=len(matches):raise ValueError('Missing function occurrence')
  d=matches[key[1]]
  if d['bodyTokenHash']!=op['expectedBodyTokenHash']:raise ValueError('Function token preimage differs')
  body=s[d['start']:d['end']];bt,bd=parse(body)
  if len(bd)!=1 or bd[0]['name']!=key[0]:raise ValueError('Nested functions require a separate explicit contract')
  local=[]
  if 'replacementSource' in op:
   if op.get('tokenEdits') or op.get('prepend'):raise ValueError('Whole-function replacement cannot mix token edits')
   body=op['replacementSource'];rt,rd=parse(body)
   if len(rd)!=1 or rd[0]['name']!=key[0] or rd[0]['start']!=rt[0].start or rd[0]['end']!=rt[-1].end:
    raise ValueError('Replacement must be exactly one complete function with the selected name')
  for edit in op.get('tokenEdits',[]):
   before=edit['beforeTokens'];hits=[i for i in range(len(bt)-len(before)+1) if [x.value for x in bt[i:i+len(before)]]==before]
   if len(hits)!=edit.get('expectedCount',1):raise ValueError('Token-sequence selector count differs')
   for i in hits:local.append((bt[i].start,bt[i+len(before)-1].end,edit['afterSource']))
  if op.get('prepend'):
   pos=bt[bd[0]['bodyStartIndex']-1].end;local.append((pos,pos,'\n'+op['prepend']+'\n'))
  last=len(body)+1
  for a,b,text in sorted(local,reverse=True):
   if b>last:raise ValueError('Overlapping token edits')
   body=body[:a]+text+body[b:];last=a
  at,ad=parse(body)
  if len(ad)!=1 or ad[0]['name']!=key[0]:raise ValueError('Function replacement changed its identity')
  if signature_tokens(bt,bd[0])!=signature_tokens(at,ad[0]):
   if 'expectedAfterSignatureTokens' not in op or signature_tokens(at,ad[0])!=op['expectedAfterSignatureTokens']:
    raise ValueError('Function signature change requires an exact after-signature contract')
  elif 'expectedAfterSignatureTokens' in op and signature_tokens(at,ad[0])!=op['expectedAfterSignatureTokens']:
   raise ValueError('Function after-signature contract differs')
  changed_signatures[d['start']]=declaration_identity(ad[0])
  edits.append((d['start'],d['end'],body));ledger.append({'function':key[0],'occurrence':key[1],'beforeBodyTokenHash':d['bodyTokenHash'],'afterBodyTokenHash':ad[0]['bodyTokenHash'],'beforeSignatureTokens':signature_tokens(bt,bd[0]),'afterSignatureTokens':signature_tokens(at,ad[0])})
 for op in c.get('removeFunctions',[]):
  key=(op['name'],op.get('occurrence',0))
  if key in seen:raise ValueError('Removed function overlaps an edited function')
  seen.add(key);matches=[d for d in decls if d['name']==key[0]]
  if key[1]>=len(matches):raise ValueError('Removed function is missing')
  d=matches[key[1]]
  if d['bodyTokenHash']!=op['expectedBodyTokenHash']:raise ValueError('Removed function preimage differs')
  body=s[d['start']:d['end']];_,nested=parse(body)
  if len(nested)!=1:raise ValueError('Nested function removal requires its own contract')
  edits.append((d['start'],d['end'],''));removed.append(d)
 for op in c.get('removeGlobalAssignments',[]):
  name=op['name'];value=op['expectedValue'];vt=hks.lex_hks(value)
  if len(vt)!=1 or (value not in ('TRUE','FALSE','nil') and not vt[0].value.replace('.','',1).isdigit()):raise ValueError('Removed global requires a scalar literal preimage')
  hits=[i for i in range(len(t)-2) if [t[i].value,t[i+1].value,t[i+2].value]==[name,'=',value] and not any(d['start']<=t[i].start<d['end'] for d in decls)]
  if len(hits)!=1:raise ValueError('Removed global assignment missing or ambiguous')
  i=hits[0];stack=[]
  for token in t[:i]:
   v=token.value
   if v in ('for','while'):stack.append(v+'_header')
   elif v=='do':
    if stack and stack[-1].endswith('_header'):stack[-1]=stack[-1][:-7]
    else:stack.append(v)
   elif v in ('function','if','repeat'):stack.append(v)
   elif v in ('end','until'):stack.pop()
  if stack:raise ValueError('Removed global must be top-level')
  ls=s.rfind('\n',0,t[i].start)+1;le=s.find('\n',t[i+2].end)
  if le<0:le=len(s)
  if s[ls:t[i].start].strip() or s[t[i+2].end:le].strip():raise ValueError('Removed global must occupy a standalone line')
  edits.append((t[i].start,t[i+2].end,''))
 append=[];aliases=[];added_decls=[]
 for op in c.get('globalNumberEdits',[]):
  name=op['name'];before=str(op['before']);after=str(op['after'])
  import math
  for value in (before,after):
   vt=hks.lex_hks(value)
   if len(vt)!=1 or not math.isfinite(float(value)):raise ValueError('Global number must be one finite numeric literal')
  hits=[i for i in range(len(t)-2) if [x.value for x in t[i:i+2]]==[name,'=']]
  if len(hits)!=1:raise ValueError('Global numeric assignment missing or ambiguous')
  i=hits[0];stack=[]
  for token in t[:i]:
   value=token.value
   if value in ('for','while'):stack.append(value+'_header')
   elif value=='do':
    if stack and stack[-1].endswith('_header'):stack[-1]=stack[-1][:-7]
    else:stack.append(value)
   elif value in ('function','if','repeat'):stack.append(value)
   elif value in ('end','until'):stack.pop()
  if stack:raise ValueError('Numeric assignment must be top-level')
  line_start=s.rfind('\n',0,t[i].start)+1;line_end=s.find('\n',t[i+2].end)
  if line_end<0:line_end=len(s)
  if s[line_start:t[i].start].strip() or s[t[i+2].end:line_end].strip():raise ValueError('Global number must occupy a standalone assignment line')
  if t[i+2].value!=before:raise ValueError('Global numeric preimage differs')
  edits.append((t[i+2].start,t[i+2].end,after));aliases.append({'global':name,'before':before,'after':after})
 added_globals=[]
 for op in c.get('addedGlobals',[]):
  # Top-level initial value of a new private global, appended after every function. Functions read it at
  # run time, after the whole file has loaded (an undefined global would read as the file's `dummy`).
  if op.get('expectedAbsent') is not True:raise ValueError('New globals require an explicit absent preimage')
  name=op['name'];value=op['valueSource'];nt=hks.lex_hks(name);vt=[x.value for x in hks.lex_hks(value)]
  if len(nt)!=1 or nt[0].value!=name or not name.isidentifier():raise ValueError('New global must be one identifier')
  literal=vt in (['false'],['true'],['nil'],['{','}'])
  if not literal and len(vt)==1:
   try:import math;literal=math.isfinite(float(vt[0]))
   except ValueError:literal=False
  if not literal:raise ValueError('New global requires a literal initial value')
  if any(x.value==name for x in t) or any(g['name']==name for g in added_globals):raise ValueError('New global name is already occupied')
  append.append(f'{name} = {value}');added_globals.append({'name':name,'valueTokens':vt})
 for op in c.get('addedFunctions',[]):
  if op.get('expectedAbsent') is not True:raise ValueError('New functions require an explicit absent preimage')
  name=op['name'];source=op['source'];nt,nd=parse(source)
  if len(nd)!=1 or nd[0]['name']!=name or nd[0]['start']!=nt[0].start or nd[0]['end']!=nt[-1].end:
   raise ValueError('New source must be exactly one complete named function')
  if any(x.value==name for x in t) or any(d['name']==name for d in added_decls):raise ValueError('New function name is already occupied')
  added_decls.extend(nd)
  if 'insertBefore' in op:
   anchors=[d for d in decls if d['name']==op['insertBefore']]
   if len(anchors)!=1 or anchors[0] in removed or anchors[0]['bodyTokenHash']!=op.get('expectedAnchorBodyTokenHash'):
    raise ValueError('Insertion anchor missing, ambiguous, removed, or stale')
   anchor=anchors[0];edits.append((anchor['start'],anchor['start'],source+'\n\n'))
   inserted_decls.setdefault(anchor['start'],[]).extend(nd)
  else:append.append(source)
 for op in c.get('functionAliases',[]):
  source=op['sourceName'];alias=op['aliasName']
  at=hks.lex_hks(alias)
  if len(at)!=1 or at[0].value!=alias or not alias.isidentifier():raise ValueError('Function alias must be one identifier')
  if any(x.value==alias for x in t) or any(x.get('aliasName')==alias for x in aliases):raise ValueError('Function alias already exists')
  found=[d for d in decls if d['name']==source]
  if len(found)!=1 or found[0]['bodyTokenHash']!=op['expectedSourceBodyTokenHash']:raise ValueError('Function alias source preimage differs')
  append.append(f'{alias} = {source}')
  aliases.append({'sourceName':source,'aliasName':alias,'sourceBodyTokenHash':found[0]['bodyTokenHash']})
 for op in c.get('tableEntries',[]):
  name=op['table'];donor=str(op['donorKey']);new=str(op['targetKey'])
  patterns=[[name,'[',new,']','=']]
  if any([x.value for x in t[i:i+5]]==patterns[0] for i in range(len(t)-4)):raise ValueError('Target table key already assigned')
  starts=[i for i in range(len(t)-2) if [x.value for x in t[i:i+3]]==[name,'=','{']]
  if len(starts)!=1:raise ValueError('Table constructor identity ambiguous')
  start=starts[0]+2;end=hks.matching_index(t,start,'{','}');entries={};i=start+1
  while i<end:
   if t[i].value in [',',';']:i+=1;continue
   if i+4>=end or [t[i].value,t[i+2].value,t[i+3].value,t[i+4].value]!=['[',']','=','{']:raise ValueError('Only literal numeric-key table entries are supported')
   key=t[i+1].value;finish=hks.matching_index(t,i+4,'{','}')
   if key in entries and key in (donor,new):raise ValueError('Duplicate selected source table key')
   entries[key]=s[t[i+4].start:t[finish].end];i=finish+1
  if donor not in entries:raise ValueError('Table donor missing')
  if new in entries:
   if not op.get('replaceExisting') or [x.value for x in hks.lex_hks(entries[new])]!=op.get('expectedTargetTokens'):
    raise ValueError('Table target occupied or preimage differs')
  payload=entries[donor];canonical=[x.value for x in hks.lex_hks(payload)]
  if canonical!=op['expectedDonorTokens']:raise ValueError('Table donor tokens differ')
  append.append(f'{name}[{new}] = {payload}');aliases.append({'table':name,'sourceKey':int(donor),'targetKey':int(new),'tokens':canonical})
 for op in c.get('numericTableAssignments',[]):
  name=op['table'];key=str(op['key']);value=op['value']
  if not isinstance(value,int) or isinstance(value,bool):raise ValueError('Numeric table value must be an integer')
  if any([x.value for x in t[i:i+5]]==[name,'[',key,']','='] for i in range(len(t)-4)):raise ValueError('Existing scalar override is not supported')
  starts=[i for i in range(len(t)-2) if [x.value for x in t[i:i+3]]==[name,'=','{']]
  if len(starts)!=1:raise ValueError('Scalar table identity ambiguous')
  start=starts[0]+2;end=hks.matching_index(t,start,'{','}');values={};i=start+1
  while i<end:
   if t[i].value in [',',';']:i+=1;continue
   if i+4>=end or [t[i].value,t[i+2].value,t[i+3].value]!=['[',']','=']:raise ValueError('Scalar table requires explicit literal keys')
   k=t[i+1].value
   if k in values:raise ValueError('Duplicate scalar table key')
   values[k]=int(t[i+4].value);i+=5
  if 'expectedValue' not in op or values.get(key)!=op['expectedValue']:raise ValueError('Scalar table preimage differs')
  append.append(f'{name}[{key}] = {value}');aliases.append({'table':name,'targetKey':int(key),'value':value,'expectedValue':op['expectedValue']})
 for op in c.get('tableValueEdits',[]):
  name=op['table'];key=str(op['key'])
  if any([x.value for x in t[i:i+5]]==[name,'[',key,']','='] for i in range(len(t)-4)):raise ValueError('Existing table override is not supported')
  starts=[i for i in range(len(t)-2) if [x.value for x in t[i:i+3]]==[name,'=','{'] and hks.enclosing_function(decls,i) is None]
  if len(starts)!=1:raise ValueError('Table constructor identity ambiguous')
  start=starts[0]+2;end=hks.matching_index(t,start,'{','}');matches=[];i=start+1
  while i<end:
   if t[i].value in [',',';']:i+=1;continue
   if i+4>=end or [t[i].value,t[i+2].value,t[i+3].value,t[i+4].value]!=['[',']','=','{']:raise ValueError('Table value edits require explicit single-token keys and table values')
   finish=hks.matching_index(t,i+4,'{','}')
   if t[i+1].value==key:matches.append((i+4,finish))
   i=finish+1
  if len(matches)!=1:raise ValueError('Table key missing or ambiguous')
  a,b=matches[0];before=[x.value for x in t[a:b+1]]
  if before!=op['expectedTargetTokens']:raise ValueError('Table value preimage differs')
  payload=op['afterSource'];pt=hks.lex_hks(payload)
  if not pt or pt[0].value!='{' or hks.matching_index(pt,0,'{','}')!=len(pt)-1:raise ValueError('Replacement must be exactly one table constructor')
  edits.append((t[a].start,t[b].end,payload));aliases.append({'table':name,'targetKey':key,'beforeTokens':before,'afterTokens':[x.value for x in pt]})
 for op in c.get('removeTableAssignments',[]):
  name=op['table'];key=str(op['key'])
  hits=[i for i in range(len(t)-4) if [x.value for x in t[i:i+5]]==[name,'[',key,']','=']]
  if len(hits)!=1:raise ValueError('Removed table assignment missing or ambiguous')
  i=hits[0];stack=[]
  for token in t[:i]:
   value=token.value
   if value in ('for','while'):stack.append(value+'_header')
   elif value=='do':
    if stack and stack[-1].endswith('_header'):stack[-1]=stack[-1][:-7]
    else:stack.append(value)
   elif value in ('function','if','repeat'):stack.append(value)
   elif value in ('end','until'):stack.pop()
  if stack:raise ValueError('Removed table assignment must be top-level')
  if t[i+5].value!='{':raise ValueError('Removed assignment requires a literal table value')
  end=hks.matching_index(t,i+5,'{','}')
  values=[x.value for x in t[i+5:end+1]]
  if values!=op['expectedValueTokens']:raise ValueError('Removed table assignment preimage differs')
  # A whole standalone line is the supported contract. Never remove part of
  # a multi-assignment, conditional statement, or trailing expression.
  line_start=s.rfind('\n',0,t[i].start)+1
  line_end=s.find('\n',t[end].end)
  if line_end<0:line_end=len(s)
  if s[line_start:t[i].start].strip() or s[t[end].end:line_end].strip():
   raise ValueError('Removed table assignment must occupy a standalone line')
  edits.append((t[i].start,t[end].end,''))
  aliases.append({'table':name,'targetKey':key,'removedAssignment':True,'beforeTokens':values})
 result=s;last=len(s)+1
 for a,b,text in sorted(edits,reverse=True):
  if b>last:raise ValueError('Overlapping functions')
  result=result[:a]+text+result[b:];last=a
 suffix=('\n-- Source-bound private runtime table entries.\n'+'\n'.join(append)+'\n') if append else ''
 result+=suffix;_,after=parse(result)
 survivors=[d for d in decls if d not in removed]
 expected_sequence=[]
 for d in survivors:
  expected_sequence.extend(declaration_identity(a) for a in inserted_decls.get(d['start'],[]))
  expected_sequence.append(changed_signatures.get(d['start'],declaration_identity(d)))
 placed={d['name'] for items in inserted_decls.values() for d in items}
 expected_sequence.extend(declaration_identity(d) for d in added_decls if d['name'] not in placed)
 if [declaration_identity(d) for d in after]!=expected_sequence:raise ValueError('Unplanned function identity/signature change')
 for expected_added in added_decls:
  actual_added=next(d for d in after if d['name']==expected_added['name'])
  if expected_added['bodyTokenHash']!=actual_added['bodyTokenHash']:raise ValueError('New function body changed')
 expected={ (x['function'],x['occurrence']):x['afterBodyTokenHash'] for x in ledger};counts={};occurrences={}
 for d in decls:
  occurrences[d['start']]=counts.get(d['name'],0);counts[d['name']]=counts.get(d['name'],0)+1
 added_names={d['name'] for d in added_decls}
 for before,current in zip(survivors,[d for d in after if d['name'] not in added_names]):
  key=(before['name'],occurrences[before['start']])
  if current['bodyTokenHash']!=expected.get(key,before['bodyTokenHash']):raise ValueError('Unplanned function body change')
 encoded=(b'\xef\xbb\xbf' if bom else b'')+result.encode('utf-8');output.parent.mkdir(parents=True,exist_ok=True);tmp=output.with_name(output.name+'.tmp');tmp.write_bytes(encoded)
 if tmp.read_bytes()!=encoded:raise ValueError('Serialized UTF-8 readback differs')
 parse(tmp.read_bytes().decode('utf-8-sig'));os.replace(tmp,output)
 report.parent.mkdir(parents=True,exist_ok=True);report.write_text(json.dumps({'status':'PASS','input':str(src),'inputSha256':sha(raw),'output':str(output),'outputSha256':sha(encoded),'functions':ledger,'removedFunctions':[{'name':d['name'],'bodyTokenHash':d['bodyTokenHash']} for d in removed],'removedGlobalAssignments':c.get('removeGlobalAssignments',[]),'addedFunctions':[{'name':d['name'],'parameters':d.get('parameters'),'bodyTokenHash':d['bodyTokenHash']} for d in added_decls],'addedGlobals':added_globals,'tableEntries':aliases,'unselectedFunctionBodiesUnchanged':True,'nonselectedSourceBytesPreserved':True,'compiledEquivalenceClaimed':False,'gameplayVerified':False},indent=2),encoding='utf-8')
 print(json.dumps({'status':'PASS','functions':len(ledger),'tableEntries':len(aliases)}))

if __name__=='__main__':
 a=argparse.ArgumentParser();a.add_argument('--config',required=True,type=Path);a.add_argument('--output',required=True,type=Path);a.add_argument('--report',required=True,type=Path);x=a.parse_args();run(x.config,x.output,x.report)
