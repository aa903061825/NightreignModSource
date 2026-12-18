#pragma once
#include "EffectApplyInterop.h"
namespace revenantfix::internal {
inline volatile LONG g_rogue_effect_hook_ready=0;
inline SRWLOCK g_rogue_observer_lock=SRWLOCK_INIT;
inline eldennr_effect_interop::Observer g_rogue_observer_storage{};
inline void* volatile g_rogue_observer_published=nullptr;
inline volatile LONG g_rogue_observer_fault_logged=0;
extern "C" __declspec(dllexport) inline uint32_t __cdecl EldenNR_RevenantEffectHookReadyV1() {
 return InterlockedCompareExchange(&g_rogue_effect_hook_ready,0,0)==1?1u:0u;
}
extern "C" __declspec(dllexport) inline uint32_t __cdecl EldenNR_RegisterCoreEffectObserverV1(const eldennr_effect_interop::Observer* supplied) {
 if(!supplied||!EldenNR_RevenantEffectHookReadyV1())return 0;
 eldennr_effect_interop::Observer o{};
 __try{o=*supplied;}__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
 if(!eldennr_effect_interop::Valid(o,g_game_base))return 0;
 const HMODULE expected=GetModuleHandleW(L"NightreignRoguelikeCore.dll");HMODULE beforeModule{},afterModule{};
 if(!expected||!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(o.before),&beforeModule)
  ||!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(o.after),&afterModule)
  ||beforeModule!=expected||afterModule!=expected)return 0;
 AcquireSRWLockExclusive(&g_rogue_observer_lock);
 const auto* previous=static_cast<const eldennr_effect_interop::Observer*>(InterlockedCompareExchangePointer(&g_rogue_observer_published,nullptr,nullptr));
 uint32_t result=0;
 if(!previous){g_rogue_observer_storage=o;InterlockedExchangePointer(&g_rogue_observer_published,&g_rogue_observer_storage);result=1;}
 else if(previous->before==o.before&&previous->after==o.after&&previous->gameBase==o.gameBase)result=2;
 ReleaseSRWLockExclusive(&g_rogue_observer_lock);
 if(result)Log("ROGUE_EFFECT_INTEROP_V1 observer_registered result=%u single_native_entry=1 original_caller_retained=1",result);
 return result;
}
struct RogueEffectObservation {const eldennr_effect_interop::Observer* observer{};uint32_t token{};};
inline RogueEffectObservation BeginRogueEffectObservation(void* entity,uint32_t effect,uint8_t mode) noexcept {
 RogueEffectObservation call{};
 const auto* observer=static_cast<const eldennr_effect_interop::Observer*>(InterlockedCompareExchangePointer(&g_rogue_observer_published,nullptr,nullptr));
 if(observer){__try{call.token=observer->before(entity,effect,mode);call.observer=observer;}
  __except(EXCEPTION_EXECUTE_HANDLER){if(!InterlockedExchange(&g_rogue_observer_fault_logged,1))LogWarn("ROGUE_EFFECT_INTEROP_V1 before_fault native_call_preserved=1");}}
 return call;
}
inline void EndRogueEffectObservation(const RogueEffectObservation& call,void* entity,uint32_t effect,uint8_t mode,bool completed) noexcept {
 if(call.observer){__try{call.observer->after(entity,effect,mode,call.token,completed?1u:0u);}
  __except(EXCEPTION_EXECUTE_HANDLER){if(!InterlockedExchange(&g_rogue_observer_fault_logged,1))LogWarn("ROGUE_EFFECT_INTEROP_V1 after_fault native_result_preserved=1");}}
}
}
