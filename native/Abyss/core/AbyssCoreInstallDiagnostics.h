#pragma once
// Include after the Core Patch type. Capture while threads are paused, then
// report only after all successfully suspended threads have been resumed.
// This header never writes a patch or changes a protection/installation guard.
#include <array>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <windows.h>

namespace abyss_core_install {
inline constexpr std::size_t SnapshotBytes=64;
enum class FailureKind:std::uint32_t {None,PatchShape,PatchRead,PatchBytes,PatchProtect,VtableRead,VtableBytes,VtableProtect,ProtectionRestore};
struct Failure {
 FailureKind kind{FailureKind::None};
 std::uint32_t index{0xffffffffu};
 std::uintptr_t address{},allocationBase{},expectedPointer{},observedPointer{};
 std::size_t beforeBytes{},afterBytes{},capturedBytes{},firstMismatch{~std::size_t{0}};
 DWORD error{},state{},protection{},memoryType{};
 bool readSucceeded{};
 std::array<unsigned char,SnapshotBytes> expected{},observed{};
};
static_assert(std::is_trivially_copyable_v<Failure>);
inline const char* Name(FailureKind kind) noexcept {
 switch(kind){
  case FailureKind::PatchShape:return "patch_shape";
  case FailureKind::PatchRead:return "patch_read";
  case FailureKind::PatchBytes:return "patch_bytes";
  case FailureKind::PatchProtect:return "patch_protect";
  case FailureKind::VtableRead:return "vtable_read";
  case FailureKind::VtableBytes:return "vtable_bytes";
  case FailureKind::VtableProtect:return "vtable_protect";
  case FailureKind::ProtectionRestore:return "protection_restore";
  default:return "none";
 }
}
inline void MemoryInfo(Failure& f) noexcept {
 MEMORY_BASIC_INFORMATION info{};
 if(f.address&&VirtualQuery(reinterpret_cast<const void*>(f.address),&info,sizeof info)){
  f.allocationBase=reinterpret_cast<std::uintptr_t>(info.AllocationBase);
  f.state=info.State;f.protection=info.Protect;f.memoryType=info.Type;
 }
}
inline bool ReadSnapshot(Failure& f,const unsigned char* expected,std::size_t bytes) noexcept {
 f.capturedBytes=bytes<SnapshotBytes?bytes:SnapshotBytes;
 if(f.capturedBytes)memcpy(f.expected.data(),expected,f.capturedBytes);
 bool equal=false;
 __try {
  if(f.capturedBytes)memcpy(f.observed.data(),reinterpret_cast<const void*>(f.address),f.capturedBytes);
  // Compare the entire exact before vector, even when the log snapshot is capped.
  equal=memcmp(reinterpret_cast<const void*>(f.address),expected,bytes)==0;
  f.readSucceeded=true;
  if(!equal)for(std::size_t i=0;i<bytes;++i)if(reinterpret_cast<const unsigned char*>(f.address)[i]!=expected[i]){f.firstMismatch=i;break;}
 }__except(EXCEPTION_EXECUTE_HANDLER){f.error=GetExceptionCode();f.readSucceeded=false;}
 return equal;
}
template<class Patch>inline bool CheckPatch(const Patch& patch,std::uint32_t index,Failure& f) noexcept {
 Failure candidate{};candidate.index=index;candidate.address=patch.address;
 candidate.beforeBytes=patch.before.size();candidate.afterBytes=patch.after.size();
 if(!candidate.address||candidate.beforeBytes<5||candidate.beforeBytes!=candidate.afterBytes){
  candidate.kind=FailureKind::PatchShape;MemoryInfo(candidate);f=candidate;return false;
 }
 if(!ReadSnapshot(candidate,patch.before.data(),patch.before.size())){
  candidate.kind=candidate.readSucceeded?FailureKind::PatchBytes:FailureKind::PatchRead;
  MemoryInfo(candidate);f=candidate;return false;
 }
 return true;
}
template<class Patch>inline void CapturePatchProtect(const Patch& patch,std::uint32_t index,DWORD error,Failure& f) noexcept {
 Failure candidate{};candidate.kind=FailureKind::PatchProtect;candidate.index=index;candidate.address=patch.address;
 candidate.beforeBytes=patch.before.size();candidate.afterBytes=patch.after.size();
 (void)ReadSnapshot(candidate,patch.before.data(),patch.before.size());
 candidate.error=error;MemoryInfo(candidate);f=candidate;
}
inline bool CheckVtable(std::uintptr_t slot,std::uintptr_t expected,Failure& f) noexcept {
 Failure candidate{};candidate.address=slot;candidate.expectedPointer=expected;
 candidate.beforeBytes=candidate.afterBytes=sizeof(std::uintptr_t);
 const bool equal=ReadSnapshot(candidate,reinterpret_cast<const unsigned char*>(&expected),sizeof(expected));
 if(candidate.readSucceeded)memcpy(&candidate.observedPointer,candidate.observed.data(),sizeof(candidate.observedPointer));
 if(!equal){candidate.kind=candidate.readSucceeded?FailureKind::VtableBytes:FailureKind::VtableRead;MemoryInfo(candidate);f=candidate;return false;}
 return true;
}
inline void CaptureVtableProtect(std::uintptr_t slot,std::uintptr_t expected,DWORD error,Failure& f) noexcept {
 Failure candidate{};candidate.address=slot;candidate.expectedPointer=expected;
 candidate.beforeBytes=candidate.afterBytes=sizeof(std::uintptr_t);
 (void)ReadSnapshot(candidate,reinterpret_cast<const unsigned char*>(&expected),sizeof(expected));
 if(candidate.readSucceeded)memcpy(&candidate.observedPointer,candidate.observed.data(),sizeof(candidate.observedPointer));
 candidate.kind=FailureKind::VtableProtect;candidate.error=error;MemoryInfo(candidate);f=candidate;
}
inline void Hex(const std::array<unsigned char,SnapshotBytes>& bytes,std::size_t count,char (&out)[SnapshotBytes*2+1]) noexcept {
 constexpr char alphabet[]="0123456789ABCDEF";if(count>SnapshotBytes)count=SnapshotBytes;
 for(std::size_t n=0;n<count;++n){out[n*2]=alphabet[bytes[n]>>4];out[n*2+1]=alphabet[bytes[n]&15];}out[count*2]=0;
}
template<class Logger>inline void Report(const Failure& f,std::uintptr_t game,std::uintptr_t nrsc,Logger log) noexcept {
 if(f.kind==FailureKind::None)return;
 const char* module=f.allocationBase==game?"game":nrsc&&f.allocationBase==nrsc?"nrsc":"other";
 const auto base=f.allocationBase;char expected[SnapshotBytes*2+1]{},observed[SnapshotBytes*2+1]{};
 Hex(f.expected,f.capturedBytes,expected);Hex(f.observed,f.readSucceeded?f.capturedBytes:0,observed);
 log("INSTALL_PATCH_DETAIL|stage=%s|index=%u|module=%s|address=%llX|allocation=%llX|rva=%llX|before_bytes=%zu|after_bytes=%zu|readable=%u|first_mismatch=%zu|captured=%zu|expected=%s|observed=%s|error=%lu|state=%lX|protect=%lX|type=%lX|inspect_transaction_state",
  Name(f.kind),f.index,module,static_cast<unsigned long long>(f.address),static_cast<unsigned long long>(base),
  static_cast<unsigned long long>(base&&f.address>=base?f.address-base:0),f.beforeBytes,f.afterBytes,
  f.readSucceeded?1u:0u,f.firstMismatch,f.capturedBytes,expected,observed,f.error,f.state,f.protection,f.memoryType);
}
// Byte/read/shape failures are hard rejections. A protection failure permits a
// bounded retry only after no writes, complete restore and exact prefix readback.
// A generic INSTALL_REJECT message never authorizes a retry or an overwrite.
inline constexpr bool RetryAfterFailure(FailureKind kind,bool allBeforeStillMatch,bool bytesWritten,bool protectionRestored) noexcept {
 return !bytesWritten&&protectionRestored&&allBeforeStillMatch
  &&(kind==FailureKind::PatchProtect||kind==FailureKind::VtableProtect);
}
} // namespace abyss_core_install
