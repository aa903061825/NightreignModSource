#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "Budget.h"
#include "LuaHeap.h"
#include "GfxHeap.h"
#include "WwiseHeap.h"
#include "MainHeap.h"
#include "ShaderDedupe.h"
#include <cstdio>
#include <cstdlib>
#include <cwchar>
static wchar_t logPath[32768],exePath[32768];
static void Write(const char* text,int length){
 if(!logPath[0]||length<=0)return;
 HANDLE f=CreateFileW(logPath,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(f!=INVALID_HANDLE_VALUE){DWORD written=0;WriteFile(f,text,static_cast<DWORD>(length),&written,nullptr);CloseHandle(f);}
}
static void Log(const char* state){
 char text[320];int length=_snprintf_s(text,_TRUNCATE,"{\"pid\":%lu,\"state\":\"%s\",\"normalStep\":400,\"largeStep\":4000,\"heapMiB\":820,\"gameplayVerified\":false}\r\n",GetCurrentProcessId(),state);
 Write(text,length);
}
static void LogLua(const char* capacity,const char* guard){
 char text[320];int length=_snprintf_s(text,_TRUNCATE,"{\"pid\":%lu,\"luaHeap\":\"%s\",\"luaHeapMiB\":%llu,\"luaFreeGuard\":\"%s\",\"gameplayVerified\":false}\r\n",
  GetCurrentProcessId(),capacity,LuaHeap::ExpandedBytes>>20,guard);
 Write(text,length);
}
static void LogGfx(const char* state,uint64_t heapBytes,bool known,uint64_t commitLeft,uint64_t pagefileGrow){
 char text[320];int length=_snprintf_s(text,_TRUNCATE,"{\"pid\":%lu,\"gfxHeap\":\"%s\",\"gfxHeapMiB\":%llu,\"commitLeftMiB\":%lld,\"pagefileGrowMiB\":%llu}\r\n",
  GetCurrentProcessId(),state,heapBytes>>20,known?static_cast<long long>(commitLeft>>20):-1ll,pagefileGrow>>20);
 Write(text,length);
}
static void LogWwise(const char* state,uint64_t heapBytes){
 char text[200];int length=_snprintf_s(text,_TRUNCATE,"{\"pid\":%lu,\"wwiseHeap\":\"%s\",\"wwiseHeapMiB\":%llu}\r\n",GetCurrentProcessId(),state,heapBytes>>20);
 Write(text,length);
}
static void LogMain(const char* state,uint64_t heapBytes,bool known,uint64_t room){
 char text[240];int length=_snprintf_s(text,_TRUNCATE,"{\"pid\":%lu,\"mainHeap\":\"%s\",\"mainHeapMiB\":%llu,\"roomAfterGfxMiB\":%lld}\r\n",
  GetCurrentProcessId(),state,heapBytes>>20,known?static_cast<long long>(room>>20):-1ll);
 Write(text,length);
}
static void LogShader(const char* state){
 char text[200];int length=_snprintf_s(text,_TRUNCATE,"{\"pid\":%lu,\"shaderDedupe\":\"%s\"}\r\n",GetCurrentProcessId(),state);
 Write(text,length);
}
static unsigned char* image;
static bool ReadLua(LuaHeap::Sample& s){__try{s=LuaHeap::Read(image);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
static bool ReadGfx(GfxHeap::Sample& s){__try{s=GfxHeap::Read(image);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
static bool ReadWwise(WwiseHeap::Sample& s){__try{s=WwiseHeap::Read(image);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
static bool ReadMain(MainHeap::Sample& s){__try{s=MainHeap::Read(image);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
// Unlocked counter reads every 30 s. Lua: a line when the peak grows by 1 MiB (plus the first sample).
// GFX: a line when the peak grows by 32 MiB, or 10 minutes after the last GFX line (peak vs. leak).
// MO_WWISE: the same with 4 MiB steps (banks are a few MiB each; a match adds tens of MiB).
// MAIN: 32 MiB steps or 10 minutes, like GFX (map collision and player banks live here).
// Shader dedupe: a line whenever shader creations or orphaned blobs changed since the last one (boot, then only if
// the game creates or drops shaders later).
static bool shaderHooked;
static void SampleShaders(ULONGLONG uptime,uint64_t& calls,uint64_t& orphans){
 const auto s=ShaderDedupe::Read();
 if(s.calls==calls&&s.orphans==orphans)return;
 calls=s.calls;orphans=s.orphans;
 const char* heap=!s.allocator?"none":s.allocator==reinterpret_cast<uintptr_t>(image+GfxHeap::OwnerRva+0x18)?"GFX":"other";
 char text[400];int length=_snprintf_s(text,_TRUNCATE,"{\"pid\":%lu,\"shaderDedupe\":{\"uptimeS\":%llu,\"calls\":%llu,\"passthrough\":%llu,\"shared\":%llu,\"savedMiB\":%llu,\"blobs\":%llu,\"blobMiB\":%llu,\"orphans\":%llu,\"orphanMiB\":%llu,\"heap\":\"%s\"}}\r\n",
  GetCurrentProcessId(),uptime,s.calls,s.passthrough,s.shared,s.sharedBytes>>20,s.blobs,s.blobBytes>>20,s.orphans,s.orphanBytes>>20,heap);
 Write(text,length);
}
static DWORD WINAPI SampleLuaHeap(LPVOID){
 uint64_t logged=0,gfxPeak=0,gfxLogged=0,wwisePeak=0,wwiseLogged=0,mainPeak=0,mainLogged=0,shaderCalls=0,shaderOrphans=0;
 ULONGLONG gfxLineS=0,wwiseLineS=0,mainLineS=0;bool lua=true,gfx=true,wwise=true,mainOk=true;const ULONGLONG start=GetTickCount64();
 while(lua||gfx||wwise||mainOk||shaderHooked){
  Sleep(30000);
  const ULONGLONG uptime=(GetTickCount64()-start)/1000;
  if(shaderHooked)SampleShaders(uptime,shaderCalls,shaderOrphans);
  LuaHeap::Sample s;
  if(lua&&!ReadLua(s))lua=false;
  if(lua&&s.valid&&(!logged||s.used>=logged+(1ull<<20))){
   logged=s.used;
   char text[320];int length=_snprintf_s(text,_TRUNCATE,"{\"pid\":%lu,\"luaHeapPeak\":{\"uptimeS\":%llu,\"usedKiB\":%llu,\"totalKiB\":%llu,\"liveBlocks\":%llu,\"largestFreeLog2\":%d}}\r\n",
    GetCurrentProcessId(),uptime,s.used>>10,s.total>>10,s.live,s.largestFreeLog2);
   Write(text,length);
  }
  WwiseHeap::Sample w;
  if(wwise&&!ReadWwise(w))wwise=false;
  if(wwise&&w.valid){
   if(w.used>wwisePeak)wwisePeak=w.used;
   if(!wwiseLogged||wwisePeak>=wwiseLogged+(4ull<<20)||uptime>=wwiseLineS+600){
    wwiseLogged=wwisePeak;wwiseLineS=uptime;
    char text[320];int length=_snprintf_s(text,_TRUNCATE,"{\"pid\":%lu,\"wwiseHeap\":{\"uptimeS\":%llu,\"usedMiB\":%llu,\"peakUsedMiB\":%llu,\"totalMiB\":%llu,\"live\":%llu}}\r\n",
     GetCurrentProcessId(),uptime,w.used>>20,wwisePeak>>20,w.total>>20,w.live);
    Write(text,length);
   }
  }
  MainHeap::Sample m;
  if(mainOk&&!ReadMain(m))mainOk=false;
  if(mainOk&&m.valid){
   if(m.used>mainPeak)mainPeak=m.used;
   if(!mainLogged||mainPeak>=mainLogged+(32ull<<20)||uptime>=mainLineS+600){
    mainLogged=mainPeak;mainLineS=uptime;
    char text[320];int length=_snprintf_s(text,_TRUNCATE,"{\"pid\":%lu,\"mainHeap\":{\"uptimeS\":%llu,\"usedMiB\":%llu,\"peakUsedMiB\":%llu,\"totalMiB\":%llu,\"live\":%llu}}\r\n",
     GetCurrentProcessId(),uptime,m.used>>20,mainPeak>>20,m.total>>20,m.live);
    Write(text,length);
   }
  }
  GfxHeap::Sample g;
  if(gfx&&!ReadGfx(g))gfx=false;
  if(!gfx||!g.valid)continue;
  if(g.used>gfxPeak)gfxPeak=g.used;
  if(gfxLogged&&gfxPeak<gfxLogged+(32ull<<20)&&uptime<gfxLineS+600)continue;
  gfxLogged=gfxPeak;gfxLineS=uptime;
  char text[320];int length=_snprintf_s(text,_TRUNCATE,"{\"pid\":%lu,\"gfxHeap\":{\"uptimeS\":%llu,\"usedMiB\":%llu,\"peakUsedMiB\":%llu,\"totalMiB\":%llu,\"live\":%llu}}\r\n",
   GetCurrentProcessId(),uptime,g.used>>20,gfxPeak>>20,g.total>>20,g.live);
  Write(text,length);
 }
 return 0;
}
extern "C" BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID){
 if(reason!=DLL_PROCESS_ATTACH)return TRUE;
 DWORD len=GetModuleFileNameW(module,logPath,_countof(logPath));
 if(!len||len>=_countof(logPath))return TRUE;
 auto* slash=wcsrchr(logPath,L'\\');if(!slash)return TRUE;
 wcscpy_s(slash+1,_countof(logPath)-(slash+1-logPath),L"NightreignHksGcBudget.log");
 WIN32_FILE_ATTRIBUTE_DATA info{};
 if(GetFileAttributesExW(logPath,GetFileExInfoStandard,&info)&&(info.nFileSizeHigh||info.nFileSizeLow>(1u<<20)))DeleteFileW(logPath);
 len=GetModuleFileNameW(nullptr,exePath,_countof(exePath));
 const auto* leaf=len&&len<_countof(exePath)?wcsrchr(exePath,L'\\'):nullptr;
 if(!leaf||_wcsicmp(leaf+1,L"nightreign.exe")){Log("REFUSED_NOT_NIGHTREIGN");return TRUE;}
 char hash[65]{};if(!HavokCapacity::FileSha256(exePath,hash)){Log("REFUSED_HASH_READ");return TRUE;}
 image=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
 HksGcBudget::Result result;
 __try{result=HksGcBudget::Apply(image,HavokCapacity::ImageBytes,hash);}
 __except(EXCEPTION_EXECUTE_HANDLER){Log("REFUSED_UNREADABLE_IMAGE");return TRUE;}
 Log(HksGcBudget::Name(result));
 // Independent of the GC budget result: each Lua change has its own guards and log state.
 LuaHeap::Result capacity,guard;
 __try{capacity=LuaHeap::ApplyCapacity(image,HavokCapacity::ImageBytes,hash);guard=LuaHeap::ApplyFreeGuard(image,HavokCapacity::ImageBytes,hash);}
 __except(EXCEPTION_EXECUTE_HANDLER){LogLua("REFUSED_UNREADABLE_IMAGE","REFUSED_UNREADABLE_IMAGE");return TRUE;}
 LogLua(LuaHeap::Name(capacity),LuaHeap::Name(guard));
 // GFX: commit left now plus page-file growth, before the game has created its heaps. Unknown counts as not enough.
 MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);
 const bool known=GlobalMemoryStatusEx(&memory)!=FALSE;
 uint64_t grow=0;
 if(known){__try{grow=GfxHeap::LivePagefileGrowth();}__except(EXCEPTION_EXECUTE_HANDLER){grow=0;}}
 const uint64_t target=GfxHeap::Target(known,memory.ullAvailPageFile+grow);
 uint64_t gfxExtra=0;
 if(target==GfxHeap::OriginalBytes)LogGfx(known?"SKIPPED_LOW_COMMIT":"SKIPPED_MEMORY_UNKNOWN",GfxHeap::OriginalBytes,known,memory.ullAvailPageFile,grow);
 else{
  GfxHeap::Result gfx=GfxHeap::Result::Image;
  __try{gfx=GfxHeap::ApplyCapacity(image,HavokCapacity::ImageBytes,hash,target);}
  __except(EXCEPTION_EXECUTE_HANDLER){gfx=GfxHeap::Result::Image;}
  const bool raised=gfx==GfxHeap::Result::Applied||gfx==GfxHeap::Result::AlreadyPatched;
  if(raised)gfxExtra=target-GfxHeap::OriginalBytes;
  LogGfx(GfxHeap::Name(gfx),raised?target:GfxHeap::OriginalBytes,known,memory.ullAvailPageFile,grow);
 }
 // MAIN: same room, less what the GFX raise just took (both heaps are committed in full at creation).
 const uint64_t room=memory.ullAvailPageFile+grow,mainRoom=room>gfxExtra?room-gfxExtra:0;
 const uint64_t mainTarget=MainHeap::Target(known,mainRoom);
 if(mainTarget==MainHeap::OriginalBytes)LogMain("SKIPPED_NO_COMMIT",MainHeap::OriginalBytes,known,mainRoom);
 else{
  MainHeap::Result mainHeap=MainHeap::Result::Image;
  __try{mainHeap=MainHeap::ApplyCapacity(image,HavokCapacity::ImageBytes,hash,mainTarget);}
  __except(EXCEPTION_EXECUTE_HANDLER){mainHeap=MainHeap::Result::Image;}
  const bool raised=mainHeap==MainHeap::Result::Applied||mainHeap==MainHeap::Result::AlreadyPatched;
  LogMain(MainHeap::Name(mainHeap),raised?mainTarget:MainHeap::OriginalBytes,known,mainRoom);
 }
 // MO_WWISE: fixed raise, before the game creates the heap (same startup routine as GFX, after it).
 WwiseHeap::Result wwise=WwiseHeap::Result::Image;
 __try{wwise=WwiseHeap::ApplyCapacity(image,HavokCapacity::ImageBytes,hash);}
 __except(EXCEPTION_EXECUTE_HANDLER){wwise=WwiseHeap::Result::Image;}
 LogWwise(WwiseHeap::Name(wwise),wwise==WwiseHeap::Result::Applied||wwise==WwiseHeap::Result::AlreadyPatched?WwiseHeap::TargetBytes:WwiseHeap::OriginalBytes);
 // Identical shader programs share one GFX copy. Independent of the heap size.
 ShaderDedupe::Result shader=ShaderDedupe::Result::Image;
 __try{shader=ShaderDedupe::Install(image,HavokCapacity::ImageBytes,hash);}
 __except(EXCEPTION_EXECUTE_HANDLER){shader=ShaderDedupe::Result::Image;}
 shaderHooked=shader==ShaderDedupe::Result::Applied||shader==ShaderDedupe::Result::AlreadyPatched;
 LogShader(ShaderDedupe::Name(shader));
 // Sample only the verified game image; pin first so the sampler can never outlive the module.
 const bool verified=capacity!=LuaHeap::Result::Hash&&capacity!=LuaHeap::Result::Image;
 HMODULE pinned=nullptr;
 if(verified&&GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&SampleLuaHeap),&pinned))
  if(HANDLE thread=CreateThread(nullptr,64*1024,SampleLuaHeap,nullptr,STACK_SIZE_PARAM_IS_A_RESERVATION,nullptr))CloseHandle(thread);
 return TRUE;
}
