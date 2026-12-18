"""Generate exact native departure guards, including loader-relocated pointers.
The executable is a read-only SHA-pinned local game MOD input. No game is run.
Existing exclusive-marker sites are reused and directly checked, not rescanned.
"""
from pathlib import Path
import argparse, hashlib, json, struct
import pefile
SHA='9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
def main():
 p=argparse.ArgumentParser();p.add_argument('--game',type=Path,required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--headers',type=Path,required=True);p.add_argument('--reuse-contract',type=Path);a=p.parse_args()
 raw=a.game.read_bytes();assert hashlib.sha256(raw).hexdigest()==SHA,'Pinned executable changed'
 pe=pefile.PE(data=raw,fast_load=True);base=pe.OPTIONAL_HEADER.ImageBase
 pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_BASERELOC']])
 points=dict(update=0x9E81D0,accepted=0x9EB2B0,canDepart=0x9E8D20,toggle=0x9EC200,selectionChanged=0x9EF0D0,confirm=0x9EB570,cancel=0x9EB530)
 guards=[dict(name=n,rva=r,bytes=pe.get_data(r,16 if n=='cancel' else 32).hex()) for n,r in points.items()]
 guards += [dict(name='confirm_dispatch_0_2',rva=0x9EB586,bytes=pe.get_data(0x9EB586,64).hex()),dict(name='confirm_dispatch_3',rva=0x9EB5C6,bytes=pe.get_data(0x9EB5C6,13).hex())]
 assert pe.get_data(0x9EB2E7,4)==bytes.fromhex('8378fc64'),'Deep Night ID100 branch changed'
 assert pe.get_data(0x9EB2ED,1)==b'\xe8' and 0x9EB2F2+struct.unpack('<i',pe.get_data(0x9EB2EE,4))[0]==0x8DEA60
 for pc,target in [(0x9EB363,0xB67190),(0x9EB57D,0x9E8D20)]:
  v=pe.get_data(pc,5);assert v[0]==0xe8 and pc+5+struct.unpack_from('<i',v,1)[0]==target
  guards.append(dict(name='call_'+hex(pc),rva=pc,bytes=v.hex()))
 for vt,index,target in [(0x2C5E948,2,0x9EB2B0),(0x2C5E408,15,0x9E81D0),(0x2C5E600,2,0x9EB570)]:
  assert struct.unpack('<Q',pe.get_data(vt+index*8,8))[0]==base+target
 relocated=[]
 for block in pe.DIRECTORY_ENTRY_BASERELOC:
  for entry in block.entries:
   if not entry.type: continue
   overlap=[g for g in guards if entry.rva<g['rva']+len(bytes.fromhex(g['bytes'])) and entry.rva+8>g['rva']]
   if not overlap: continue
   assert entry.type==pefile.RELOCATION_TYPE['IMAGE_REL_BASED_DIR64'],'Unexpected code relocation'
   assert all(g['rva']<=entry.rva and entry.rva+8<=g['rva']+len(bytes.fromhex(g['bytes'])) for g in overlap),'Partial pointer span'
   value=struct.unpack('<Q',pe.get_data(entry.rva,8))[0];assert base<=value<base+pe.OPTIONAL_HEADER.SizeOfImage
   relocated.append(dict(rva=entry.rva,targetRva=value-base,type='IMAGE_REL_BASED_DIR64'))
 assert relocated==[dict(rva=0x9EB595,targetRva=0x593C40,type='IMAGE_REL_BASED_DIR64')]
 a.headers.mkdir(parents=True,exist_ok=True);a.out.mkdir(parents=True,exist_ok=True)
 lines=['// Generated from SHA-pinned PE and relocation directory; no wildcard guards.','#pragma once','#include "native_menu_contract.h"','namespace abyss_departure_contract {',f'inline constexpr char gameSha256[]="{SHA}";',f'inline constexpr std::uint64_t preferredImageBase=0x{base:X}ull;']
 lines += [f'inline constexpr std::uint32_t {n}Rva=0x{v:X};' for n,v in points.items()]
 lines += ['inline constexpr std::uint32_t acceptedVtableRva=0x2C5E948,confirmVtableRva=0x2C5E600;','struct ImagePointer {std::uint32_t rva,targetRva;};','inline constexpr ImagePointer relocatedPointers[]={']
 lines += [f'{{0x{v["rva"]:X}u,0x{v["targetRva"]:X}u}},' for v in relocated]
 lines += ['};','inline constexpr abyss_menu_contract::Signature signatures[]={']
 lines += ['{'+str(g['rva'])+'u,'+str(len(bytes.fromhex(g['bytes'])))+'u,{'+','.join('0x'+g['bytes'][i:i+2] for i in range(0,len(g['bytes']),2))+'}},' for g in guards]
 lines += ['};','}'];(a.headers/'native_departure_contract.h').write_text('\n'.join(lines)+'\n',encoding='utf-8')
 expected={0x572C10:[0x57076b,0x570b98,0x572d1d,0x5754e3,0x577b74,0x577e94,0x5781aa,0x57ce7f,0x57cefc,0x57d05d,0x5804af,0x5805c0,0x5806e1,0x580802,0x5809ff,0x582fb1,0x5835f5],0x572220:[0x578ddc,0x578e13,0x578e4c,0x578e83,0x578ebc,0x57ce8b,0x57cf08,0x57d071,0x5804bb,0x5805cc,0x5806ed,0x58080e,0x580a0b]}
 prior=json.loads(a.reuse_contract.read_text(encoding='utf-8-sig')) if a.reuse_contract else None
 if prior: assert prior['gameSha256']==SHA
 sites={}
 for target,wanted in expected.items():
  current=[]
  for pc in wanted:
   v=pe.get_data(pc,5);assert v[0]==0xe8 and pc+5+struct.unpack_from('<i',v,1)[0]==target
   current.append(dict(rva=pc,bytes=v.hex()))
  if prior: assert current==prior['predicateSites' if target==0x572C10 else 'rendererSites']
  sites[target]=current
 if not prior:
  lines=['// All pinned direct predicate and renderer calls, exact exclusive-marker filtering.','#pragma once','#include <array>','#include <cstdint>','namespace abyss_red_v11 {','struct Site {std::uint32_t rva; std::array<std::uint8_t,5> bytes;};']
  for target,name in [(0x572C10,'predicate'),(0x572220,'renderer')]:
   lines += [f'inline constexpr Site {name}[]={{']
   lines += ['{'+str(g['rva'])+'u,{'+','.join('0x'+g['bytes'][i:i+2] for i in range(0,10,2))+'}},' for g in sites[target]]
   lines += ['};']
  lines += ['}'];(a.headers/'abyss_red_v11_contract.h').write_text('\n'.join(lines)+'\n',encoding='utf-8')
 report=dict(status='PINNED_STATIC_CONTRACT',gameSha256=SHA,gameExecuted=False,points=points,guards=guards,nativeIdentity=100,nativeDepth=5,acceptedFunctorVtable=0x2C5E948,confirmVtableRva=0x2C5E600,predicateSites=sites[0x572C10],rendererSites=sites[0x572220],setterHookAdded=False,preferredImageBase=base,relocatedPointers=relocated,exactRelocatedBytesChecked=True,markerEvidenceReused=bool(prior))
 (a.out/'v11-native-contract.json').write_text(json.dumps(report,indent=2),encoding='utf-8');print('PINNED_RELOCATION_CONTRACT',len(guards),'guards',len(relocated),'exact pointers; no game execution')
if __name__=='__main__':main()
