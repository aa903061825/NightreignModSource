"""Exact, data-only carrier-table rebinding for the verified Colossal22 NA15 DLL.
Does not change lookup, generation, persistence, logging, hooks or version checks.
Only the proved derived e50c... module is supported; no in-place writes.
"""
from __future__ import annotations
import argparse,copy,hashlib,json,struct
from pathlib import Path
import pefile
from extend_affinity import carrier_bytes,verify_boundary_objects

SUPPORTED_SHA256='e50c49314b5f02127ddc75289f9d7c50f568129115138aab47e62da867af9108'
CARRIER_RVA=0x46000
CARRIER_COUNT=6901

def read(p:Path):return json.loads(p.read_text('utf-8-sig'))
def sha(raw:bytes)->str:return hashlib.sha256(raw).hexdigest()
def cells(row:dict)->dict:return {c['internalName']:c['value'] for c in row['cells']}
def build(source:Path,prior_report:Path,plan_path:Path,param_dir:Path,output:Path,report:Path)->dict:
 raw=source.read_bytes();digest=sha(raw)
 if digest!=SUPPORTED_SHA256:raise ValueError('Unsupported current module identity')
 if source.resolve()==output.resolve() or output.exists():raise ValueError('A new separate output is required')
 old=read(prior_report);plan=read(plan_path)
 if old.get('outputSha256')!=digest or plan.get('sourceSha256')!=digest:raise ValueError('Stale build evidence or plan source')
 if plan.get('schema')!='EldenNR.AffinityCarrierRebind.v1':raise ValueError('Unsupported rebind schema')
 if old.get('pureLookupRva')!=0x1150 or old['newTables']['carrier']!={'rva':CARRIER_RVA,'bytes':16*CARRIER_COUNT,'count':CARRIER_COUNT}:raise ValueError('Unexpected derived module table ABI')
 rows=copy.deepcopy(old['carrierRules'])
 if len(rows)!=CARRIER_COUNT or [r['id'] for r in rows]!=sorted({r['id'] for r in rows}):raise ValueError('Invalid current carrier inventory')
 pe=pefile.PE(data=raw)
 if pe.FILE_HEADER.Machine!=0x8664 or pe.OPTIONAL_HEADER.Magic!=0x20b or pe.OPTIONAL_HEADER.DATA_DIRECTORY[4].Size:raise ValueError('Unsupported PE machine, format or signing')
 table_offset=pe.get_offset_from_rva(CARRIER_RVA);expected=carrier_bytes(rows)
 if raw[table_offset:table_offset+len(expected)]!=expected:raise ValueError('Current serialized carrier table differs from accepted evidence')
 section=next(s for s in pe.sections if s.VirtualAddress<=CARRIER_RVA<s.VirtualAddress+max(s.Misc_VirtualSize,s.SizeOfRawData))
 if section.Characteristics & (0x20000000|0x80000000):raise ValueError('Carrier table must remain read-only non-executable data')
 boundaries=verify_boundary_objects(pe,raw)
 params={}
 for table in ['EquipParamWeapon','EquipParamCustomWeapon','SwordArtsTableParam','SwordArtsParam']:
  doc=read(param_dir/(table+'.json'))
  if doc['regulationSha256'].lower()!=plan['regulationSha256'].lower():raise ValueError('Mixed or stale regulation exports')
  params[table]=doc['rows']
 weapons={r['id']:cells(r) for r in params['EquipParamWeapon']};customs={r['id']:cells(r) for r in params['EquipParamCustomWeapon']};arts={r['id']:cells(r) for r in params['SwordArtsParam']}
 fixed={x['weapon']:x for x in plan['fixedTables']};allowed=set(plan['weaponScope'])
 if set(fixed)!=allowed:raise ValueError('Fixed table contract does not cover exact root scope')
 for root,f in fixed.items():
  if root not in weapons or weapons[root]['swordArtsParamId']!=f['art'] or f['art'] not in arts:raise ValueError('Signature art is not the current weapon default')
  selected=[cells(r) for r in params['SwordArtsTableParam'] if r['id']==f['table'] and cells(r)['chanceWeight']>0]
  if not selected or {x['swordArtsId'] for x in selected}!={f['art']}:raise ValueError('Target table is not an exclusive current signature table')
 indices={r['id']:i for i,r in enumerate(rows)};seen=set();changes=[];out=bytearray(raw);allowed_offsets=set()
 for update in plan['updates']:
  rid=update['id']
  if rid in seen or rid not in indices:raise ValueError('Duplicate or unknown carrier')
  seen.add(rid);index=indices[rid];before=rows[index]
  if before!=update['expected'] or before['weapon'] not in allowed:raise ValueError('Stale or foreign carrier update')
  if update['table']!=fixed[before['weapon']]['table']:raise ValueError('Update differs from exclusive table contract')
  if rid not in customs:raise ValueError('Carrier missing from current regulation')
  c=customs[rid]
  if c['swordArtsTableId']!=before['table'] or c['targetWeaponId']!=before['weapon']:raise ValueError('Native carrier binding differs from actual current regulation')
  if before['table']==update['table']:raise ValueError('No-op update is not an edit')
  off=table_offset+16*index+8;encoded=struct.pack('<i',update['table']);out[off:off+4]=encoded;allowed_offsets.update(range(off,off+4));rows[index]['table']=update['table'];changes.append({'id':rid,'root':before['weapon'],'offset':off,'before':update['expected']['table'],'after':update['table']})
 if not changes:raise ValueError('Empty edit set')
 checksum_offset=pe.OPTIONAL_HEADER.get_field_absolute_offset('CheckSum');updated=pefile.PE(data=bytes(out));struct.pack_into('<I',out,checksum_offset,updated.generate_checksum());allowed_offsets.update(range(checksum_offset,checksum_offset+4))
 diffs=[i for i,(a,b) in enumerate(zip(raw,out)) if a!=b]
 if len(out)!=len(raw) or any(i not in allowed_offsets for i in diffs):raise ValueError('Write escaped the declared data fields')
 final=bytes(out);after_pe=pefile.PE(data=final)
 if after_pe.get_data(CARRIER_RVA,len(expected))!=carrier_bytes(rows):raise ValueError('Rebound table readback mismatch')
 if verify_boundary_objects(after_pe,final)!=boundaries:raise ValueError('Protected startup/logger object changed')
 for s in pe.sections:
  if s.Characteristics&0x20000000:
   at=s.PointerToRawData
   if raw[at:at+s.SizeOfRawData]!=final[at:at+s.SizeOfRawData]:raise ValueError('Executable section changed')
 result=copy.deepcopy(old);result.update(schema='EldenNR.AffinityCarrierRebind.Report.v1',status='PASS',source=str(source),sourceSha256=digest,output=str(output),outputSha256=sha(final),carrierRules=rows,changes=changes,scope='EXACT_EXISTING_CARRIER_SKILL_TABLE_DATA_ONLY',changedBytes=len(diffs),allExecutableSectionsByteIdentical=True,allUnownedDataByteIdentical=True,protectedBoundaryObjects=boundaries,noGameplayValidation=True)
 output.parent.mkdir(parents=True,exist_ok=True);output.write_bytes(final)
 if output.read_bytes()!=final:raise ValueError('Physical output readback differs')
 report.parent.mkdir(parents=True,exist_ok=True);report.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n','utf8');return result

if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__)
 for key in ['source','prior-report','plan','param-dir','output','report']:p.add_argument('--'+key,type=Path,required=True)
 a=p.parse_args();r=build(a.source,a.prior_report,a.plan,a.param_dir,a.output,a.report);print(json.dumps({k:r[k] for k in ['status','outputSha256','changedBytes','allExecutableSectionsByteIdentical','scope']}))
