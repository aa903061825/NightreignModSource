#pragma once
// Local, fixed-game ABI shared only by the maintained RevenantFix and Rogue Core.
// No game state, ownership, save data or packet format crosses this interface.
#include <windows.h>
#include <cstdint>
#include <cstdio>
namespace eldennr_effect_interop {
inline constexpr std::uint32_t Version=1;
inline constexpr std::uintptr_t ApplyRva=0x3C7FD0;
using BeforeFn=std::uint32_t(__cdecl*)(void*,std::uint32_t,std::uint8_t);
using AfterFn=void(__cdecl*)(void*,std::uint32_t,std::uint8_t,std::uint32_t,std::uint8_t);
struct Observer {
 std::uint32_t size{},version{};
 std::uintptr_t gameBase{};
 BeforeFn before{};
 AfterFn after{};
};
static_assert(sizeof(Observer)==32);
using ReadyFn=std::uint32_t(__cdecl*)();
using RegisterFn=std::uint32_t(__cdecl*)(const Observer*);
inline bool Valid(const Observer& o,std::uintptr_t gameBase) noexcept {
 return o.size==sizeof(Observer)&&o.version==Version&&o.gameBase==gameBase&&gameBase&&o.before&&o.after;
}
// Keep this lock through Core's final guarded write, not merely patch preparation.
// The RF owner holds the same process-specific lock around its actual installation.
class InstallLock {
 HANDLE handle_{};bool acquired_{};
public:
 InstallLock() noexcept {
  wchar_t name[112]{};
  swprintf_s(name,L"Local\\EldenNR_EffectApply_3C7FD0_v1_%lu",GetCurrentProcessId());
  handle_=CreateMutexW(nullptr,FALSE,name);
  if(handle_){const DWORD s=WaitForSingleObject(handle_,15000);acquired_=s==WAIT_OBJECT_0||s==WAIT_ABANDONED;}
 }
 ~InstallLock(){if(acquired_)ReleaseMutex(handle_);if(handle_)CloseHandle(handle_);}
 InstallLock(const InstallLock&)=delete;InstallLock& operator=(const InstallLock&)=delete;
 explicit operator bool() const noexcept {return acquired_;}
};
}
