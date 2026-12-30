#include "BundleApi.h"
#define DllMain UnusedStandaloneRewardEntry
#ifdef NATIVE_SELFTEST
#define main RewardSelfTestMain
#endif
#include "../source/LocalRewardForge.cpp"
#undef DllMain
#include "../source/ResolveHitObserver.h"
#include "../source/HksLogBridge.h"
#ifdef NATIVE_SELFTEST
#undef main
#include "../source/HksLogBridgeTests.h"
extern "C" int RunRewardSelfTest(){const int rc=hks_log_tests::Run();return rc?rc:RewardSelfTestMain();}
#endif
extern "C" bool InitializeRewardModule(HMODULE module){
 moduleHandle=module;Install(nullptr);if(!installed.load(std::memory_order_acquire)||faulted.load(std::memory_order_acquire)){
  async_log::Log("HKS_BRIDGE_SKIP|reason=core_install_failed");return false;
 }
 // Observer failure is isolated; the existing core remains active and the legacy export is retained.
 if(resolve_observer::Install())reward_eligibility::card_ready::mask.fetch_or(reward_eligibility::card_ready::Observer);
 hks_log::Install();
 return true;
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_FateEnemyAilmentAppliedV1(std::uintptr_t gameBase,void* actor,std::uint32_t effect){return fate_signals::EnemyApplied(gameBase,reinterpret_cast<UP>(actor),effect);}
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_AilmentVicinityReceivedV1(std::uintptr_t gameBase,void* actor,std::uint32_t signal){return fate_signals::StockReceived(gameBase,reinterpret_cast<UP>(actor),signal);}

extern "C" __declspec(dllexport) void __cdecl EldenNR_ResolveDirectHitV1(UP actor,U32 attack,U32 domain,U32 flags,std::uint64_t at){resolve_observer::Legacy(actor,attack,domain,flags,at);}
#ifdef NATIVE_SELFTEST
#include "../source/ResolveHitObserverTests.h"
#include "../source/IroneyePoisonBurstFixtures.inc"
extern "C" int RunResolveHitObserverSelfTest(){const auto result=resolve_observer_tests::Run();return result?result:ironeye_poison::Fixtures();}
#endif
