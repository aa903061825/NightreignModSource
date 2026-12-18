#define NOMINMAX
#include "abyss_native_murk_original.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <limits>
using namespace murk_original;
static CreditFn machine = nullptr;
static int calls = 0;
static int32_t lastAmount = 0;
static int32_t __fastcall counted(void* p, int32_t n) { ++calls; lastAmount=n; return machine(p,n); }
static void put32(void* p,size_t off,uint32_t v) { std::memcpy(static_cast<uint8_t*>(p)+off,&v,4); }
static uint32_t get32(void* p,size_t off) { uint32_t v; std::memcpy(&v,static_cast<uint8_t*>(p)+off,4); return v; }
static uint64_t get64(void* p,size_t off) { uint64_t v; std::memcpy(&v,static_cast<uint8_t*>(p)+off,8); return v; }
static constexpr size_t imageSize=kImageSize;
static uint8_t* fixture() {
  auto* m=static_cast<uint8_t*>(VirtualAlloc(nullptr,imageSize,MEM_RESERVE,PAGE_READWRITE));
  assert(m);
  assert(VirtualAlloc(m,0x1000,MEM_COMMIT,PAGE_READWRITE));
  assert(VirtualAlloc(m+0x1fd000,0x1000,MEM_COMMIT,PAGE_READWRITE));
  assert(VirtualAlloc(m+0x209000,0x1000,MEM_COMMIT,PAGE_READWRITE));
  assert(VirtualAlloc(m+(kGameDataManRva&~0xfff),0x1000,MEM_COMMIT,PAGE_READWRITE));
  auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(m); dos->e_magic=IMAGE_DOS_SIGNATURE; dos->e_lfanew=0x80;
  auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(m+0x80); nt->Signature=IMAGE_NT_SIGNATURE;
  nt->FileHeader.Machine=IMAGE_FILE_MACHINE_AMD64; nt->FileHeader.TimeDateStamp=kPeTimestamp; nt->FileHeader.SizeOfOptionalHeader=sizeof(IMAGE_OPTIONAL_HEADER64);
  nt->FileHeader.NumberOfSections=3; nt->OptionalHeader.Magic=IMAGE_NT_OPTIONAL_HDR64_MAGIC;
  nt->OptionalHeader.ImageBase=0x140000000ULL; nt->OptionalHeader.SizeOfImage=DWORD(imageSize);
  auto* sec=IMAGE_FIRST_SECTION(nt);
  std::memcpy(sec[0].Name,".text",5);sec[0].VirtualAddress=0x1000;sec[0].Misc.VirtualSize=0x2bb4b00;
  sec[0].Characteristics=IMAGE_SCN_MEM_EXECUTE|IMAGE_SCN_MEM_READ;
  std::memcpy(sec[1].Name,".data",5);sec[1].VirtualAddress=0x3c00000;sec[1].Misc.VirtualSize=0x10000;
  std::memcpy(sec[2].Name,".text",5);sec[2].VirtualAddress=0x4a94000;sec[2].Misc.VirtualSize=0x10000; sec[2].Characteristics=IMAGE_SCN_MEM_EXECUTE|IMAGE_SCN_MEM_READ;
  std::memcpy(m+kCreditRva,kCreditBytes.data(),kCreditBytes.size());
  std::memcpy(m+kAwardCallRva,kAwardCall.data(),kAwardCall.size());
  return m;
}
static void testImage() {
  auto* a=fixture();
  assert(ValidateMappedImage(a,imageSize,kExeSha256));
  auto hash=kExeSha256; hash[0]^=1; assert(!ValidateMappedImage(a,imageSize,hash));
  a[kCreditRva]^=1; assert(!ValidateMappedImage(a,imageSize,kExeSha256)); a[kCreditRva]^=1;
  a[kAwardCallRva+1]^=1; assert(!ValidateMappedImage(a,imageSize,kExeSha256)); a[kAwardCallRva+1]^=1;
  assert(VirtualFree(a,0,MEM_RELEASE));
  auto* b=fixture(); assert(ValidateMappedImage(b,imageSize,kExeSha256));
  assert(VirtualFree(b,0,MEM_RELEASE));
}
int main(int argc,char** argv) {
  testImage();
  // Optional argument: pinned installed game EXE path, read-only whole-file SHA check.
  if (argc>1) {
    std::wstring wide; int n=MultiByteToWideChar(CP_UTF8,0,argv[1],-1,nullptr,0);
    if (n>0) { wide.resize(n); MultiByteToWideChar(CP_UTF8,0,argv[1],-1,wide.data(),n); }
    auto* hashImage=fixture();
    assert(ValidateInstalledImage(wide.c_str(),hashImage,imageSize));
    assert(VirtualFree(hashImage,0,MEM_RELEASE));
  }
  void* code=VirtualAlloc(nullptr,0x1000,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);assert(code);
  std::memcpy(code,kCreditBytes.data(),kCreditBytes.size());DWORD old;
  assert(VirtualProtect(code,0x1000,PAGE_EXECUTE_READ,&old)); machine=reinterpret_cast<CreditFn>(code);
  auto* image=fixture();
  uint8_t manager[16]{}; uint8_t profile[0x210]{}; uint8_t foreign[0x210]{};
  *reinterpret_cast<void**>(manager+8)=profile;
  *reinterpret_cast<void**>(image+kGameDataManRva)=manager;
  Adapter adapter(reinterpret_cast<uintptr_t>(image),counted);
  const uintptr_t award=reinterpret_cast<uintptr_t>(image)+kAwardReturnRva;
  put32(profile,0xd0,100);put32(profile,0x198,3);
  assert(adapter.Arm({1,4.0,true})); calls=0;
  // An unavailable manager during loading must fail authorization safely and
  // still enter the original machine code exactly once with the same amount.
  *reinterpret_cast<void**>(image+kGameDataManRva)=reinterpret_cast<void*>(1);
  assert(adapter.Dispatch(profile,10,award)==10 && calls==1 && get32(profile,0xd0)==110);
  assert(!adapter.PollReceipt().applied);
  *reinterpret_cast<void**>(image+kGameDataManRva)=manager;
  put32(profile,0xd0,100);put32(profile,0x198,3);calls=0;
  assert(adapter.Dispatch(profile,100,award)==250 && calls==1);
  assert(get32(profile,0xd0)==350 && get64(profile,0x198)==253);
  auto r=adapter.PollReceipt();assert(r.applied && r.runGeneration==1 && r.originalAmount==100 && r.submittedAmount==250 && r.actualDelta==250 && r.balanceAfter==350);
  // Duplicate entry never applies a second bonus; base game's second invocation remains its own decision.
  assert(adapter.Dispatch(profile,10,award)==10 && calls==2 && get32(profile,0xd0)==360);
  assert(adapter.PollReceipt().actualDelta==250);
  adapter.Clear();assert(!adapter.PollReceipt().applied);
  put32(profile,0xd0,100);
  assert(adapter.Arm({2,0.0,true}));calls=0;
  assert(adapter.Dispatch(profile,100,award)==67 && calls==1 && get32(profile,0xd0)==167);
  r=adapter.PollReceipt();assert(r.applied && r.submittedAmount==67 && r.actualDelta==67);
  adapter.Clear();put32(profile,0xd0,100);
  assert(adapter.Arm({3,4.0,true}));calls=0;
  assert(adapter.Dispatch(profile,25,award+0x9b)==25 && calls==1 && !adapter.PollReceipt().applied); // relic conversion
  assert(adapter.Dispatch(profile,-10,award)==-10 && calls==2 && !adapter.PollReceipt().applied); // spending
  put32(foreign,0xd0,200);
  assert(adapter.Dispatch(foreign,10,award)==10 && calls==3 && get32(foreign,0xd0)==210);
  assert(adapter.Dispatch(profile,5,reinterpret_cast<uintptr_t>(image)+0xbf4f21)==5 && calls==4); // pickup
  assert(adapter.Dispatch(profile,5,reinterpret_cast<uintptr_t>(image)+0xfe2fee)==5 && calls==5); // script
  adapter.Clear();
  assert(!adapter.Arm({4,std::numeric_limits<double>::quiet_NaN(),true}));
  assert(!adapter.Arm({4,-1,true}));
  assert(!adapter.Arm({4,4,false}));
  assert(!adapter.Arm({3,4,true})); // no generation reuse
  put32(profile,0xd0,999999950);put32(profile,0x198,0xfffffff5u);
  assert(adapter.Arm({4,1e308,true}));calls=0;
  assert(adapter.Dispatch(profile,200,award)==49 && calls==1);
  assert(get32(profile,0xd0)==999999999 && get64(profile,0x198)==0xffffffffULL);
  r=adapter.PollReceipt();assert(!r.applied && r.submittedAmount==49 && r.actualDelta==49); // same capped delta as original
  adapter.Clear();
  put32(profile,0xd0,100);calls=0;
  assert(adapter.Arm({5,1.0,true}));
  assert(adapter.Dispatch(profile,20,award)==20 && calls==1 && get32(profile,0xd0)==120);
  r=adapter.PollReceipt();assert(!r.applied && r.actualDelta==20 && r.submittedAmount==20);
  adapter.Clear();
  put32(profile,0xd0,999999950);calls=0;
  assert(adapter.Arm({6,1.0,true}));
  assert(adapter.Dispatch(profile,100,award)==49 && calls==1 && lastAmount==100);
  r=adapter.PollReceipt();assert(!r.applied && r.submittedAmount==100 && r.actualDelta==49);
  adapter.Clear();
  put32(profile,0xd0,100);calls=0;
  assert(adapter.Arm({7,1.0,true}));
  assert(adapter.Dispatch(profile,std::numeric_limits<int32_t>::max(),award)==-100 && calls==1 &&
         lastAmount==std::numeric_limits<int32_t>::max() && get32(profile,0xd0)==0);
  assert(!adapter.PollReceipt().applied); // factor 1 preserves even original signed overflow
  adapter.Clear();
  put32(profile,0xd0,kMaxBalance);calls=0;
  assert(adapter.Arm({8,4.0,true}));
  assert(adapter.Dispatch(profile,20,award)==0 && calls==1 && get32(profile,0xd0)==kMaxBalance);
  assert(!adapter.PollReceipt().applied);
  adapter.Clear();
  put32(profile,0xd0,10);calls=0;
  assert(adapter.Dispatch(profile,3,award)==3 && calls==1 && get32(profile,0xd0)==13); // inactive exact forward
  assert(!adapter.PollReceipt().applied);
  // Exact original code also returns signed actual delta for a negative credit and saturates zero.
  assert(machine(profile,-100)==-13 && get32(profile,0xd0)==0);
  assert(VirtualFree(image,0,MEM_RELEASE));
  // True detour path in an isolated mapped-image fixture: an E8 at the original
  // award site returns into Hook at RVA 1FD82C, and Hook invokes the exact original RX leaf once.
  std::array<uint8_t*,2> mappedBases{fixture(),fixture()};
  assert(mappedBases[0] != mappedBases[1]);
  for (auto* mapped : mappedBases) {
  uint8_t mgr2[16]{}; uint8_t p2[0x210]{};
  *reinterpret_cast<void**>(mgr2+8)=p2;
  *reinterpret_cast<void**>(mapped+kGameDataManRva)=mgr2;
  assert(ValidateMappedImage(mapped,imageSize,kExeSha256));
  Adapter hooked(reinterpret_cast<uintptr_t>(mapped),counted);
  assert(hooked.Arm({1,4,true}) && hooked.Bind());
  put32(p2,0xd0,100); put32(p2,0x198,0); calls=0;
  const uint8_t subRsp[]={0x48,0x83,0xec,0x28,0x48,0xb9};
  std::memcpy(mapped+0x1fd814,subRsp,sizeof(subRsp));
  *reinterpret_cast<uint64_t*>(mapped+0x1fd81a)=reinterpret_cast<uint64_t>(p2);
  const uint8_t movEdx[]={0xba,0x64,0,0,0};
  std::memcpy(mapped+0x1fd822,movEdx,sizeof(movEdx));
  const uint8_t restore[]={0x48,0x83,0xc4,0x28,0xc3};
  std::memcpy(mapped+kAwardReturnRva,restore,sizeof(restore));
  const uint8_t absoluteJump[]={0xff,0x25,0,0,0,0};
  std::memcpy(mapped+kCreditRva,absoluteJump,sizeof(absoluteJump));
  *reinterpret_cast<uint64_t*>(mapped+kCreditRva+6)=reinterpret_cast<uint64_t>(&Adapter::Hook);
  DWORD oldStub,oldLeaf;
  assert(VirtualProtect(mapped+0x1fd000,0x1000,PAGE_EXECUTE_READ,&oldStub));
  assert(VirtualProtect(mapped+0x209000,0x1000,PAGE_EXECUTE_READ,&oldLeaf));
  auto syntheticResultCaller=reinterpret_cast<int32_t(*)()>(mapped+0x1fd814);
  assert(syntheticResultCaller()==250 && calls==1 && get32(p2,0xd0)==350 && get64(p2,0x198)==250);
  auto hr=hooked.PollReceipt();
  assert(hr.applied && hr.originalAmount==100 && hr.submittedAmount==250 && hr.actualDelta==250);
  assert(VirtualProtect(mapped+0x209000,0x1000,PAGE_READWRITE,&oldLeaf));
  std::memcpy(mapped+kCreditRva,kCreditBytes.data(),kCreditBytes.size());
  hooked.UnbindAfterDetourRemoved();
  assert(VirtualFree(mapped,0,MEM_RELEASE));
  }
  assert(VirtualFree(code,0,MEM_RELEASE));  std::puts("PASS: original x64 credit machine code executed; guarded adapter forwarded once per call; no live game invoked");
  return 0; // This fixture is also called as a normal function, not only as main.
}




