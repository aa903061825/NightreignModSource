"""Pin the observed native carry/constructor/slot ABI to an exact local PE.
Reads fixed, evidence-backed functions only; no process launch or binary patch.
"""
from pathlib import Path
import argparse,json,sys,hashlib
ROOT=Path(__file__).resolve().parents[1]
from pe_evidence import Image
EXPECTED='9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
FUNCTIONS={'carry':0x673af0,'add':0x1f05f0,'packed':0x1f2340,'quantity':0x1f2530,
 'entryCount':0x1f5a60,'remove':0x1f2b60,'emptyUsable':0x1f2540,
 'equipUsable':0x1f3960,'equipAccessory':0x1f3430,'slotIndex':0x1f2130,
 'accessoryCapacity':0x1f1ba0}
def main():
 a=argparse.ArgumentParser();a.add_argument('--game',type=Path,required=True);a.add_argument('--header',type=Path,required=True);a.add_argument('--report',type=Path,required=True);v=a.parse_args()
 im=Image(v.game);identity=im.identity()
 if identity['sha256']!=EXPECTED:raise ValueError('Unsupported game SHA256; inspect the changed ABI before updating')
 lines=['// Generated from exact local game and opening/caller evidence.','#pragma once','#include <array>','#include <cstdint>','namespace abyss_opening_contract {',f'inline constexpr char gameSha256[]="{EXPECTED}";','inline constexpr std::uintptr_t carryCallerReturn=0x6700fc;']
 signatures=[]
 for name,rva in FUNCTIONS.items():
  b=im.read(rva,16);signatures.append({'name':name,'rva':rva,'bytes':b.hex(),'sha256':hashlib.sha256(b).hexdigest()});lines.append(f'inline constexpr std::uintptr_t {name}=0x{rva:x};')
 lines+=['struct Signature {std::uintptr_t rva;std::array<unsigned char,16> bytes;};','inline constexpr Signature signatures[]={']
 for s in signatures:lines.append('{0x%x,{%s}},'%(s['rva'],','.join('0x'+s['bytes'][i:i+2] for i in range(0,32,2))))
 lines+=['};','} // namespace abyss_opening_contract','']
 v.header.parent.mkdir(parents=True,exist_ok=True);v.header.write_text('\n'.join(lines),encoding='utf-8')
 v.report.parent.mkdir(parents=True,exist_ok=True);v.report.write_text(json.dumps({'status':'PASS','game':identity,'functions':signatures,'nativeCallerReturnRva':0x6700fc,'inventoryDataOffset':0x1d8,'actorDataOffset':0x5a0,'accessorySlots':[0x15,0x18],'usableSlots':[0x20,0x31],'forbiddenCoreQuantityHookRva':0x5e79f0,'gameLaunched':False,'executableWritten':False},indent=2),encoding='utf-8')
 print('OPENING_CONTRACT_PASS functions='+str(len(signatures)))
if __name__=='__main__':main()
