#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <algorithm>
#include "DropTransaction.hpp"
#include "GameAbi.hpp"
using namespace weapon_drop;
namespace {
HMODULE self{};Ptr game{};State state{};SRWLOCK lock=SRWLOCK_INIT;
using Request=void(__fastcall*)(void*,U32);Request forwardRequest{};
template<class T>T Read(Ptr p){__try{return p?*reinterpret_cast<const T*>(p):T{};}__except(EXCEPTION_EXECUTE_HANDLER){return T{};}}
void Log(const char* format,...){char line[1024];va_list args;va_start(args,format);vsnprintf_s(line,sizeof(line),_TRUNCATE,format,args);va_end(args);wchar_t path[32768];if(!GetModuleFileNameW(self,path,32768))return;const size_t n=wcslen(path);if(n<4)return;wcscpy_s(path+n-4,32768-n+4,L".log");FILE* file{};if(!_wfopen_s(&file,path,L"ab")&&file){SYSTEMTIME utc{};GetSystemTime(&utc);std::fprintf(file,"%llu|%s|pid=%lu|utc=%04u-%02u-%02uT%02u:%02u:%02u.%03uZ\n",GetTickCount64(),line,GetCurrentProcessId(),utc.wYear,utc.wMonth,utc.wDay,utc.wHour,utc.wMinute,utc.wSecond,utc.wMilliseconds);std::fclose(file);}}
struct Api {
 template<class T>T read(Ptr p){return Read<T>(p);}
 Ptr manager(){return Read<Ptr>(game+0x3c10b68);}
 Ptr localSource(){return Read<Ptr>(Read<Ptr>(Read<Ptr>(game+0x3c0f0a8)+0x174e8)+8);}
 Ptr seamlessSource(){const Ptr data=Read<Ptr>(Read<Ptr>(game+0x3c078d0)+8);const int slot=Read<int>(data+8);return GetModuleHandleW(L"nrsc.dll")&&data&&slot>=0&&slot<=6?localSource()+Ptr(std::max(1,slot))*100:0;}
 Ptr find(Ptr m,U32 id){return reinterpret_cast<Ptr(__fastcall*)(Ptr,U32)>(game+0x582680)(m,id);}
 bool payload(Ptr p,Ptr selected){return Read<uint8_t>(p)==1&&Read<uint64_t>(p+8)==Read<uint64_t>(selected+0x28)&&Read<U16>(p+0x50)==Read<U16>(selected+0x70);}
 SpawnResult spawn(Ptr m,Ptr selected){
  std::array<Ptr,4096> before{};unsigned count=0;Ptr cursor=Read<Ptr>(m+0x38);
  while(cursor&&count<before.size()){before[count++]=cursor;cursor=Read<Ptr>(cursor);}
  if(cursor)return SpawnResult::Rejected;
  const Stamp stamp{Read<Ptr>(m+0x90),Read<Ptr>(m+0x98),Read<Ptr>(m+0x38),Read<U32>(m+0x1c)};
  if(stamp.queueEnd<stamp.queueBegin||(stamp.queueEnd-stamp.queueBegin)%0xc8)return SpawnResult::Rejected;
  const Ptr oldCount=(stamp.queueEnd-stamp.queueBegin)/0xc8;
  // This is the game's existing inventory/overflow ground-drop producer.
  // It constructs the network identity and owns dispatch; we send no packets.
  reinterpret_cast<void(__fastcall*)(Ptr,Ptr,uint8_t,int16_t)>(game+0x574b50)(m,selected+0x20,1,0);
  const Ptr begin=Read<Ptr>(m+0x90),end=Read<Ptr>(m+0x98);
  if(end>=begin&&end-begin==(oldCount+1)*0xc8&&begin){const Ptr packet=begin+oldCount*0xc8;
   if((Read<U32>(packet+0x58)&31)==17&&payload(packet,selected)){Log("NATIVE_DROP_ACCEPTED|queue=1|item=%u",Read<U32>(selected+0x28));return SpawnResult::Accepted;}
  }
  cursor=Read<Ptr>(m+0x38);
  for(unsigned i=0;cursor&&i<4096;++i){
   if(std::find(before.begin(),before.begin()+count,cursor)==before.begin()+count&&
      (Read<U32>(cursor+0x78)&15)==1&&payload(cursor+0x20,selected)){
    Log("NATIVE_DROP_ACCEPTED|local_record=1|id=%u|item=%u",Read<U32>(cursor+0x78),Read<U32>(selected+0x28));return SpawnResult::Accepted;
   }
   cursor=Read<Ptr>(cursor);
  }
  const bool unchanged=stamp.sequence==Read<U32>(m+0x1c)&&stamp.queueBegin==begin&&stamp.queueEnd==end&&stamp.head==Read<Ptr>(m+0x38);
  Log("NATIVE_DROP_UNCONFIRMED|unchanged=%d|source_preserved=1",unchanged?1:0);
  return unchanged?SpawnResult::Rejected:SpawnResult::Uncertain;
 }
 void apply(Ptr m,Ptr selected){reinterpret_cast<void(__fastcall*)(Ptr,Ptr)>(game+0x57cf30)(m,selected);}
 void remove(Ptr m,U32 id){reinterpret_cast<void(__fastcall*)(Ptr,U32)>(game+0x580f70)(m,id);}
};
// Diagnostic only: failed observation must not change the native request route.
void TraceRoute(void* manager,U32 id,bool scoped,const char* stage){
 __try{
  Api api;const Ptr m=reinterpret_cast<Ptr>(manager),node=api.find(m,id);
  const U32 header=Read<U32>(node?node+0x78:0);const U16 flags=Read<U16>(node?node+0xca:0);
  const Ptr net=Read<Ptr>(game+0x3c21ec8);
  Log("PLACE_ROUTE|stage=%s|id=%u|node=%llx|header=%08x|networked=%u|flags=%04x|native_owner_gate=%u|source=%llx|local=%llx|seamless=%llx|entries=%u|item=%u|count=%u|netState=%d|scoped=%u",stage,id,static_cast<unsigned long long>(node),header,(header>>4)&1,flags,(flags&0x180)!=0,static_cast<unsigned long long>(Read<Ptr>(node?node+0x80:0)),static_cast<unsigned long long>(api.localSource()),static_cast<unsigned long long>(api.seamlessSource()),Read<uint8_t>(node?node+0x20:0),Read<U32>(node?node+0x28:0),Read<U16>(node?node+0x70:0),net?Read<int>(net+0xc):-1,scoped?1:0);
 }__except(EXCEPTION_EXECUTE_HANDLER){Log("PLACE_ROUTE|stage=%s|id=%u|observation_failed=1|route_unchanged=1",stage,id);}
}
void __fastcall RequestHook(void* manager,U32 id){
 Api scopeApi;Choice scopeChoice{};bool scoped=false;
 __try{scoped=Validate(scopeApi,reinterpret_cast<Ptr>(manager),id,scopeChoice);}
 __except(EXCEPTION_EXECUTE_HANDLER){scoped=false;}
 TraceRoute(manager,id,scoped,"entry");
 if(!scoped){forwardRequest(manager,id);TraceRoute(manager,id,false,"after_forward");return;}
 Log("PRIVATE_PLACE_ENTER|id=%u|choices=%u|flags=%04x|lot=%u|item=%u",id,scopeChoice.count,Read<U16>(scopeChoice.selected.address+0xca),scopeChoice.selected.lot,Read<U32>(scopeChoice.selected.address+0x28));
 // Native reward callbacks are on the game thread. The lock only rejects
 // unexpected concurrent/reentrant access; it never waits inside game code.
 if(!TryAcquireSRWLockExclusive(&lock)){Log("PRIVATE_PLACE_BUSY|id=%u",id);return;}
 Result result=Result::Blocked;
 __try{Api api;result=Place(api,state,reinterpret_cast<Ptr>(manager),id);}
 __except(EXCEPTION_EXECUTE_HANDLER){state.busy=false;Log("PRIVATE_PLACE_EXCEPTION|id=%u|code=%08lx|no_auto_retry",id,GetExceptionCode());}
 ReleaseSRWLockExclusive(&lock);
 if(result==Result::Native){forwardRequest(manager,id);return;}
 Log("PRIVATE_PLACE_RESULT|id=%u|result=%u|placed=%d|native_spawn_and_cleanup=1",id,static_cast<unsigned>(result),result==Result::Placed?1:0);
}
bool Guard(Ptr base,Ptr rva,const uint8_t* bytes,size_t count){__try{return std::memcmp(reinterpret_cast<void*>(base+rva),bytes,count)==0;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
DWORD WINAPI Initialize(void*){
 game=reinterpret_cast<Ptr>(GetModuleHandleW(nullptr));
 for(const auto& guard:drop_abi::guards)if(!Guard(game,guard.rva,guard.bytes,guard.size)){Log("DISABLED|native_abi_mismatch|rva=%llx",static_cast<unsigned long long>(guard.rva));return 0;}
 const uint8_t indirect[]={0xff,0x25,0,0,0,0};const uint8_t noSpawn[]={0x31,0xc0,0xc3};
 for(unsigned attempt=0;attempt<600;++attempt){
  const Ptr rf=reinterpret_cast<Ptr>(GetModuleHandleW(L"RevenantFix.dll"));
  if(rf&&Guard(rf,0x63490,noSpawn,3)&&Guard(game,0x575810,indirect,6)){
   const Ptr target=Read<Ptr>(game+0x575816);
   const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(rf);const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(rf+dos->e_lfanew);
   if(target<rf||target>=rf+nt->OptionalHeader.SizeOfImage){Log("DISABLED|discard_hook_not_owned_by_expected_RF");return 0;}
   forwardRequest=reinterpret_cast<Request>(target);
   // Keep RF's existing hook chain; only its indirect jump destination changes.
   DWORD oldProtect{};auto* location=reinterpret_cast<void*>(game+0x575816);
   if(!VirtualProtect(location,sizeof(Ptr),PAGE_EXECUTE_READWRITE,&oldProtect)){Log("DISABLED|hook_protection");return 0;}
   const Ptr replacement=reinterpret_cast<Ptr>(&RequestHook);std::memcpy(location,&replacement,sizeof(replacement));FlushInstructionCache(GetCurrentProcess(),location,sizeof(Ptr));DWORD ignored{};VirtualProtect(location,sizeof(Ptr),oldProtect,&ignored);
   Log("ACTIVE|local_source_unsynchronized_weapon_choices|native_shared_drop_then_native_sphere_removal|owned_networked_requests_forward_to_RF");return 0;
  }
  Sleep(50);
 }
 Log("DISABLED|supported_RF_hook_timeout");return 0;
}
}
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){self=instance;DisableThreadLibraryCalls(instance);HANDLE worker=CreateThread(nullptr,0,Initialize,nullptr,0,nullptr);if(worker)CloseHandle(worker);}return TRUE;}
