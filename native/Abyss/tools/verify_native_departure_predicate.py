"""Offline ABI regression of a pinned local game's readiness predicate.
Reads the user's executable as a file. Copies only the predicate's basic blocks
into this Python process's private pages; party services are inert Boolean mocks.
Does not load/launch/patch the game, attach to a process, or use the network.
"""
from __future__ import annotations
import argparse,ctypes as C,hashlib,itertools,json,struct
from pathlib import Path
import pefile
SHA='9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
def main():
 ap=argparse.ArgumentParser();ap.add_argument('--game',type=Path,required=True);ap.add_argument('--report',type=Path,required=True);args=ap.parse_args()
 raw=args.game.read_bytes();assert hashlib.sha256(raw).hexdigest()==SHA,'Unknown game image'
 pe=pefile.PE(data=raw,fast_load=True)
 k=C.WinDLL('kernel32',use_last_error=True)
 k.VirtualAlloc.argtypes=[C.c_void_p,C.c_size_t,C.c_uint32,C.c_uint32];k.VirtualAlloc.restype=C.c_void_p
 k.VirtualFree.argtypes=[C.c_void_p,C.c_size_t,C.c_uint32];k.VirtualFree.restype=C.c_int
 k.VirtualProtect.argtypes=[C.c_void_p,C.c_size_t,C.c_uint32,C.POINTER(C.c_uint32)];k.VirtualProtect.restype=C.c_int
 k.FlushInstructionCache.argtypes=[C.c_void_p,C.c_void_p,C.c_size_t];k.FlushInstructionCache.restype=C.c_int
 image=k.VirtualAlloc(None,0x4000000,0x2000,1);assert image,'Private reserve failed'
 pages=set();checks=[]
 def page(at):
  off=at&~4095
  if off not in pages:
   assert k.VirtualAlloc(image+off,4096,0x1000,4)==image+off,'Private page commit failed';pages.add(off)
 def write(rva,data,executable=False):
  for at in range(rva&~4095,(rva+len(data)+4095)&~4095,4096):page(at)
  old=C.c_uint32()
  assert k.VirtualProtect(image+(rva&~4095),4096,4,C.byref(old))
  C.memmove(image+rva,data,len(data))
  if executable:
   assert k.VirtualProtect(image+(rva&~4095),4096,0x20,C.byref(old))
   assert k.FlushInstructionCache(C.c_void_p(-1),image+rva,len(data))
 try:
  for rva,size in [(0x9E8C80,0x180),(0xCA6B11,0x13),(0xF0D9A5,0xB)]:write(rva,pe.get_data(rva,size),True)
  global_rva=0x9E8D56+struct.unpack('<i',pe.get_data(0x9E8D52,4))[0]
  assert 0<global_rva<0x4000000
  dialog=C.create_string_buffer(0x2000);settings=C.create_string_buffer(0x200);network=C.create_string_buffer(0x100);service=C.create_string_buffer(0x100)
  struct.pack_into('<Q',dialog,0xFC0,C.addressof(settings));struct.pack_into('<Q',network,0x68,C.addressof(service));write(global_rva,struct.pack('<Q',C.addressof(network)))
  native=C.WINFUNCTYPE(C.c_ubyte,C.c_void_p)(image+0x9E8D20)
  for state,ready,busy,other,disabled in itertools.product([0,1,2,3,4],range(2),range(2),range(2),range(2)):
   struct.pack_into('<i',dialog,0x19C8,state);settings[0x1C6]=bytes([disabled])
   for at,value in [(0xB66F20,ready),(0xB66FC0,busy),(0xB66FF0,other)]:write(at,b'\xb8'+struct.pack('<I',value)+b'\xc3',True)
   observed=bool(native(C.addressof(dialog)))
   expected=not disabled and (state in (0,2) or state==1 and ready and not busy or state==3 and not busy and not other)
   assert observed==expected,(state,ready,busy,other,disabled,observed,expected)
   checks.append(dict(state=state,ready=ready,busy=busy,other=other,disabled=disabled,allowed=observed))
  # Copy only the registered confirm entry. Branch destinations below are
  # inert marker returns; this does not emulate or claim a network connection.
  write(0x9EB570,pe.get_data(0x9EB570,0x97),True)
  for site,marker in [(0x9EE750,11),(0x9ED090,12),(0x9ECC50,13),(0x870290,90)]:
   write(site,b'\xb8'+struct.pack('<I',marker)+b'\xc3',True)
  # State zero jumps before the dispatcher's stack epilogue; the inert
  # destination performs that epilogue, matching the retained native thunk.
  write(0x5E9294,b'\x48\x83\xc4\x40\x5b\xb8'+struct.pack('<I',10)+b'\xc3',True)
  closure=C.create_string_buffer(16);struct.pack_into('<Q',closure,8,C.addressof(dialog))
  dispatch=C.WINFUNCTYPE(C.c_uint32,C.c_void_p)(image+0x9EB570);dispatch_cases=[]
  for state,allowed in itertools.product(range(4),range(2)):
   struct.pack_into('<i',dialog,0x19C8,state)
   write(0x9E8D20,b'\xb8'+struct.pack('<I',allowed)+b'\xc3',True)
   observed=dispatch(C.addressof(closure));expected=state+10 if allowed else 90
   assert observed==expected,(state,allowed,observed,expected)
   dispatch_cases.append(dict(state=state,allowed=allowed,observedBranch=observed))
  report=dict(status='PASS',checks=len(checks)+len(dispatch_cases),nativeConfirmDispatcherRva='9EB570',actualPinnedConfirmDispatcherExecuted=True,nativePartyBodiesMocked=True,confirmCases=dispatch_cases,
actualPinnedPredicateExecuted=True,gameSha256=SHA,nativeStateOffset='19C8',nativePredicateRva='9E8D20',validStates=[0,1,2,3],v11IncorrectlyRejectedAllowedNonzeroCases=sum(x['allowed'] and x['state']!=0 for x in checks),partyServicesMocked=True,privateProcessPagesOnly=True,gameLaunched=False,gameModified=False,networkUsed=False,cases=checks)
  args.report.parent.mkdir(parents=True,exist_ok=True);args.report.write_text(json.dumps(report,indent=2),encoding='utf-8')
  print('PINNED_NATIVE_PREDICATE_AND_CONFIRM_PASS checks='+str(len(checks)+len(dispatch_cases))+' confirmCases='+str(len(dispatch_cases))+' validStates=0,1,2,3 gameLaunched=false')
 finally:
  k.VirtualFree(image,0,0x8000)
if __name__=='__main__':main()
