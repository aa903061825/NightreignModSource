#include "BundleApi.h"
#include <cstdio>
#include <cwchar>
#include "../source/AsyncLog.h"
#ifdef NATIVE_SELFTEST
#include "../source/AsyncLogTests.h"
#endif
namespace {
HMODULE moduleHandle{};
void BundleLog(const char* text){async_log::Log("ROGUELIKE_CORE|%s",text);}
DWORD WINAPI InitializeBundle(void*){
 (void)async_log::Start(moduleHandle);
 // No secondary loader, embedded PE, or extracted DLL: all three sources are linked into this module.
 const wchar_t* legacy[]={L"NightreignScholarLearning.dll",L"NightreignStoneCount.dll",L"NightreignLocalRewardForge.dll"};
 for(const auto name:legacy){if(GetModuleHandleW(name)){BundleLog("REJECT|legacy_provider_already_loaded|no_double_install");return 0;}}
 HMODULE pinned{};if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&InitializeBundle),&pinned)){BundleLog("REJECT|cannot_pin_bundle");return 0;}
 BundleLog("START|revision=10|source_linked_modules=2|serialized_initialization|ancient_stone_module_removed");
 const bool scholar=InitializeScholarModule(moduleHandle);BundleLog(scholar?"SCHOLAR_ACTIVE|sites=13|original_eligibility_xp_dedup_retained":"SCHOLAR_REJECTED");
 const bool reward=InitializeRewardModule(moduleHandle);BundleLog(reward?"REWARD_FORGE_ACTIVE|sixplayer_scoped_reward_v2_portable_forge_quota":"REWARD_FORGE_REJECTED");
 BundleLog(scholar&&reward?"BUNDLE_ACTIVE|providers=2|dlls=1|new_gameplay_pending":"BUNDLE_PARTIAL_FAILURE|inspect_module_status|not_accepted");return 0;
}
}
#ifdef NATIVE_SELFTEST
int main(){
 setvbuf(stdout,nullptr,_IONBF,0);
 puts("CORE_SELFTEST_BEGIN|async_log");const int logCode=async_log::RunSelfTest();
 if(logCode)printf("ASYNC_LOG_SELFTEST_FAIL|code=%d\n",logCode);
 puts("CORE_SELFTEST_BEGIN|scholar");int code=RunScholarSelfTest();if(code)return code;
 puts("CORE_SELFTEST_BEGIN|reward");code=RunRewardSelfTest();if(code)return code;
 puts("CORE_SELFTEST_BEGIN|resolve_hit_observer");code=RunResolveHitObserverSelfTest();if(code)return code;
 if(logCode)return logCode;
 puts("ROGUELIKE_CORE_SELFTEST_PASS|two_compiled_providers|not_gameplay");return 0;
}
#else
BOOL APIENTRY DllMain(HMODULE module,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){moduleHandle=module;DisableThreadLibraryCalls(module);const HANDLE worker=CreateThread(nullptr,0,InitializeBundle,nullptr,0,nullptr);if(worker)CloseHandle(worker);}else if(reason==DLL_PROCESS_DETACH){async_log::RequestStop();}return TRUE;}
#endif
