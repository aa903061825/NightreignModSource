"""Three-way rebase of one component's affinity-table change onto the current DLL.

Every NightreignIndependentAffinity.dll on the line is extend_affinity.py of one authenticated
source (affinity-source.json) with a set of rows: carriers, exclusion masks and profile weights.
The rows of a DLL are read back from its bytes and admitted only when extend_affinity rebuilds
that exact file from the source. A component's change is rows(component) - rows(base). It is
applied to rows(target) only where the target still holds the base value (or already holds the
component value); a row both sides changed differently is a real conflict and nothing is written.
The output is rebuilt from the source and its rows are read back and compared again.
"""
from __future__ import annotations
import argparse,hashlib,json,struct,sys
from pathlib import Path
import pefile,capstone
import extend_affinity as ea
import verified_n01_profile

HERE=Path(__file__).resolve().parent
AUTHORITY=HERE/'affinity-source.json'
SCHEMA='EldenNR.AffinityRebase.v1'

def sha(data:bytes)->str:return hashlib.sha256(data).hexdigest()

def authority()->tuple[Path,dict]:
 doc=json.loads(AUTHORITY.read_text(encoding='utf-8'))
 if doc.get('schema')!='EldenNR.AffinitySourceAuthority.v1':raise ValueError('Unknown affinity source authority')
 files={}
 for key,row in doc['files'].items():
  path=HERE/row['path']
  if sha(path.read_bytes())!=row['sha256']:raise ValueError('Affinity source authority changed: '+key)
  files[key]=path
 return files['source'],dict(prior_report=files['priorReport'],prior_source=files['priorSource'],parent_module=files['parentModule'])

def table_rows(raw:bytes)->dict:
 """Carriers, exclusions and profile weights as the compiled consumers see them."""
 pe=pefile.PE(data=raw,fast_load=True)
 md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64);md.detail=True
 start,count={},{}
 for label,rva,_,key,edge in ea.REFERENCES:
  off=pe.get_offset_from_rva(rva);ins=next(md.disasm(raw[off:off+15],rva))
  if ins.mnemonic!='lea' or ins.disp_size!=4 or edge!='begin':raise ValueError('Affinity table consumer differs: '+label)
  start[key]=ins.address+ins.size+ins.disp
 for label,rva,_,key in ea.BOUNDS:
  off=pe.get_offset_from_rva(rva);ins=next(md.disasm(raw[off:off+15],rva))
  if ins.imm_size!=4 or count.setdefault(key,ins.operands[-1].imm)!=ins.operands[-1].imm:raise ValueError('Affinity table bounds disagree: '+label)
 carriers={}
 for i in range(count['carrier']):
  rid,weapon,table,profile,special=struct.unpack('<iiiB?2x',pe.get_data(start['carrier']+i*16,16))
  carriers[rid]=(weapon,table,profile,special)
 exclusions=dict(struct.unpack('<iI',pe.get_data(start['exclusion']+i*8,8)) for i in range(count['exclusion']))
 if len(carriers)!=count['carrier'] or len(exclusions)!=count['exclusion']:raise ValueError('Affinity table keys repeat')
 table=pe.get_data(ea.PROFILE_TABLE_RVA,ea.PROFILE_STRIDE*ea.PROFILE_COUNT)
 weights={}
 for p in range(ea.PROFILE_COUNT):
  blk=p*ea.PROFILE_STRIDE
  for i in range(table[blk+2]):
   key=(p,table[blk+3+2*i])
   if key in weights:raise ValueError('Affinity profile entry repeats')
   weights[key]=table[blk+4+2*i]
 return {'carriers':carriers,'exclusions':exclusions,'weights':weights}

def plan_for(source:dict,rows:dict,source_sha:str)->dict:
 """The extend_affinity plan that turns the source rows into these rows."""
 s,t=source['carriers'],rows['carriers']
 if set(s)-set(t):raise ValueError('AFFINITY_SOURCE_CARRIER_REMOVED')
 if set(source['weights'])!=set(rows['weights']):raise ValueError('AFFINITY_PROFILE_ENTRIES_DIFFER')
 additions,updates,profiles,scope=[],[],[],set()
 for rid,(weapon,table,profile,special) in sorted(t.items()):
  if rid not in s:
   if special:raise ValueError('AFFINITY_SPECIAL_CARRIER_ADDED')
   additions.append(dict(id=rid,weapon=weapon,table=table,profile=profile,special=False));scope.add(weapon);continue
  w0,t0,p0,s0=s[rid]
  if (w0,s0)!=(weapon,special):raise ValueError('AFFINITY_CARRIER_ROOT_CHANGED')
  before=dict(id=rid,weapon=weapon,table=t0,profile=p0)
  if t0!=table:
   updates.append(dict(id=rid,before=before,after=dict(before,table=table)));before=dict(before,table=table);scope.add(weapon)
  if p0!=profile:
   profiles.append(dict(id=rid,before=before,after=dict(before,profile=profile)));scope.add(weapon)
 exclusions=[]
 for weapon in sorted(set(source['exclusions'])|set(rows['exclusions'])):
  a,b=source['exclusions'].get(weapon,0),rows['exclusions'].get(weapon,0)
  if a!=b:exclusions.append(dict(weapon=weapon,before=a,after=b));scope.add(weapon)
 plan=dict(schema='EldenNR.AffinityTableExtension.v1',sourceSha256=source_sha,weaponScope=sorted(scope),
           additions=additions,updates=updates,profileUpdates=profiles,exclusions=exclusions)
 weights=[dict(profile=p,affinity=a,before=source['weights'][(p,a)],after=w) for (p,a),w in sorted(rows['weights'].items())
          if source['weights'][(p,a)]!=w]
 if weights:plan['weightUpdates']=weights
 return plan

class Rebuilder:
 def __init__(self,work:Path):
  self.source,self.adapter=authority();self.raw=self.source.read_bytes();self.source_sha=sha(self.raw)
  verified=verified_n01_profile.profile(ea,self.raw,**self.adapter)
  self.rows=table_rows(self.raw)
  if {r['id']:(r['weapon'],r['table'],r['profile'],bool(r.get('special',False))) for r in verified[0]}!=self.rows['carriers'] \
     or dict(verified[1])!=self.rows['exclusions']:raise ValueError('Source table readback differs from its verified profile')
  self.work=Path(work);self.work.mkdir(parents=True,exist_ok=True)
 def build(self,rows:dict,label:str)->tuple[bytes,Path]:
  plan=self.work/f'{label}-plan.json';out=self.work/f'{label}.dll';report=self.work/f'{label}-build.json'
  plan.write_text(json.dumps(plan_for(self.rows,rows,self.source_sha)),encoding='utf-8')
  for f in (out,report):
   if f.exists():f.unlink()
  ea.build(self.source,None,None,plan,out,report,**self.adapter)
  return out.read_bytes(),out
 def admit(self,raw:bytes,label:str)->dict:
  rows=table_rows(raw);rebuilt,_=self.build(rows,label)
  if sha(rebuilt)!=sha(raw):raise ValueError('AFFINITY_ROWS_NOT_REPRODUCIBLE: '+label)
  return rows

def three_way(base:dict,component:dict,target:dict)->tuple[dict,list,list]:
 merged={k:dict(v) for k,v in target.items()};changes,conflicts=[],[]
 for table in ('carriers','exclusions','weights'):
  b,a,t=base[table],component[table],target[table]
  for key in sorted(set(b)|set(a),key=repr):
   before,after=b.get(key),a.get(key)
   if before==after:continue
   current=t.get(key)
   row={'table':table,'key':list(key) if isinstance(key,tuple) else key,'before':before,'after':after,'target':current}
   if current==after:changes.append(dict(row,resolution='ALREADY_PRESENT'));continue
   if current!=before:conflicts.append(row);continue
   if after is None:merged[table].pop(key,None)
   else:merged[table][key]=after
   changes.append(dict(row,resolution='APPLIED'))
 return merged,changes,conflicts

def rebase(base:Path,component:Path,target:Path,output:Path,report:Path,work:Path)->dict:
 if output.exists():raise ValueError('Only a new separate output is allowed')
 raws={k:Path(p).read_bytes() for k,p in (('base',base),('component',component),('target',target))}
 r=Rebuilder(work)
 rows={k:r.admit(v,k) for k,v in raws.items()}
 merged,changes,conflicts=three_way(rows['base'],rows['component'],rows['target'])
 result={'schema':SCHEMA,'sourceSha256':r.source_sha,'authoritySha256':sha(AUTHORITY.read_bytes()),
         'baseSha256':sha(raws['base']),'componentSha256':sha(raws['component']),'targetSha256':sha(raws['target']),
         'reproduced':['base','component','target'],'componentChanges':changes,'conflicts':conflicts,
         'counts':{k:len(v) for k,v in merged.items()}}
 if conflicts:
  result.update(status='CONFLICT')
 else:
  data,_=r.build(merged,'merged') if merged!=rows['target'] else (raws['target'],None)
  if table_rows(data)!=merged:raise ValueError('Merged table readback differs')
  output.parent.mkdir(parents=True,exist_ok=True);temp=output.with_suffix(output.suffix+'.tmp');temp.write_bytes(data)
  if temp.read_bytes()!=data:raise ValueError('File readback differs')
  temp.replace(output)
  result.update(status='PASS',resolution='MERGED' if merged!=rows['target'] else 'ALREADY_PRESENT',
                output=str(output),outputSha256=sha(data),reproduced=result['reproduced']+['output'])
 report.parent.mkdir(parents=True,exist_ok=True)
 report.write_text(json.dumps(result,ensure_ascii=False,indent=1)+'\n',encoding='utf-8')
 return result

def main()->int:
 p=argparse.ArgumentParser(description=__doc__)
 for name in ('base','component','target','output','report','work'):p.add_argument('--'+name,type=Path,required=True)
 a=p.parse_args();r=rebase(a.base,a.component,a.target,a.output,a.report,a.work)
 print(json.dumps({k:r.get(k) for k in ('status','resolution','targetSha256','outputSha256')}))
 return 0 if r['status']=='PASS' else 3
if __name__=='__main__':sys.exit(main())
