#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <intrin.h>
#include <initializer_list>
#include <MinHook.h>
#include "EffectApplyInterop.h"
#include "TraceConfig.generated.h"
#include "BulletTrace.h"
#include "WwiseTrace.h"
using ApplyFn=std::uint8_t(__fastcall*)(void*,std::uint32_t,std::uint8_t);
static ApplyFn original=nullptr;
static volatile LONG observations=0;
static std::uintptr_t gameBase=0;
using IconFn=void*(__fastcall*)(const void*,void*);
static IconFn originalIcon=nullptr;
static volatile LONG iconObservations=0;
static constexpr unsigned char IconBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x44,0x8b,0x41,0x04,0x48,0x8b,0xda,0x45,0x85,0xc0,0x79,0x08};
static bool IconIdentity(const void* value,unsigned& kind,int& id) noexcept {
 __try {kind=*static_cast<const unsigned char*>(value);id=*reinterpret_cast<const int*>(static_cast<const unsigned char*>(value)+4);for(const auto wanted:trace_config::IconIds)if(id==wanted)return true;return false;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
static void IconName(void* value,char* output,std::size_t capacity) noexcept {
 if(!value||capacity<2)return;
 __try {const auto* name=static_cast<const wchar_t*>(value);std::size_t i=0;for(;i+1<capacity&&name[i]&&name[i]<128;++i)output[i]=static_cast<char>(name[i]);output[i]=0;}
 __except(EXCEPTION_EXECUTE_HANDLER){output[0]=0;}
}
static void* __fastcall ObserveIcon(const void* value,void* output){
 unsigned kind=0;int id=0;const bool selected=IconIdentity(value,kind,id);
 void* result=originalIcon(value,output);
 if(selected&&InterlockedIncrement(&iconObservations)<=96){char name[64]{},line[200]{};IconName(result,name,sizeof(name));
  std::snprintf(line,sizeof(line),"ERNTRACE|SPELLTRACE|ICON|kind=%u|id=%d|name=%s|resultNull=%u\n",kind,id,name,result?0U:1U);OutputDebugStringA(line);}
 return result;
}
static bool Selected(std::uint32_t id) noexcept {for(const auto wanted:trace_config::Effects)if(wanted==id)return true;return false;}
static std::uint8_t __fastcall Observe(void* actor,std::uint32_t effect,std::uint8_t mode){
 const auto result=original(actor,effect,mode);
 if(Selected(effect)&&InterlockedIncrement(&observations)<=512){
  char line[240]{};const auto caller=reinterpret_cast<std::uintptr_t>(_ReturnAddress());
  std::snprintf(line,sizeof(line),"ERNTRACE|SPELLTRACE|APPLY|id=%u|mode=%u|result=%u|actor=%p|caller=0x%llx\n",effect,mode,result,actor,static_cast<unsigned long long>(caller>=gameBase?caller-gameBase:caller));
  OutputDebugStringA(line);
 }
 return result;
}
static bool Install(void* target) noexcept {
 eldennr_effect_interop::InstallLock lock;if(!lock)return false;
 auto s=MH_Initialize();if(s!=MH_OK&&s!=MH_ERROR_ALREADY_INITIALIZED)return false;
 if(MH_CreateHook(target,reinterpret_cast<void*>(&Observe),reinterpret_cast<void**>(&original))!=MH_OK)return false;
 return MH_EnableHook(target)==MH_OK;
}
#ifdef TRACE_TEST
static volatile LONG nativeCalls=0;
static void* lastActor=nullptr;static std::uint32_t lastEffect=0;static std::uint8_t lastMode=0;
static std::uint8_t __fastcall Fixture(void* actor,std::uint32_t effect,std::uint8_t mode){lastActor=actor;lastEffect=effect;lastMode=mode;InterlockedIncrement(&nativeCalls);return static_cast<std::uint8_t>((effect+mode+reinterpret_cast<std::uintptr_t>(actor))%251);}
static const void* lastIconValue=nullptr;static void* lastIconOutput=nullptr;static unsigned iconCalls=0;
static void* __fastcall FixtureIcon(const void* value,void* output){lastIconValue=value;lastIconOutput=output;++iconCalls;static wchar_t name[]=L"MENU_ItemIcon_30008";return name;}
int main(){
 auto* code=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));if(!code)return 1;
 // Test the actual 14-byte absolute detour shape already owned by RevenantFix.
 const unsigned char jump[]{0xff,0x25,0,0,0,0};std::memcpy(code,jump,sizeof(jump));void* destination=reinterpret_cast<void*>(&Fixture);std::memcpy(code+6,&destination,8);
 FlushInstructionCache(GetCurrentProcess(),code,4096);
 if(!Install(code))return 2;
 const auto call=reinterpret_cast<ApplyFn>(code);unsigned checks=0,selected=0;
 for(unsigned n=0;n<80;++n){const auto id=n%2?trace_config::Effects[n%(sizeof(trace_config::Effects)/sizeof(trace_config::Effects[0]))]:31u;const auto mode=static_cast<std::uint8_t>(n%3);void* actor=reinterpret_cast<void*>(static_cast<std::uintptr_t>(n+1));const auto before=nativeCalls;
  const auto expected=static_cast<std::uint8_t>((id+mode+n+1)%251);if(call(actor,id,mode)!=expected||nativeCalls!=before+1||lastActor!=actor||lastEffect!=id||lastMode!=mode)return 3;
  if(Selected(id))++selected;++checks;
 }
 if(observations!=static_cast<LONG>(selected))return 4;
 if(!bullet_trace::Test()||!bullet_trace::TestNative())return 8;
 if(!wwise_trace::Test())return 9;
 originalIcon=&FixtureIcon;struct IconValue{unsigned char kind;unsigned char pad[3];int id;};
 unsigned char output[32]{};unsigned selectedIcons=0;for(int id: {-1,30005,30008,30010,32000,32003,32005,65535}){IconValue value{0,{0,0,0},id};unsigned seenKind=0;int seenId=0;if(IconIdentity(&value,seenKind,seenId))++selectedIcons;const auto expected=FixtureIcon(&value,output);const auto before=iconCalls;
  if(ObserveIcon(&value,output)!=expected||iconCalls!=before+1||lastIconValue!=&value||lastIconOutput!=output)return 5;}
 if(iconObservations!=static_cast<LONG>(selectedIcons))return 6;unsigned kind=0;int id=0;if(IconIdentity(nullptr,kind,id))return 7;
 MH_DisableHook(code);MH_Uninitialize();VirtualFree(code,0,MEM_RELEASE);
 std::printf("PASS calls=%u selected=%u icon_calls=8 icon_selected=%u native_args_and_results_preserved=1 existing_absolute_hook_chain=1\n",checks,selected,selectedIcons);return 0;
}
#else
static DWORD WINAPI Start(void*){
 const auto module=GetModuleHandleW(nullptr);gameBase=reinterpret_cast<std::uintptr_t>(module);
 auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(module);auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(gameBase+dos->e_lfanew);
 if(dos->e_magic!=IMAGE_DOS_SIGNATURE||nt->Signature!=IMAGE_NT_SIGNATURE||nt->FileHeader.TimeDateStamp!=trace_config::ImageTimestamp||nt->OptionalHeader.SizeOfImage!=trace_config::ImageSize){OutputDebugStringA("ERNTRACE|SPELLTRACE|SKIP|reason=game_identity\n");return 0;}
 if constexpr(trace_config::TraceEffects){
 using ReadyFn=std::uint32_t(__cdecl*)();
 for(unsigned n=0;n<300;++n){const auto rf=GetModuleHandleW(L"RevenantFix.dll");const auto ready=rf?reinterpret_cast<ReadyFn>(GetProcAddress(rf,"EldenNR_RevenantEffectHookReadyV1")):nullptr;
  if(ready&&ready()){Sleep(2000);break;}if(n==299){OutputDebugStringA("ERNTRACE|SPELLTRACE|SKIP|reason=existing_effect_owner_not_ready\n");return 0;}Sleep(100);
 }
 auto* target=reinterpret_cast<unsigned char*>(gameBase+eldennr_effect_interop::ApplyRva);
 // Do not install on an unknown consumer or on an uninitialized native entry.
 if(target[0]!=0xff||target[1]!=0x25){OutputDebugStringA("ERNTRACE|SPELLTRACE|SKIP|reason=unexpected_existing_entry\n");return 0;}
 OutputDebugStringA(Install(target)?"ERNTRACE|SPELLTRACE|READY|original_args_and_result_preserved=1\n":"ERNTRACE|SPELLTRACE|SKIP|reason=hook_install\n");
 }else{
  eldennr_effect_interop::InstallLock lock;if(!lock)return 0;
  const auto init=MH_Initialize();if(init!=MH_OK&&init!=MH_ERROR_ALREADY_INITIALIZED){OutputDebugStringA("ERNTRACE|SPELLTRACE|BULLET_SKIP|reason=hook_library_init\n");return 0;}
 }
 if(trace_config::BulletLifecycle)bullet_trace::Start(gameBase);
 if(trace_config::WwiseEvents)wwise_trace::Start(gameBase);
 if(trace_config::IconNames){
  // Measured 1.3.3 UTF-16 formatter: identifier byte at0 and signed ID at4,
  // original output object in RDX, exact original string pointer in RAX.
  auto* icon=reinterpret_cast<void*>(gameBase+0x7863c0);
  if(std::memcmp(icon,IconBytes,sizeof(IconBytes))){OutputDebugStringA("ERNTRACE|SPELLTRACE|ICON_SKIP|reason=consumer_preimage\n");return 0;}
  eldennr_effect_interop::InstallLock lock;if(!lock)return 0;
  const auto created=MH_CreateHook(icon,reinterpret_cast<void*>(&ObserveIcon),reinterpret_cast<void**>(&originalIcon));
  OutputDebugStringA(created==MH_OK&&MH_EnableHook(icon)==MH_OK?"ERNTRACE|SPELLTRACE|ICON_READY|args_and_result_preserved=1\n":"ERNTRACE|SPELLTRACE|ICON_SKIP|reason=hook_install\n");
 }
 return 0;
}
BOOL APIENTRY DllMain(HMODULE module,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){DisableThreadLibraryCalls(module);HMODULE pinned{};(void)GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&DllMain),&pinned);const auto worker=CreateThread(nullptr,0,&Start,nullptr,0,nullptr);if(worker)CloseHandle(worker);}return TRUE;}
#endif
