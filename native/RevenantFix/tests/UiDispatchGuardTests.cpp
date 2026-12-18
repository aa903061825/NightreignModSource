#include "ui_dispatch_guard.hpp"
#include "MinHook.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
namespace {
int checks=0; int calls=0;
void Check(bool pass,const char* name){++checks;if(!pass){std::fprintf(stderr,"FAIL %s\n",name);std::exit(2);}}
using Fn=int(__fastcall*)(void*);
int __fastcall Good(void*){++calls;return 37;}
bool OriginalNullFault(Fn fn){
  __try {fn(nullptr); return false;}
  __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH){return true;}
}
}
int main(){
  Check(!nr_ui_dispatch::Install(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr))),"ordinary_process_refused");
  auto* page=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
  Check(page!=nullptr,"fixture_allocated");
  std::memset(page,0x90,4096);
  unsigned char original[8]={0x48,0x8b,0x01,0xe9,0,0,0,0};
  const std::int32_t rel=128-8;std::memcpy(original+4,&rel,4);std::memcpy(page,original,8);
  const unsigned char valid[]={0xff,0xa0,0xd0,0,0,0};std::memcpy(page+128,valid,sizeof(valid));
  const unsigned char skipped[]={0xb8,73,0,0,0,0xc3};std::memcpy(page+160,skipped,sizeof(skipped));
  DWORD old=0;Check(VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)!=FALSE,"fixture_rx");
  FlushInstructionCache(GetCurrentProcess(),page,4096);
  std::array<std::uintptr_t,32> vtable{};vtable[26]=reinterpret_cast<std::uintptr_t>(&Good);
  auto* object=vtable.data();Fn fn=reinterpret_cast<Fn>(page);
  Check(fn(&object)==37&&calls==1,"original_valid_virtual_call");
  Check(OriginalNullFault(fn),"original_null_instruction_reproduced");
  void* thunk=nr_ui_dispatch::InstallFixture(page,reinterpret_cast<std::uintptr_t>(page+128),reinterpret_cast<std::uintptr_t>(page+160));
  Check(thunk!=nullptr,"real_minhook_install");
  Check(fn(nullptr)==73&&calls==1,"null_only_skips_dispatch");
  Check(fn(&object)==37&&calls==2,"valid_path_preserved");
  for(int i=0;i<100000;++i)Check(fn((i&1)?nullptr:&object)==((i&1)?73:37),"mixed_dispatch");
  Check(calls==50002,"callback_exactly_once");
  MEMORY_BASIC_INFORMATION region{};
  Check(VirtualQuery(thunk,&region,sizeof(region))&&region.Protect==PAGE_EXECUTE_READ,"thunk_is_rx_not_rwx");
  Check(VirtualQuery(static_cast<unsigned char*>(thunk)+4096,&region,sizeof(region))&&region.Protect==PAGE_READWRITE,"unwind_table_is_rw_not_executable");
  Check(nr_ui_dispatch::UnwindFixture(thunk),"inherited_frame_unwinds_all_dispatch_offsets");
  Check(page[0]==0xe9&&std::memcmp(page+5,original+5,3)==0,"patch_bounded_to_existing_instruction_window");
  Check(std::memcmp(page+128,valid,sizeof(valid))==0&&std::memcmp(page+160,skipped,sizeof(skipped))==0,"continuations_unchanged");
  Check(MH_DisableHook(page)==MH_OK,"fixture_hook_disabled");
  Check(std::memcmp(page,original,8)==0,"original_bytes_restored");
  Check(fn(&object)==37,"restored_path_works");
  Check(MH_RemoveHook(page)==MH_OK,"fixture_hook_removed");
  VirtualFree(page,0,MEM_RELEASE);
  std::printf("UI_DISPATCH_GUARD_PASS checks=%d mixed_dispatches=100000 gameplay=NOT_TESTED\n",checks);
}
