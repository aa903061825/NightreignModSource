#pragma once
#include "AbyssCoreInstallDiagnostics.h"
#include <vector>

namespace abyss_core_install {
struct WinApi {
 bool Protect(std::uintptr_t address,std::size_t size,DWORD access,DWORD& previous,DWORD& error) noexcept {
  if(VirtualProtect(reinterpret_cast<void*>(address),size,access,&previous))return true;
  error=GetLastError();return false;
 }
 void Write(std::uintptr_t address,const unsigned char* bytes,std::size_t size) noexcept {
  memcpy(reinterpret_cast<void*>(address),bytes,size);
  FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<const void*>(address),size);
 }
 void Publish(std::uintptr_t slot,std::uintptr_t target) noexcept {
  InterlockedExchangePointer(reinterpret_cast<void*volatile*>(slot),reinterpret_cast<void*>(target));
 }
};
struct Result {
 bool committed{},bytesWritten{},protectionRestored{true},allBeforeStillMatch{},retryable{};
 std::size_t protectedSites{},writtenSites{};
 Failure restoreFailure{};
};
template<class Patches>inline bool CheckAll(const Patches& patches,std::uintptr_t slot,std::uintptr_t expected,Failure& failure) noexcept {
 for(std::size_t n=0;n<patches.size();++n)if(!CheckPatch(patches[n],static_cast<std::uint32_t>(n),failure))return false;
 return !slot||CheckVtable(slot,expected,failure);
}
template<class Patches,class Api>inline bool Restore(const Patches& patches,const std::vector<DWORD>& protections,std::size_t count,
 std::uintptr_t slot,DWORD vtableProtection,bool vtableProtected,Failure& failure,Api& api) noexcept {
 bool ok=true;DWORD previous{},error{};
 // A later patch on the same page observes the earlier temporary RWX state.
 // Reverse order restores that temporary state first and original state last.
 if(vtableProtected&&!api.Protect(slot,sizeof(std::uintptr_t),vtableProtection,previous,error)){
  Failure f{};f.kind=FailureKind::ProtectionRestore;f.address=slot;f.error=error;MemoryInfo(f);failure=f;ok=false;
 }
 for(std::size_t n=count;n>0;--n){const auto index=n-1;const auto& patch=patches[index];
  if(!api.Protect(patch.address,patch.before.size(),protections[index],previous,error)){
   Failure f{};f.kind=FailureKind::ProtectionRestore;f.index=static_cast<std::uint32_t>(index);f.address=patch.address;
   f.beforeBytes=patch.before.size();f.afterBytes=patch.after.size();f.error=error;MemoryInfo(f);failure=f;ok=false;
  }
 }
 return ok;
}
// Caller must retain the provider install lock, quiesce every participating
// thread with the existing exact RIP ranges, and allocate protections BEFORE
// suspending threads. Reuse this prepared plan; never run optional Prepare again.
template<class Patches,class Api>inline Result Commit(const Patches& patches,std::uintptr_t slot,std::uintptr_t expected,std::uintptr_t target,
 std::vector<DWORD>& protections,Failure& failure,Api& api) noexcept {
 Result result{};failure={};
 if(protections.size()!=patches.size()||(slot&&!target)||(!slot&&target)){failure.kind=FailureKind::PatchShape;return result;}
 if(!CheckAll(patches,slot,expected,failure))return result;
 DWORD oldVtable{},error{};bool vtableProtected=false;
 for(std::size_t n=0;n<patches.size();++n){const auto& patch=patches[n];
  if(!api.Protect(patch.address,patch.before.size(),PAGE_EXECUTE_READWRITE,protections[n],error)){
   CapturePatchProtect(patch,static_cast<std::uint32_t>(n),error,failure);break;
  }
  ++result.protectedSites;
 }
 if(result.protectedSites==patches.size()){
  vtableProtected=!slot||api.Protect(slot,sizeof(std::uintptr_t),PAGE_READWRITE,oldVtable,error);
  if(!vtableProtected)CaptureVtableProtect(slot,expected,error,failure);
 }
 if(vtableProtected){
  // All exact prefixes and the vtable were checked under the same quiescence;
  // no bytes are copied until every required page protection succeeds.
  for(const auto& patch:patches){api.Write(patch.address,patch.after.data(),patch.after.size());++result.writtenSites;}
  if(slot)api.Publish(slot,target);result.committed=result.bytesWritten=true;
 }
 result.protectionRestored=Restore(patches,protections,result.protectedSites,slot,oldVtable,slot&&vtableProtected,result.restoreFailure,api);
 if(!result.protectionRestored&&failure.kind==FailureKind::None)failure=result.restoreFailure;
 if(!result.bytesWritten&&result.protectionRestored){Failure current{};
  result.allBeforeStillMatch=CheckAll(patches,slot,expected,current);
  if(!result.allBeforeStillMatch)failure=current;
  result.retryable=RetryAfterFailure(failure.kind,result.allBeforeStillMatch,false,true);
 }
 return result;
}
template<class Patches>inline Result Commit(const Patches& patches,std::uintptr_t slot,std::uintptr_t expected,std::uintptr_t target,
 std::vector<DWORD>& protections,Failure& failure) noexcept {
 WinApi api{};return Commit(patches,slot,expected,target,protections,failure,api);
}
} // namespace abyss_core_install
