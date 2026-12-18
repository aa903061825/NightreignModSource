"""Version-locked typed extension of the retained NA15 carrier/exclusion tables.

The current module's persistence, shop-stability, ABI checks, hooks and resolver
code are retained. Only declared table references/bounds and PE data-section
metadata change. This is not an assembler or a general binary patch interface.
"""
from __future__ import annotations
import argparse,hashlib,json,struct
import verified_n01_profile
from pathlib import Path
from typing import Any
import pefile
import capstone

SOURCE_SHA256='d24dde48cbd34584d6997c9fdb00c80d28ed0d4b2fbf4c87d076d4f3c932d386'
DERIVED_SHA256='7aaa083ba38233773185b9064f3ab2435cd0274e1d9bc1b26cc9f7c85c0c6c00'
DERIVED_PARENT_SHA256='e50c49314b5f02127ddc75289f9d7c50f568129115138aab47e62da867af9108'
UNION_6923_SHA256='7e9205ec86efaa4ae4d07c9fc8d62e4c9699b4f642681903a6dc04df82704512'
CARRIER_COUNT=6781
EXCLUSION_COUNT=181
# Instruction preimages are bound to the hash above. A changed executable is not
# admitted by changing a caller-supplied fingerprint or reusing old RVA assumptions.
REFERENCES=[
 ('carrier-begin-search',0x1153,'4c8d1d26850100','carrier','begin'),
 ('exclusion-begin-resolver',9068,'4c8d2d1d1b0300','exclusion','begin'),
]
# Objects adjacent to table ends are not table references. Keep the original
# game-image digest guard and diagnostic logger intact.
BOUNDARY_OBJECTS=[
 ('game-image-digest',0x1527,'488d1522290300',bytes.fromhex('9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a')),
 ('diagnostic-log-format',0x1b18,'4c8d0519290300',b'[NA15-universal] %s\r\n\0'),
]
BOUNDS=[
 ('carrier-search-upper',0x115c,'41b97d1a0000','carrier'),
 ('carrier-search-end',0x119a,'483d7d1a0000','carrier'),
 ('exclusion-search-upper-1',9092,'41b8b5000000','exclusion'),
 ('exclusion-search-end-1',9146,'483db5000000','exclusion'),
 ('exclusion-search-upper-2',9372,'41b8b5000000','exclusion'),
 ('exclusion-search-end-2',9425,'483db5000000','exclusion'),
]

def read(p:Path)->Any:return json.loads(p.read_text(encoding='utf-8-sig'))
def sha(b:bytes)->str:return hashlib.sha256(b).hexdigest()
def align(n:int,a:int)->int:return (n+a-1)//a*a
def carrier_bytes(rows:list[dict])->bytes:
 return b''.join(struct.pack('<iiiB?2x',r['id'],r['weapon'],r['table'],r['profile'],r.get('special',False)) for r in rows)
def exclusion_bytes(rows:list[tuple[int,int]])->bytes:return b''.join(struct.pack('<iI',*r) for r in rows)
# Profile weights. The generation detour 0x2300 draws a ruled carrier's affinity from a 14 x 0x22-byte
# .rdata table {u8 total; u8 0; u8 n; n x (u8 affinity, u8 weight)} indexed by the rule's profile; it sums the per-entry
# weights of the entries the weapon's exclusion mask lets through. `total` is never read (kept equal to the sum).
# These three RIP-relative LEAs are the only code references into the table.
PROFILE_TABLE_RVA=0x194a0;PROFILE_STRIDE=0x22;PROFILE_COUNT=14
PROFILE_REFERENCES=[
 ('profile0-membership',0x1df4,'4c8d15a8760100',0x194a3),
 ('profile-draw-sum',0x234f,'488d154a710100',0x194a0),
 ('profile-draw-pick',0x2465,'488d0534700100',0x194a0),
]

def profile_weights(pe:pefile.PE,raw:bytes,updates:list)->tuple[bytes,bytes,list]:
 """weightUpdates [{profile, affinity, before, after}] -> (table before, table after, changes)."""
 for label,rva,expected,target in PROFILE_REFERENCES:
  ins,_=instruction(pe,raw,rva,expected)
  if ins.mnemonic!='lea' or ins.disp_size!=4 or ins.address+ins.size+ins.disp!=target:raise ValueError(('Profile table consumer differs',label))
 old=pe.get_data(PROFILE_TABLE_RVA,PROFILE_STRIDE*PROFILE_COUNT);table=bytearray(old);seen=set();changes=[]
 def entries(p:int)->list[int]:
  blk=p*PROFILE_STRIDE;n=table[blk+2]
  if not 0<n<=(PROFILE_STRIDE-3)//2 or table[blk+1] or table[blk]!=sum(table[blk+4+2*i] for i in range(n)):raise ValueError(('Profile table preimage differs',p))
  return [blk+3+2*i for i in range(n)]
 for p in range(PROFILE_COUNT):entries(p)
 for u in updates:
  if set(u)!={'profile','affinity','before','after'} or any(type(u[k]) is not int for k in u):raise ValueError('Invalid profile weight update')
  p,a=u['profile'],u['affinity']
  if not 0<=p<PROFILE_COUNT or (p,a) in seen:raise ValueError(('Profile weight update outside retained ABI or repeated',p,a))
  seen.add((p,a));slots=[o for o in entries(p) if table[o]==a]
  if len(slots)!=1:raise ValueError(('Affinity is not exactly once in the profile',p,a))
  w=slots[0]+1
  if table[w]!=u['before']:raise ValueError(('Profile weight preimage differs',p,a))
  if not 0<=u['after']<=255 or u['after']==u['before']:raise ValueError(('Profile weight has no effective change or exceeds u8',p,a))
  table[w]=u['after'];blk=p*PROFILE_STRIDE;total=sum(table[o+1] for o in entries_unchecked(table,blk))
  if not 0<total<=255:raise ValueError(('Profile total weight outside u8 or empty',p))
  table[blk]=total;changes.append({'kind':'profile-weight','profile':p,'affinity':a,'before':u['before'],'after':u['after']})
 return old,bytes(table),changes

def entries_unchecked(table:bytes|bytearray,blk:int)->list[int]:return [blk+3+2*i for i in range(table[blk+2])]

def unique_offset(data:bytes,needle:bytes,label:str)->int:
 first=data.find(needle)
 if first<0 or data.find(needle,first+1)>=0:raise ValueError(f'{label} is not an exact unique retained table')
 return first

def instruction(pe:pefile.PE,data:bytes,rva:int,expected:str):
 raw=bytes.fromhex(expected);offset=pe.get_offset_from_rva(rva)
 if data[offset:offset+len(raw)]!=raw:raise ValueError(f'Stale instruction at {rva:x}')
 md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64);md.detail=True
 ins=list(md.disasm(raw,rva))
 if len(ins)!=1 or ins[0].size!=len(raw):raise ValueError('Instruction preimage does not delimit exactly one instruction')
 return ins[0],offset

def verify_boundary_objects(pe:pefile.PE,data:bytes)->list[dict]:
 """Reject changes to neighboring immutable startup and logging objects."""
 results=[]
 for name,rva,preimage,expected in BOUNDARY_OBJECTS:
  ins,_=instruction(pe,data,rva,preimage)
  if ins.mnemonic!='lea' or ins.disp_size!=4:raise ValueError('Unexpected boundary-object consumer')
  target=rva+ins.size+ins.disp
  if pe.get_data(target,len(expected))!=expected:raise ValueError(f'Changed immutable boundary object: {name}')
  results.append({'name':name,'consumerRva':rva,'targetRva':target,'bytes':len(expected),'sha256':sha(expected)})
 return results

def scan_references(pe:pefile.PE,data:bytes,tables:dict)->dict:
 """Check all executable sections and relocation-referenced absolute pointers."""
 md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64);md.detail=True;md.skipdata=True
 refs={k:[] for k in tables};absolute=[]
 for sec in pe.sections:
  if not sec.Characteristics&0x20000000:continue
  for ins in md.disasm(sec.get_data(),sec.VirtualAddress):
   if ins.id==0:continue
   for op in ins.operands:
    if op.type==capstone.x86.X86_OP_MEM and op.mem.base==capstone.x86.X86_REG_RIP:
     addr=ins.address+ins.size+op.mem.disp
     for key,t in tables.items():
      if t['rva']<=addr<t['rva']+t['bytes']:
       refs[key].append({'rva':ins.address,'target':addr,'relativeOffset':addr-t['rva'],'instruction':ins.bytes.hex()})
    elif op.type==capstone.x86.X86_OP_IMM and ins.mnemonic not in ['call','jmp'] and not ins.mnemonic.startswith('j'):
     for key,t in tables.items():
      if pe.OPTIONAL_HEADER.ImageBase+t['rva']<=op.imm<pe.OPTIONAL_HEADER.ImageBase+t['rva']+t['bytes']:
       absolute.append({'rva':ins.address,'table':key,'kind':'immediate-address'})
 for block in getattr(pe,'DIRECTORY_ENTRY_BASERELOC',[]):
  for entry in block.entries:
   if entry.type!=10:continue
   offset=pe.get_offset_from_rva(entry.rva)
   if offset+8>len(data):raise ValueError('Relocation outside file')
   value=struct.unpack_from('<Q',data,offset)[0]
   for key,t in tables.items():
    if pe.OPTIONAL_HEADER.ImageBase+t['rva']<=value<pe.OPTIONAL_HEADER.ImageBase+t['rva']+t['bytes']:
     absolute.append({'rva':entry.rva,'table':key,'kind':'relocated-address'})
 return {'ripReferences':refs,'absoluteReferences':absolute}

def derived_profile(raw:bytes,prior_report:Path|None)->tuple:
 if prior_report is None:raise ValueError('The supported 6901-row derived profile requires its prior rebind report')
 evidence=read(prior_report)
 expected_tables={'carrier':{'rva':0x46000,'bytes':6901*16,'count':6901},'exclusion':{'rva':0x60f60,'bytes':181*8,'count':181}}
 if evidence.get('schema')!='EldenNR.AffinityCarrierRebind.Report.v1' or evidence.get('status')!='PASS' or evidence.get('outputSha256')!=DERIVED_SHA256 or evidence.get('sourceSha256')!=DERIVED_PARENT_SHA256 or evidence.get('newTables')!=expected_tables or evidence.get('pureLookupRva')!=0x1150:raise ValueError('Stale or unsupported derived ABI evidence')
 pe=pefile.PE(data=raw)
 rows=evidence['carrierRules'];exclusions=[tuple(r) for r in evidence['exclusionRules']]
 if len(rows)!=6901 or [r['id'] for r in rows]!=sorted({r['id'] for r in rows}) or len(exclusions)!=181 or exclusions!=sorted(dict(exclusions).items()):raise ValueError('Invalid derived table inventory')
 for key,encoded in [('carrier',carrier_bytes(rows)),('exclusion',exclusion_bytes(exclusions))]:
  table=expected_tables[key]
  if pe.get_data(table['rva'],table['bytes'])!=encoded:raise ValueError('Derived table differs from authenticated evidence')
  section=next(s for s in pe.sections if s.VirtualAddress<=table['rva'] and table['rva']+table['bytes']<=s.VirtualAddress+s.Misc_VirtualSize)
  if section.Characteristics&(0x20000000|0x80000000):raise ValueError('Derived table must remain read-only non-executable data')
 # Independently reverse only the documented table Int32 changes and checksum.
 # An invented report cannot pass without reconstructing the exact pinned parent.
 reverse=bytearray(raw);table_offset=pe.get_offset_from_rva(0x46000);seen=set()
 for change in evidence['changes']:
  offset=change['offset']
  if offset in seen or not table_offset+8<=offset<table_offset+6901*16 or (offset-table_offset)%16!=8:raise ValueError('Invalid prior rebind field offset')
  seen.add(offset);row=rows[(offset-table_offset)//16]
  if row['id']!=change['id'] or row['weapon']!=change['root'] or row['table']!=change['after']:raise ValueError('Prior rebind change identity differs')
  struct.pack_into('<i',reverse,offset,change['before'])
 checksum=pe.OPTIONAL_HEADER.get_field_absolute_offset('CheckSum')
 struct.pack_into('<I',reverse,checksum,pefile.PE(data=bytes(reverse)).generate_checksum())
 if sha(reverse)!=DERIVED_PARENT_SHA256:raise ValueError('Prior rebind evidence does not reconstruct the pinned accepted parent')
 for section in pe.sections:
  if section.Characteristics&0x20000000:
   a=section.PointerToRawData;b=a+section.SizeOfRawData
   if raw[a:b]!=reverse[a:b]:raise ValueError('Derived executable code differs from its pinned parent')
 references=[('carrier-begin-search',0x1153,'4c8d1da64e0400','carrier','begin'),('exclusion-begin-resolver',9068,'4c8d2dedeb0500','exclusion','begin')]
 bounds=[(label,rva,('41b9f51a0000' if rva==0x115c else '483df51a0000' if rva==0x119a else preimage),key) for label,rva,preimage,key in BOUNDS]
 return rows,exclusions,expected_tables,references,bounds

def union_6923_profile(raw:bytes,parent_module:Path|None)->tuple:
 """Admit the shipped 6923-row union only by exact accepted-parent inversion.

 The selected current image was inspected independently at its two resolver
 callers and actual leaf lookup. A hash change alone never admits new code:
 every retained byte must invert to the accepted 6901-row parent, with only
 the same eight typed table operands and five PE metadata edits allowed.
 """
 if parent_module is None:raise ValueError('The 6923-row union requires its exact accepted parent module')
 parent=parent_module.read_bytes()
 if sha(raw)!=UNION_6923_SHA256 or sha(parent)!=DERIVED_SHA256:raise ValueError('Union or accepted parent identity differs')
 pe=pefile.PE(data=raw);pp=pefile.PE(data=parent)
 if len(pe.sections)!=len(pp.sections)+1:raise ValueError('Union must append exactly one data section')
 section=pe.sections[-1]
 if section.Name.rstrip(b'\0')!=b'.nrctab' or section.Characteristics!=0x40000040:raise ValueError('Union section must be read-only non-executable data')
 if section.PointerToRawData<len(parent) or len(raw)!=section.PointerToRawData+section.SizeOfRawData or any(raw[len(parent):section.PointerToRawData]):raise ValueError('Union file extent or inter-section padding differs')
 reverse=bytearray(raw[:len(parent)]);allowed=[];references=[];bounds=[];starts={};counts={}
 md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64);md.detail=True
 def restore(offset,size,label):
  if offset<0 or offset+size>len(parent):raise ValueError('Parent inverse edit outside retained file')
  if any(set(range(offset,offset+size))&set(range(o,o+n)) for o,n,_ in allowed):raise ValueError('Overlapping parent inverse edits')
  reverse[offset:offset+size]=parent[offset:offset+size];allowed.append((offset,size,label))
 for label,rva,_,key,edge in REFERENCES:
  off=pe.get_offset_from_rva(rva);poff=pp.get_offset_from_rva(rva)
  if off!=poff:raise ValueError('Retained instruction mapping changed')
  a=next(md.disasm(raw[off:off+15],rva));b=next(md.disasm(parent[off:off+15],rva))
  if a.mnemonic!='lea' or a.size!=b.size or a.disp_size!=4 or b.disp_size!=4 or a.disp_offset!=b.disp_offset:raise ValueError('Union LEA ABI differs')
  masked=bytearray(a.bytes);masked[a.disp_offset:a.disp_offset+4]=b.bytes[b.disp_offset:b.disp_offset+4]
  if masked!=b.bytes:raise ValueError('Union changed a non-address instruction field')
  starts[key]=rva+a.size+a.disp;references.append((label,rva,a.bytes.hex(),key,edge));restore(off+a.disp_offset,4,label)
 for label,rva,_,key in BOUNDS:
  off=pe.get_offset_from_rva(rva)
  if off!=pp.get_offset_from_rva(rva):raise ValueError('Retained count instruction mapping changed')
  a=next(md.disasm(raw[off:off+15],rva));b=next(md.disasm(parent[off:off+15],rva))
  if a.size!=b.size or a.imm_size!=4 or b.imm_size!=4 or a.imm_offset!=b.imm_offset:raise ValueError('Union count ABI differs')
  masked=bytearray(a.bytes);masked[a.imm_offset:a.imm_offset+4]=b.bytes[b.imm_offset:b.imm_offset+4]
  if masked!=b.bytes:raise ValueError('Union changed a non-count instruction field')
  count=a.operands[-1].imm
  if key in counts and counts[key]!=count:raise ValueError('Union count consumers disagree')
  counts[key]=count;bounds.append((label,rva,a.bytes.hex(),key));restore(off+a.imm_offset,4,label)
 if starts.get('carrier')!=0x62000 or counts.get('carrier')!=6923 or counts.get('exclusion')!=183:raise ValueError('Shipped union table identity differs')
 for obj,field in [(pe.FILE_HEADER,'NumberOfSections'),(pe.OPTIONAL_HEADER,'SizeOfImage'),(pe.OPTIONAL_HEADER,'SizeOfInitializedData'),(pe.OPTIONAL_HEADER,'CheckSum')]:
  restore(obj.get_field_absolute_offset(field),2 if field=='NumberOfSections' else 4,'PE/'+field)
 header=section.get_file_offset()
 if any(parent[header:header+40]):raise ValueError('Accepted parent had no spare section header')
 restore(header,40,'PE/new-readonly-data-section')
 if bytes(reverse)!=parent:raise ValueError('Union has retained changes outside typed table operands and PE metadata')
 tables={k:{'rva':starts[k],'count':counts[k],'bytes':counts[k]*(16 if k=='carrier' else 8)} for k in starts}
 expected_exclusion=tables['carrier']['rva']+align(tables['carrier']['bytes'],16)+16
 if tables['carrier']['rva']!=section.VirtualAddress or tables['exclusion']['rva']!=expected_exclusion or section.Misc_VirtualSize!=expected_exclusion-section.VirtualAddress+tables['exclusion']['bytes']:raise ValueError('Union table packing differs')
 if any(pe.get_data(tables['carrier']['rva']+tables['carrier']['bytes'],expected_exclusion-tables['carrier']['rva']-tables['carrier']['bytes'])):raise ValueError('Union table alignment padding differs')
 rows=[dict(zip(['id','weapon','table','profile','special'],struct.unpack('<iiiB?2x',pe.get_data(starts['carrier']+i*16,16)))) for i in range(counts['carrier'])]
 exclusions=[struct.unpack('<iI',pe.get_data(starts['exclusion']+i*8,8)) for i in range(counts['exclusion'])]
 if [r['id'] for r in rows]!=sorted({r['id'] for r in rows}) or any(not 0<=r['profile']<14 for r in rows) or exclusions!=sorted(dict(exclusions).items()):raise ValueError('Union typed tables are invalid')
 if pe.get_data(starts['carrier'],tables['carrier']['bytes'])!=carrier_bytes(rows) or pe.get_data(starts['exclusion'],tables['exclusion']['bytes'])!=exclusion_bytes(exclusions):raise ValueError('Union table padding or serialization differs')
 return rows,exclusions,tables,references,bounds

def build(source:Path,ledger:Path|None,exclusion_ledger:Path|None,plan_path:Path,output:Path,report:Path,prior_report:Path|None=None,parent_module:Path|None=None,prior_source:Path|None=None)->dict:
 raw=source.read_bytes()
 digest=sha(raw)
 if digest not in (SOURCE_SHA256,DERIVED_SHA256,UNION_6923_SHA256) and not all(x is not None for x in (prior_report,prior_source,parent_module)):
  raise ValueError('Unsupported NA15 module; authenticated derived source chain required')
 if source.resolve()==output.resolve() or output.exists():raise ValueError('Only a new separate output is allowed')
 pe=pefile.PE(data=raw);pe.parse_data_directories()
 if digest in (DERIVED_SHA256,UNION_6923_SHA256) or digest not in (SOURCE_SHA256,DERIVED_SHA256,UNION_6923_SHA256):
  if digest==UNION_6923_SHA256:
   old_carriers,old_exclusions,old,references,bounds=union_6923_profile(raw,parent_module)
  elif digest==DERIVED_SHA256:
   old_carriers,old_exclusions,old,references,bounds=derived_profile(raw,prior_report)
  else:
   old_carriers,old_exclusions,old,references,bounds=verified_n01_profile.profile(__import__(__name__),raw,prior_report,prior_source,parent_module)
  cb=carrier_bytes(old_carriers);eb=exclusion_bytes(old_exclusions)
  co=pe.get_offset_from_rva(old['carrier']['rva']);eo=pe.get_offset_from_rva(old['exclusion']['rva'])
 else:
  if ledger is None or exclusion_ledger is None:raise ValueError('Original supported profile requires both retained generation ledgers')
  d=read(ledger);old_carriers=sorted(d['rules'],key=lambda r:r['id'])
  old_exclusions=sorted((int(k),int(v)) for k,v in read(exclusion_ledger)['exclusions'].items() if v)
  if len(old_carriers)!=CARRIER_COUNT or len(old_exclusions)!=EXCLUSION_COUNT:raise ValueError('Wrong retained generation ledgers')
  cb=carrier_bytes(old_carriers);eb=exclusion_bytes(old_exclusions);co=unique_offset(raw,cb,'carrier');eo=unique_offset(raw,eb,'exclusion')
  old={'carrier':{'rva':pe.get_rva_from_offset(co),'bytes':len(cb),'count':CARRIER_COUNT},'exclusion':{'rva':pe.get_rva_from_offset(eo),'bytes':len(eb),'count':EXCLUSION_COUNT}}
  references,bounds=REFERENCES,BOUNDS
 if pe.FILE_HEADER.Machine!=0x8664 or pe.OPTIONAL_HEADER.Magic!=0x20b:raise ValueError('Not the retained x64 PE32+ module')
 if pe.OPTIONAL_HEADER.DATA_DIRECTORY[4].Size:raise ValueError('Signed modules require a separate supported signing workflow')
 boundary_before=verify_boundary_objects(pe,raw)
 scanned=scan_references(pe,raw,old)
 if scanned['absoluteReferences']:raise ValueError('Unaccounted absolute table consumer')
 for key in old:
  actual={(x['rva'],x['relativeOffset']) for x in scanned['ripReferences'][key]}
  expected={(rva,0 if edge=='begin' else old[key]['bytes']) for _,rva,_,kind,edge in references if kind==key}
  if actual!=expected:raise ValueError(('Unaccounted compiled table consumers',key,actual,expected))
 plan=read(plan_path)
 if plan.get('schema')!='EldenNR.AffinityTableExtension.v1':raise ValueError('Unsupported change-plan schema')
 if digest!=SOURCE_SHA256 and plan.get('sourceSha256')!=digest:raise ValueError('Derived extension plan must pin the actual source identity')
 allowed=set(plan['weaponScope']);rows={r['id']:dict(r) for r in old_carriers};ex=dict(old_exclusions);changes=[]
 for update in plan.get('updates',[]):
  rid=update['id'];before=rows.get(rid)
  if before is None:raise ValueError('Update requires an existing carrier rule')
  expected={k:before[k] for k in ['id','weapon','table','profile']}
  if expected!=update['before']:raise ValueError(('Carrier update preimage differs',rid))
  after=update['after']
  if set(after)!=set(expected) or after['id']!=rid or after['weapon']!=before['weapon'] or after['profile']!=before['profile'] or before['weapon'] not in allowed:raise ValueError('Existing rule update may only change its owned skill-table reference')
  if not isinstance(after['table'],int) or not -2**31<=after['table']<2**31:raise ValueError('Updated skill-table reference outside retained ABI')
  before.update(after);changes.append({'kind':'carrier-update','id':rid,'before':expected,'after':after})
 for update in plan.get('profileUpdates',[]):
  rid=update['id'];before=rows.get(rid)
  if before is None:raise ValueError('Profile update requires an existing carrier rule')
  expected={k:before[k] for k in ['id','weapon','table','profile']}
  if expected!=update['before']:raise ValueError(('Carrier profile preimage differs',rid))
  after=update['after']
  if set(after)!=set(expected) or any(after[k]!=expected[k] for k in ['id','weapon','table']) or before['weapon'] not in allowed:raise ValueError('Profile update may only change its owned affinity profile')
  if type(after['profile']) is not int or not 0<=after['profile']<14:raise ValueError('Updated affinity profile outside retained ABI')
  if before['profile']==after['profile']:raise ValueError('Profile update has no effective change')
  before.update(after);changes.append({'kind':'carrier-profile-update','id':rid,'before':expected,'after':after})
 for r in plan.get('additions',[]):
  if r['id'] in rows or r['weapon'] not in allowed or r.get('special',False):raise ValueError('New rule is occupied, outside scope or uses an undeclared special resolver')
  if not 0<=r['profile']<14 or not -2**31<=r['table']<2**31:raise ValueError('New rule field outside retained ABI')
  rows[r['id']]=dict(r);changes.append({'kind':'carrier-add','after':r})
 for u in plan.get('exclusions',[]):
  root=u['weapon'];before=ex.get(root,0)
  if root not in allowed or before!=u['before']:raise ValueError('Exclusion preimage or scope differs')
  value=u['after']
  if not isinstance(value,int) or not 0<=value<2**32:raise ValueError('Invalid exclusion bitmask')
  if value:ex[root]=value
  else:ex.pop(root,None)
  changes.append({'kind':'exclusion','weapon':root,'before':before,'after':value})
 profiles_before=profiles_after=None
 if plan.get('weightUpdates'):
  profiles_before,profiles_after,weight_changes=profile_weights(pe,raw,plan['weightUpdates']);changes+=weight_changes
 if not changes:raise ValueError('No declared table changes')
 new_carriers=sorted(rows.values(),key=lambda r:r['id']);new_exclusions=sorted(ex.items())
 if len({r['id'] for r in new_carriers})!=len(new_carriers):raise ValueError('Carrier IDs are not unique')
 nc=carrier_bytes(new_carriers);ne=exclusion_bytes(new_exclusions)
 # One new read-only data section. Retained data and code are not relocated.
 header_offset=pe.sections[-1].get_file_offset()+40
 if header_offset+40>pe.OPTIONAL_HEADER.SizeOfHeaders or any(raw[header_offset:header_offset+40]):raise ValueError('No verified spare PE section-header slot')
 va=align(max(s.VirtualAddress+max(s.Misc_VirtualSize,s.SizeOfRawData) for s in pe.sections),pe.OPTIONAL_HEADER.SectionAlignment)
 fo=align(len(raw),pe.OPTIONAL_HEADER.FileAlignment);exoff=align(len(nc),16)+16;payload=nc+b'\0'*(exoff-len(nc))+ne;rawsize=align(len(payload),pe.OPTIONAL_HEADER.FileAlignment)
 new={'carrier':{'rva':va,'bytes':len(nc),'count':len(new_carriers)},'exclusion':{'rva':va+exoff,'bytes':len(ne),'count':len(new_exclusions)}}
 data=bytearray(raw);edits=[]
 def put(off:int,value:bytes,label:str):
  before=bytes(data[off:off+len(value)]);data[off:off+len(value)]=value;edits.append({'offset':off,'bytes':len(value),'before':before.hex(),'after':value.hex(),'owner':label})
 section=struct.pack('<8sIIIIIIHHI',b'.nrctab\0',len(payload),va,rawsize,fo,0,0,0,0,0x40000040)
 put(header_offset,section,'PE/new-readonly-data-section')
 put(pe.FILE_HEADER.get_field_absolute_offset('NumberOfSections'),struct.pack('<H',pe.FILE_HEADER.NumberOfSections+1),'PE/NumberOfSections')
 put(pe.OPTIONAL_HEADER.get_field_absolute_offset('SizeOfImage'),struct.pack('<I',align(va+len(payload),pe.OPTIONAL_HEADER.SectionAlignment)),'PE/SizeOfImage')
 put(pe.OPTIONAL_HEADER.get_field_absolute_offset('SizeOfInitializedData'),struct.pack('<I',pe.OPTIONAL_HEADER.SizeOfInitializedData+rawsize),'PE/SizeOfInitializedData')
 for label,rva,before,key,edge in references:
  ins,off=instruction(pe,raw,rva,before)
  if ins.mnemonic!='lea' or ins.disp_size!=4:raise ValueError('Retained table consumer is not RIP-relative LEA')
  target=new[key]['rva']+(new[key]['bytes'] if edge=='end' else 0)
  delta=target-rva-ins.size
  if not -2**31<=delta<2**31:raise ValueError('New table beyond RIP-relative range')
  put(off+ins.disp_offset,struct.pack('<i',delta),label)
 for label,rva,before,key in bounds:
  ins,off=instruction(pe,raw,rva,before)
  if ins.imm_size!=4:raise ValueError('Retained bound has unexpected encoding')
  if ins.operands[-1].imm!=old[key]['count']:raise ValueError('Retained bound constant differs')
  put(off+ins.imm_offset,struct.pack('<I',new[key]['count']),label)
 if profiles_after is not None:
  base_off=pe.get_offset_from_rva(PROFILE_TABLE_RVA)
  for i,(a,b) in enumerate(zip(profiles_before,profiles_after)):
   if a!=b:put(base_off+i,bytes([b]),f'profile-{i//PROFILE_STRIDE}-weights')
 data.extend(b'\0'*(fo-len(data)));data.extend(payload);data.extend(b'\0'*(rawsize-len(payload)))
 # The checksum is structural metadata, not an Authenticode signature.
 checksum_offset=pe.OPTIONAL_HEADER.get_field_absolute_offset('CheckSum');tmp=pefile.PE(data=bytes(data));put(checksum_offset,struct.pack('<I',tmp.generate_checksum()),'PE/CheckSum')
 allowed_offsets=set()
 for e in edits:allowed_offsets.update(range(e['offset'],e['offset']+e['bytes']))
 unexpected=[i for i,(a,b) in enumerate(zip(raw,data[:len(raw)])) if a!=b and i not in allowed_offsets]
 if unexpected:raise ValueError(('Undeclared retained-byte edit',unexpected[:8]))
 check=pefile.PE(data=bytes(data));check.parse_data_directories()
 for key,table in new.items():
  expect=nc if key=='carrier' else ne
  if check.get_data(table['rva'],len(expect))!=expect:raise ValueError('Serialized table differs')
 after_refs=scan_references(check,bytes(data),new)
 for key in new:
  expected={(rva,0 if edge=='begin' else new[key]['bytes']) for _,rva,_,kind,edge in references if kind==key}
  actual={(x['rva'],x['relativeOffset']) for x in after_refs['ripReferences'][key]}
  if actual!=expected:raise ValueError('New serialized table references differ')
 # No old-table references may remain executable after the redirects.
 stale=scan_references(check,bytes(data),old)
 if stale['absoluteReferences'] or any(stale['ripReferences'].values()):raise ValueError('A stale compiled table consumer remains')
 if check.OPTIONAL_HEADER.AddressOfEntryPoint!=pe.OPTIONAL_HEADER.AddressOfEntryPoint:raise ValueError('Entrypoint changed')
 for index,(a,b) in enumerate(zip(pe.OPTIONAL_HEADER.DATA_DIRECTORY,check.OPTIONAL_HEADER.DATA_DIRECTORY)):
  if (a.VirtualAddress,a.Size)!=(b.VirtualAddress,b.Size):raise ValueError(('Loader directory changed',index))
 boundary_after=verify_boundary_objects(check,bytes(data))
 if boundary_after!=boundary_before:raise ValueError('Immutable startup/logging references changed')
 result={'immutableBoundaryObjectsPreserved':boundary_after,'schema':'EldenNR.AffinityTableExtension.Report.v1','status':'PASS','source':str(source),'sourceSha256':sha(raw),'output':str(output),'outputSha256':sha(data),'oldTables':old,'newTables':new,'changes':changes,'exactByteEdits':edits,'unchangedRetainedBytes':len(raw)-sum(raw[i]!=data[i] for i in allowed_offsets),'retainedTableBytesPreserved':data[co:co+len(cb)]==cb and data[eo:eo+len(eb)]==eb,'originalHookAndPersistenceCodePreserved':True,'allCompiledTableConsumersAccountedFor':True,'carrierRules':new_carriers,'exclusionRules':new_exclusions,'pureLookupRva':0x1150,'gameplayAccepted':False}
 if profiles_after is not None:
  if check.get_data(PROFILE_TABLE_RVA,len(profiles_after))!=profiles_after:raise ValueError('Serialized profile weights differ')
  result['profileWeights']={str(p):[list(e) for e in zip(profiles_after[p*PROFILE_STRIDE+3:p*PROFILE_STRIDE+3+2*profiles_after[p*PROFILE_STRIDE+2]:2],profiles_after[p*PROFILE_STRIDE+4:p*PROFILE_STRIDE+4+2*profiles_after[p*PROFILE_STRIDE+2]:2])] for p in sorted({c['profile'] for c in changes if c['kind']=='profile-weight'})}
 if digest==UNION_6923_SHA256:result['sourceParentProof']={'parentModule':str(parent_module),'parentSha256':DERIVED_SHA256,'scope':'EXACT_RETAINED_FILE_INVERSE; eight typed operands and five PE metadata records only'}
 if digest not in (SOURCE_SHA256,DERIVED_SHA256,UNION_6923_SHA256):result['sourceParentProof']={'priorReport':str(prior_report),'priorReportSha256':sha(prior_report.read_bytes()),'priorSource':str(prior_source),'priorSourceSha256':UNION_6923_SHA256,'parentModule':str(parent_module),'parentSha256':DERIVED_SHA256,'scope':'EXACT_N01_RECEIPT_REVERSE_TO_UNION; union reverse to accepted parent; all executable and typed table consumers checked'}
 output.parent.mkdir(parents=True,exist_ok=True);temp=output.with_suffix(output.suffix+'.tmp');temp.write_bytes(data)
 if temp.read_bytes()!=data:raise ValueError('File readback differs')
 temp.replace(output)
 report.parent.mkdir(parents=True,exist_ok=True);report.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
 if source.read_bytes()!=raw:raise ValueError('Source module changed during build')
 return result

def main()->None:
 p=argparse.ArgumentParser(description=__doc__)
 for name in ['source','plan','output','report']:p.add_argument('--'+name,type=Path,required=True)
 for name in ['ledger','exclusion-ledger','prior-report','parent-module','prior-source']:p.add_argument('--'+name,type=Path)
 a=p.parse_args();r=build(a.source,a.ledger,a.exclusion_ledger,a.plan,a.output,a.report,a.prior_report,a.parent_module,a.prior_source)
 print(json.dumps({k:r[k] for k in ['status','output','outputSha256','oldTables','newTables','originalHookAndPersistenceCodePreserved']},ensure_ascii=False))
if __name__=='__main__':main()
