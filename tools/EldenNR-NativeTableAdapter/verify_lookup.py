"""Exercise only the version-bound leaf lookup in an inert DLL mapping.
The Windows loader is explicitly told not to run DllMain or resolve imports.
No game process is opened, launched, hooked or modified.
"""
from __future__ import annotations
import argparse,ctypes,hashlib,json,struct,sys
from pathlib import Path
import capstone,pefile


def verify(dll:Path,report:dict)->dict:
 raw=dll.read_bytes();expected=report['outputSha256']
 if hashlib.sha256(raw).hexdigest()!=expected:raise ValueError('Module hash does not match the completed table build')
 pe=pefile.PE(data=raw);start=report['pureLookupRva'];end=0x11b1
 if start!=0x1150:raise ValueError('Unsupported pure-function entry')
 md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64);md.detail=True
 ins=list(md.disasm(pe.get_data(start,end-start),start))
 if not ins or ins[-1].mnemonic!='ret' or ins[-1].address+ins[-1].size!=end:raise ValueError('Leaf function boundary differs')
 if any(i.mnemonic in ['call','syscall','int','int3','push','pop'] for i in ins):raise ValueError('Lookup is not the expected call-free leaf')
 for i in ins:
  if i.mnemonic.startswith('j'):
   if len(i.operands)!=1 or i.operands[0].type!=capstone.x86.X86_OP_IMM or not start<=i.operands[0].imm<end:raise ValueError('Lookup branch escapes its checked byte range')
 k32=ctypes.WinDLL('kernel32',use_last_error=True)
 k32.LoadLibraryExW.argtypes=[ctypes.c_wchar_p,ctypes.c_void_p,ctypes.c_uint32];k32.LoadLibraryExW.restype=ctypes.c_void_p
 k32.FreeLibrary.argtypes=[ctypes.c_void_p];k32.FreeLibrary.restype=ctypes.c_int
 base=k32.LoadLibraryExW(str(dll.resolve()),None,1) # DONT_RESOLVE_DLL_REFERENCES
 if not base:raise ctypes.WinError(ctypes.get_last_error())
 passed=0
 try:
  function=ctypes.WINFUNCTYPE(ctypes.c_void_p,ctypes.c_int32)(base+start)
  rows=report['carrierRules'];table=base+report['newTables']['carrier']['rva'];ids={r['id'] for r in rows}
  for index,row in enumerate(rows):
   result=function(row['id']);want=table+index*16
   if result!=want:raise AssertionError(('native pointer mismatch',row['id'],result,want))
   actual=ctypes.string_at(result,16);expected=struct.pack('<iiiB?2x',row['id'],row['weapon'],row['table'],row['profile'],row.get('special',False))
   if actual!=expected:raise AssertionError(('native rule data mismatch',row['id']))
   passed+=1
  probes={-2147483648,-1,0,2147483647,min(ids)-1,max(ids)+1}
  for rid in ids:probes.update([rid-1,rid+1])
  probes={p for p in probes if p not in ids and -2147483648<=p<=2147483647}
  for rid in probes:
   if function(rid):raise AssertionError(('unexpected rule for absent carrier',rid))
  return {'status':'PASS','moduleSha256':hashlib.sha256(raw).hexdigest(),'allExistingAndAddedRuleLookups':passed,'absentCarrierLookups':len(probes),'loaderFlags':'DONT_RESOLVE_DLL_REFERENCES','dllMainExecuted':False,'gameProcessAccessed':False,'scope':'ACTUAL_COMPILED_LEAF_LOOKUP_AND_TYPED_DATA; NOT_GAMEPLAY'}
 finally:
  if not k32.FreeLibrary(base):raise ctypes.WinError(ctypes.get_last_error())

if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--dll',type=Path,required=True);p.add_argument('--build-report',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
 r=verify(a.dll,json.loads(a.build_report.read_text('utf-8-sig')));a.report.parent.mkdir(parents=True,exist_ok=True);a.report.write_text(json.dumps(r,indent=2)+'\n',encoding='utf8');print(json.dumps(r))
