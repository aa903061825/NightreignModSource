#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "Budget.h"
#include "LuaHeap.h"
#include "GfxHeap.h"
#include "WwiseHeap.h"
#include "MainHeap.h"
#include "ShaderDedupe.h"
#include <thread>
#include <map>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <stdexcept>
#include <atomic>
#include <cstddef>
static void Check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
// Stand-in for the game's blob create 211a660: same layout (+0 data, +0x10 size, +0x18 allocator, +0x20 refcount = 1).
struct FakeBlob{void* data;void* dataAllocator;size_t size;void* allocator;LONG ref;};
static_assert(offsetof(FakeBlob,size)==ShaderDedupe::SizeOffset&&offsetof(FakeBlob,allocator)==ShaderDedupe::AllocatorOffset&&offsetof(FakeBlob,ref)==ShaderDedupe::RefOffset,"blob layout");
static std::atomic<long> fakeCreates;
static uint8_t FakeCreate(void** out,const void* data,size_t size,void*,void*){
 auto* f=new FakeBlob{malloc(size),nullptr,size,reinterpret_cast<void*>(0x1234),1};memcpy(f->data,data,size);*out=f;++fakeCreates;return 0;
}
static uint8_t FailCreate(void** out,const void*,size_t,void*,void*){*out=nullptr;++fakeCreates;return 9;}
int wmain(int argc,wchar_t** argv){try{
 Check(argc==3,"real EXE and DLL required");char hash[65]{};Check(HavokCapacity::FileSha256(argv[1],hash),"hash input");Check(!strcmp(hash,HavokCapacity::GameSha256),"exact input hash");
 HANDLE f=CreateFileW(argv[1],GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);Check(f!=INVALID_HANDLE_VALUE,"open input");DWORD size=GetFileSize(f,nullptr),got=0;std::vector<unsigned char> raw(size);Check(ReadFile(f,raw.data(),size,&got,nullptr)&&got==size,"read input");CloseHandle(f);
 auto* b=static_cast<unsigned char*>(VirtualAlloc(nullptr,HavokCapacity::ImageBytes,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));Check(b!=nullptr,"allocate inert map");
 auto* d=reinterpret_cast<IMAGE_DOS_HEADER*>(raw.data());auto* n=reinterpret_cast<IMAGE_NT_HEADERS64*>(raw.data()+d->e_lfanew);memcpy(b,raw.data(),n->OptionalHeader.SizeOfHeaders);auto* sections=IMAGE_FIRST_SECTION(n);
 for(unsigned i=0;i<n->FileHeader.NumberOfSections;++i)memcpy(b+sections[i].VirtualAddress,raw.data()+sections[i].PointerToRawData,sections[i].SizeOfRawData);
 // Relocate only the absolute heap-name pointers that the LUA name validator reads (as havok-capacity/Tests.cpp).
 for(size_t i=0;i<30;++i){auto* p=reinterpret_cast<uintptr_t*>(b+LuaHeap::NameTableRva+i*8);*p=reinterpret_cast<uintptr_t>(b)+(*p-n->OptionalHeader.ImageBase);}
 const std::vector<unsigned char> before(b,b+HavokCapacity::ImageBytes);auto call=[&](HksGcBudget::Result expected){Check(HksGcBudget::Apply(b,HavokCapacity::ImageBytes,hash)==expected,HksGcBudget::Name(expected));};
 DWORD prior=0,ignored=0;Check(VirtualProtect(b+HksGcBudget::CodeRva,31,PAGE_EXECUTE_READ,&prior),"make code RX");call(HksGcBudget::Result::Applied);
 Check(*reinterpret_cast<uint32_t*>(b+HksGcBudget::LargeRva)==4000&&*reinterpret_cast<uint32_t*>(b+HksGcBudget::SmallRva)==400,"both operands doubled");
 for(size_t i=0;i<before.size();++i)if(!(i>=HksGcBudget::LargeRva&&i<HksGcBudget::LargeRva+4)&&!(i>=HksGcBudget::SmallRva&&i<HksGcBudget::SmallRva+4))Check(b[i]==before[i],"only two operand spans may change");
 MEMORY_BASIC_INFORMATION m{};Check(VirtualQuery(b+HksGcBudget::CodeRva,&m,sizeof(m))&&m.Protect==PAGE_EXECUTE_READ,"RX restored");call(HksGcBudget::Result::AlreadyPatched);
 Check(VirtualProtect(b+HksGcBudget::CodeRva,31,PAGE_READWRITE,&ignored),"restore fixture RW");memcpy(b,before.data(),before.size());
 Check(HksGcBudget::Apply(b,before.size(),"unknown")==HksGcBudget::Result::Hash,"bad hash refused");
 Check(HksGcBudget::Apply(b,1,hash)==HksGcBudget::Result::Image,"short map refused");
 b[HksGcBudget::CodeRva]^=1;call(HksGcBudget::Result::Code);b[HksGcBudget::CodeRva]^=1;
 b[HksGcBudget::SmallRva]^=1;call(HksGcBudget::Result::Code);b[HksGcBudget::SmallRva]^=1;
 b[0x1698604]^=1;call(HksGcBudget::Result::Code);b[0x1698604]^=1;
 *reinterpret_cast<uintptr_t*>(b+HavokCapacity::HeapRva)=1;call(HksGcBudget::Result::Late);*reinterpret_cast<uintptr_t*>(b+HavokCapacity::HeapRva)=0;
 *reinterpret_cast<uint64_t*>(b+HavokCapacity::BudgetRva)=HavokCapacity::ExpandedBytes;call(HksGcBudget::Result::Capacity);*reinterpret_cast<uint64_t*>(b+HavokCapacity::BudgetRva)=HavokCapacity::OriginalBytes;
 Check(!memcmp(b,before.data(),before.size()),"refusals preserve image");
 // LUA heap capacity: only the four profile qwords change, 20 -> 64 MiB.
 auto lua=[&](LuaHeap::Result expected){Check(LuaHeap::ApplyCapacity(b,HavokCapacity::ImageBytes,hash)==expected,LuaHeap::Name(expected));};
 auto guard=[&](LuaHeap::Result expected){Check(LuaHeap::ApplyFreeGuard(b,HavokCapacity::ImageBytes,hash)==expected,LuaHeap::Name(expected));};
 auto inBudget=[](size_t i){for(size_t p=0;p<LuaHeap::Profiles;++p){const size_t a=LuaHeap::BudgetTableRva+8*(p*LuaHeap::ProfileStride+LuaHeap::LuaIndex);if(i>=a&&i<a+8)return true;}return false;};
 auto budget=[&](size_t p){return reinterpret_cast<uint64_t*>(b+LuaHeap::BudgetTableRva+8*(p*LuaHeap::ProfileStride+LuaHeap::LuaIndex));};
 for(size_t p=0;p<LuaHeap::Profiles;++p)Check(*budget(p)==LuaHeap::OriginalBytes,"actual LUA budget is 20 MiB in every profile");
 lua(LuaHeap::Result::Applied);
 for(size_t p=0;p<LuaHeap::Profiles;++p)Check(*budget(p)==LuaHeap::ExpandedBytes,"LUA budget 64 MiB in every profile");
 for(size_t i=0;i<before.size();++i)if(!inBudget(i))Check(b[i]==before[i],"only the four LUA budget qwords may change");
 Check(*reinterpret_cast<uint64_t*>(b+HavokCapacity::BudgetRva)==HavokCapacity::OriginalBytes,"HAVOK budget untouched");
 lua(LuaHeap::Result::AlreadyPatched);memcpy(b,before.data(),before.size());
 *budget(2)=LuaHeap::ExpandedBytes;lua(LuaHeap::Result::Applied);memcpy(b,before.data(),before.size());
 Check(LuaHeap::ApplyCapacity(b,before.size(),"unknown")==LuaHeap::Result::Hash,"LUA bad hash refused");
 Check(LuaHeap::ApplyCapacity(b,1,hash)==LuaHeap::Result::Image,"LUA short map refused");
 reinterpret_cast<uint64_t*>(b+LuaHeap::HeapRva)[1]=1;lua(LuaHeap::Result::Late);reinterpret_cast<uint64_t*>(b+LuaHeap::HeapRva)[1]=0;
 reinterpret_cast<uint64_t*>(b+LuaHeap::HeapRva)[2]=1;lua(LuaHeap::Result::Late);reinterpret_cast<uint64_t*>(b+LuaHeap::HeapRva)[2]=0;
 *budget(3)+=1;lua(LuaHeap::Result::Budget);*budget(3)-=1;
 b[LuaHeap::CreateRva+20]^=1;lua(LuaHeap::Result::Code);b[LuaHeap::CreateRva+20]^=1;
 b[0xf654c9]^=1;lua(LuaHeap::Result::Code);b[0xf654c9]^=1;
 *reinterpret_cast<uintptr_t*>(b+LuaHeap::NameTableRva+LuaHeap::LuaIndex*8)+=16;lua(LuaHeap::Result::Name);*reinterpret_cast<uintptr_t*>(b+LuaHeap::NameTableRva+LuaHeap::LuaIndex*8)-=16;
 Check(!memcmp(b,before.data(),before.size()),"LUA capacity refusals preserve image");
 // Free guard: exactly two displacement bytes, matching the CrashAnalyzer lua50 fixture's candidate branch.
 Check(b[LuaHeap::GrowBranchRva-1]==0x74&&b[LuaHeap::GrowBranchRva]==0x19&&b[LuaHeap::ResizeBranchRva-1]==0x74&&b[LuaHeap::ResizeBranchRva]==0x15,"original failure branches");
 Check(VirtualProtect(b+LuaHeap::GrowBranchRva,1,PAGE_EXECUTE_READ,&prior)&&VirtualProtect(b+LuaHeap::ResizeBranchRva,1,PAGE_EXECUTE_READ,&ignored),"make Lua code RX");
 guard(LuaHeap::Result::Applied);
 Check(b[LuaHeap::GrowBranchRva]==0x2b&&b[LuaHeap::ResizeBranchRva]==0x27,"branches to the existing error checks");
 Check(LuaHeap::GrowBranchRva+1+0x2b==0x22d0793&&LuaHeap::ResizeBranchRva+1+0x27==0x22d086a,"targets 22d0793/22d086a");
 Check(b[0x22d0793]==0x48&&b[0x22d0794]==0x85&&b[0x22d0795]==0xff&&b[0x22d086a]==0x48&&b[0x22d086b]==0x85&&b[0x22d086c]==0xf6,"targets are the null checks before error 4");
 for(size_t i=0;i<before.size();++i)if(i!=LuaHeap::GrowBranchRva&&i!=LuaHeap::ResizeBranchRva)Check(b[i]==before[i],"only two branch bytes may change");
 Check(VirtualQuery(b+LuaHeap::GrowBranchRva,&m,sizeof(m))&&m.Protect==PAGE_EXECUTE_READ&&VirtualQuery(b+LuaHeap::ResizeBranchRva,&m,sizeof(m))&&m.Protect==PAGE_EXECUTE_READ,"Lua RX restored");
 guard(LuaHeap::Result::AlreadyPatched);
 Check(VirtualProtect(b+LuaHeap::GrowBranchRva,1,PAGE_READWRITE,&ignored)&&VirtualProtect(b+LuaHeap::ResizeBranchRva,1,PAGE_READWRITE,&ignored),"restore Lua fixture RW");
 b[LuaHeap::ResizeBranchRva]=0x15;guard(LuaHeap::Result::Applied);memcpy(b,before.data(),before.size());
 Check(LuaHeap::ApplyFreeGuard(b,before.size(),"unknown")==LuaHeap::Result::Hash,"guard bad hash refused");
 b[LuaHeap::GrowBranchRva]=0x20;guard(LuaHeap::Result::Code);b[LuaHeap::GrowBranchRva]=0x19;
 b[LuaHeap::ResizeBranchRva]=0x20;guard(LuaHeap::Result::Code);b[LuaHeap::ResizeBranchRva]=0x15;
 b[LuaHeap::GrowRva+0x30]^=1;guard(LuaHeap::Result::Code);b[LuaHeap::GrowRva+0x30]^=1;
 b[LuaHeap::ResizeRva+0x30]^=1;guard(LuaHeap::Result::Code);b[LuaHeap::ResizeRva+0x30]^=1;
 b[LuaHeap::ResizeStubRva+3]^=1;guard(LuaHeap::Result::Code);b[LuaHeap::ResizeStubRva+3]^=1;
 Check(!memcmp(b,before.data(),before.size()),"guard refusals preserve image");
 // Counter reader: uncreated heap is invalid; a populated layout reads used/live/largest bin.
 Check(!LuaHeap::Read(b).valid,"uncreated LUA heap not sampled");
 auto* heap=reinterpret_cast<uint64_t*>(b+LuaHeap::HeapRva);heap[0]=(1ull<<13)|(1ull<<20);heap[1]=0x10000;heap[2]=0x10000+LuaHeap::ExpandedBytes;heap[3]=48ull<<20;heap[4]=777;
 const auto sample=LuaHeap::Read(b);
 Check(sample.valid&&sample.total==LuaHeap::ExpandedBytes&&sample.used==(16ull<<20)&&sample.live==777&&sample.largestFreeLog2==20,"heap counters");
 heap[3]=LuaHeap::ExpandedBytes+1;Check(!LuaHeap::Read(b).valid,"free above total rejected");
 memcpy(b,before.data(),before.size());
 // GFX heap capacity: only the row 0 GFX qword changes, 2560 -> 3072/3584 MiB.
 auto* gfxSlot=reinterpret_cast<uint64_t*>(b+GfxHeap::BudgetTableRva+8*GfxHeap::GfxIndex);
 const size_t gfxAt=GfxHeap::BudgetTableRva+8*GfxHeap::GfxIndex;
 Check(*gfxSlot==GfxHeap::OriginalBytes,"actual GFX budget is 2560 MiB");
 Check(*reinterpret_cast<uint64_t*>(b+GfxHeap::BudgetTableRva+8*(30+GfxHeap::GfxIndex))==(4096ull<<20),"Win64Debug GFX is 4096 MiB");
 auto gfx=[&](uint64_t target,GfxHeap::Result expected){Check(GfxHeap::ApplyCapacity(b,HavokCapacity::ImageBytes,hash,target)==expected,GfxHeap::Name(expected));};
 gfx(GfxHeap::HighBytes,GfxHeap::Result::Applied);Check(*gfxSlot==GfxHeap::HighBytes,"GFX 3584 MiB");
 for(size_t i=0;i<before.size();++i)if(i<gfxAt||i>=gfxAt+8)Check(b[i]==before[i],"only the GFX budget qword may change");
 gfx(GfxHeap::HighBytes,GfxHeap::Result::AlreadyPatched);gfx(GfxHeap::MidBytes,GfxHeap::Result::Budget);
 memcpy(b,before.data(),before.size());
 gfx(GfxHeap::MidBytes,GfxHeap::Result::Applied);Check(*gfxSlot==GfxHeap::MidBytes,"GFX 3072 MiB");memcpy(b,before.data(),before.size());
 gfx(GfxHeap::OriginalBytes,GfxHeap::Result::Budget);gfx(4096ull<<20,GfxHeap::Result::Budget);
 Check(GfxHeap::ApplyCapacity(b,before.size(),"unknown",GfxHeap::HighBytes)==GfxHeap::Result::Hash,"GFX bad hash refused");
 Check(GfxHeap::ApplyCapacity(b,1,hash,GfxHeap::HighBytes)==GfxHeap::Result::Image,"GFX short map refused");
 reinterpret_cast<uint64_t*>(b+GfxHeap::OwnerRva)[2]=1;gfx(GfxHeap::HighBytes,GfxHeap::Result::Late);reinterpret_cast<uint64_t*>(b+GfxHeap::OwnerRva)[2]=0;
 *gfxSlot+=1;gfx(GfxHeap::HighBytes,GfxHeap::Result::Budget);*gfxSlot-=1;
 b[GfxHeap::CreateRva+20]^=1;gfx(GfxHeap::HighBytes,GfxHeap::Result::Code);b[GfxHeap::CreateRva+20]^=1;
 b[GfxHeap::CreateRva+3]^=1;gfx(GfxHeap::HighBytes,GfxHeap::Result::Code);b[GfxHeap::CreateRva+3]^=1;
 *reinterpret_cast<uintptr_t*>(b+GfxHeap::NameTableRva+GfxHeap::GfxIndex*8)+=16;gfx(GfxHeap::HighBytes,GfxHeap::Result::Name);*reinterpret_cast<uintptr_t*>(b+GfxHeap::NameTableRva+GfxHeap::GfxIndex*8)-=16;
 Check(!memcmp(b,before.data(),before.size()),"GFX refusals preserve image");
 // MO_WWISE heap capacity: only the row 0 MO_WWISE qword changes, 181 -> 256 MiB; GFX and MO_WWISE raises are independent.
 {
  auto* slot=reinterpret_cast<uint64_t*>(b+WwiseHeap::BudgetTableRva+8*WwiseHeap::WwiseIndex);
  const size_t at=WwiseHeap::BudgetTableRva+8*WwiseHeap::WwiseIndex;
  Check(*slot==WwiseHeap::OriginalBytes,"actual MO_WWISE budget is 181 MiB");
  Check(!memcmp(reinterpret_cast<const void*>(*reinterpret_cast<uintptr_t*>(b+WwiseHeap::NameTableRva+8*WwiseHeap::WwiseIndex)),L"MO_WWISE",18),"name index 12 is MO_WWISE");
  auto ww=[&](WwiseHeap::Result expected){Check(WwiseHeap::ApplyCapacity(b,HavokCapacity::ImageBytes,hash)==expected,WwiseHeap::Name(expected));};
  ww(WwiseHeap::Result::Applied);Check(*slot==WwiseHeap::TargetBytes,"MO_WWISE 256 MiB");
  for(size_t i=0;i<before.size();++i)if(i<at||i>=at+8)Check(b[i]==before[i],"only the MO_WWISE budget qword may change");
  ww(WwiseHeap::Result::AlreadyPatched);
  gfx(GfxHeap::HighBytes,GfxHeap::Result::Applied);Check(*slot==WwiseHeap::TargetBytes&&*gfxSlot==GfxHeap::HighBytes,"GFX and MO_WWISE together");
  memcpy(b,before.data(),before.size());
  Check(WwiseHeap::ApplyCapacity(b,before.size(),"unknown")==WwiseHeap::Result::Hash,"MO_WWISE bad hash refused");
  Check(WwiseHeap::ApplyCapacity(b,1,hash)==WwiseHeap::Result::Image,"MO_WWISE short map refused");
  reinterpret_cast<uint64_t*>(b+WwiseHeap::OwnerRva)[2]=1;ww(WwiseHeap::Result::Late);reinterpret_cast<uint64_t*>(b+WwiseHeap::OwnerRva)[2]=0;
  *slot+=1;ww(WwiseHeap::Result::Budget);*slot-=1;
  b[WwiseHeap::CreateRva+20]^=1;ww(WwiseHeap::Result::Code);b[WwiseHeap::CreateRva+20]^=1;
  b[WwiseHeap::CreateRva+3]^=1;ww(WwiseHeap::Result::Code);b[WwiseHeap::CreateRva+3]^=1;
  b[0xf65450+5]^=1;ww(WwiseHeap::Result::Code);b[0xf65450+5]^=1;
  *reinterpret_cast<uintptr_t*>(b+WwiseHeap::NameTableRva+WwiseHeap::WwiseIndex*8)+=2;ww(WwiseHeap::Result::Name);*reinterpret_cast<uintptr_t*>(b+WwiseHeap::NameTableRva+WwiseHeap::WwiseIndex*8)-=2;
  Check(!memcmp(b,before.data(),before.size()),"MO_WWISE refusals preserve image");
  // Counters as the live heap keeps them (owner +0x10 base, +0x18 vtable, +0x28 total, +0x30 free, +0x38 live).
  auto* o=reinterpret_cast<uint64_t*>(b+WwiseHeap::OwnerRva);
  Check(!WwiseHeap::Read(b).valid,"no sample before the heap exists");
  o[2]=0x7ff000000000;o[3]=reinterpret_cast<uintptr_t>(b+WwiseHeap::WrapperVtableRva);o[5]=WwiseHeap::TargetBytes;o[6]=WwiseHeap::TargetBytes-(151ull<<20);o[7]=125868;
  const auto ws=WwiseHeap::Read(b);
  Check(ws.valid&&ws.total==WwiseHeap::TargetBytes&&ws.used==(151ull<<20)&&ws.live==125868,"MO_WWISE counters");
  o[3]=reinterpret_cast<uintptr_t>(b+GfxHeap::WrapperVtableRva);Check(!WwiseHeap::Read(b).valid,"other heap type rejected");
  o[3]=reinterpret_cast<uintptr_t>(b+WwiseHeap::WrapperVtableRva);o[6]=o[5]+1;Check(!WwiseHeap::Read(b).valid,"MO_WWISE free above total rejected");
  memcpy(b,before.data(),before.size());
 }
 // MAIN heap capacity: only the row 0 MAIN qword changes, 1526 -> 2048/3062 MiB; independent of GFX and MO_WWISE.
 {
  auto* slot=reinterpret_cast<uint64_t*>(b+MainHeap::BudgetTableRva+8*MainHeap::MainIndex);
  const size_t at=MainHeap::BudgetTableRva+8*MainHeap::MainIndex;
  Check(*slot==MainHeap::OriginalBytes,"actual MAIN budget is 1526 MiB");
  Check(*reinterpret_cast<uint64_t*>(b+MainHeap::BudgetTableRva+8*30)==MainHeap::HighBytes,"Win64Debug MAIN is 3062 MiB (大内存模式)");
  Check(!memcmp(reinterpret_cast<const void*>(*reinterpret_cast<uintptr_t*>(b+MainHeap::NameTableRva)),L"MAIN",10),"name index 0 is MAIN");
  Check(*reinterpret_cast<const uint32_t*>(b+MainHeap::CreateRva+0x2e)==MainHeap::OwnerRva-(MainHeap::CreateRva+0x32),"creation site keeps the owner in r15");
  Check(*reinterpret_cast<const uint32_t*>(b+0xabdc6+3)==MainHeap::OwnerRva+0x18-0xabdcd&&*reinterpret_cast<const uint32_t*>(b+0xabdd2+3)==MainHeap::WrapperVtableRva-0xabdd9,"static ctor writes the MAIN wrapper vtable");
  auto mh=[&](uint64_t target,MainHeap::Result expected){Check(MainHeap::ApplyCapacity(b,HavokCapacity::ImageBytes,hash,target)==expected,MainHeap::Name(expected));};
  mh(MainHeap::HighBytes,MainHeap::Result::Applied);Check(*slot==MainHeap::HighBytes,"MAIN 3062 MiB");
  for(size_t i=0;i<before.size();++i)if(i<at||i>=at+8)Check(b[i]==before[i],"only the MAIN budget qword may change");
  mh(MainHeap::HighBytes,MainHeap::Result::AlreadyPatched);mh(MainHeap::MidBytes,MainHeap::Result::Budget);
  memcpy(b,before.data(),before.size());
  mh(MainHeap::MidBytes,MainHeap::Result::Applied);Check(*slot==MainHeap::MidBytes,"MAIN 2048 MiB");
  gfx(GfxHeap::HighBytes,GfxHeap::Result::Applied);
  Check(WwiseHeap::ApplyCapacity(b,HavokCapacity::ImageBytes,hash)==WwiseHeap::Result::Applied,"MO_WWISE with MAIN");
  Check(*slot==MainHeap::MidBytes&&*gfxSlot==GfxHeap::HighBytes,"MAIN, GFX and MO_WWISE together");
  memcpy(b,before.data(),before.size());
  mh(MainHeap::OriginalBytes,MainHeap::Result::Budget);mh(2560ull<<20,MainHeap::Result::Budget);
  Check(MainHeap::ApplyCapacity(b,before.size(),"unknown",MainHeap::HighBytes)==MainHeap::Result::Hash,"MAIN bad hash refused");
  Check(MainHeap::ApplyCapacity(b,1,hash,MainHeap::HighBytes)==MainHeap::Result::Image,"MAIN short map refused");
  reinterpret_cast<uint64_t*>(b+MainHeap::OwnerRva)[2]=1;mh(MainHeap::HighBytes,MainHeap::Result::Late);reinterpret_cast<uint64_t*>(b+MainHeap::OwnerRva)[2]=0;
  *reinterpret_cast<uint64_t*>(b+MainHeap::InterfaceRva)=1;mh(MainHeap::HighBytes,MainHeap::Result::Late);*reinterpret_cast<uint64_t*>(b+MainHeap::InterfaceRva)=0;
  *slot+=1;mh(MainHeap::HighBytes,MainHeap::Result::Budget);*slot-=1;
  b[MainHeap::CreateRva+20]^=1;mh(MainHeap::HighBytes,MainHeap::Result::Code);b[MainHeap::CreateRva+20]^=1;
  b[MainHeap::CreateRva+3]^=1;mh(MainHeap::HighBytes,MainHeap::Result::Code);b[MainHeap::CreateRva+3]^=1;
  b[0xf65450+5]^=1;mh(MainHeap::HighBytes,MainHeap::Result::Code);b[0xf65450+5]^=1;
  *reinterpret_cast<uintptr_t*>(b+MainHeap::NameTableRva)+=2;mh(MainHeap::HighBytes,MainHeap::Result::Name);*reinterpret_cast<uintptr_t*>(b+MainHeap::NameTableRva)-=2;
  Check(!memcmp(b,before.data(),before.size()),"MAIN refusals preserve image");
  auto* o=reinterpret_cast<uint64_t*>(b+MainHeap::OwnerRva);
  Check(!MainHeap::Read(b).valid,"no MAIN sample before the heap exists");
  o[2]=0x7ff400000000;o[3]=reinterpret_cast<uintptr_t>(b+MainHeap::WrapperVtableRva);o[5]=MainHeap::OriginalBytes;o[6]=MainHeap::OriginalBytes-(1514ull<<20);o[7]=212000;
  const auto ms=MainHeap::Read(b);
  Check(ms.valid&&ms.total==MainHeap::OriginalBytes&&ms.used==(1514ull<<20)&&ms.live==212000,"MAIN counters");
  o[3]=reinterpret_cast<uintptr_t>(b+GfxHeap::WrapperVtableRva);Check(!MainHeap::Read(b).valid,"MAIN: other heap type rejected");
  o[3]=reinterpret_cast<uintptr_t>(b+MainHeap::WrapperVtableRva);o[6]=o[5]+1;Check(!MainHeap::Read(b).valid,"MAIN free above total rejected");
  memcpy(b,before.data(),before.size());
  Check(MainHeap::Target(false,~0ull)==MainHeap::MidBytes&&MainHeap::Target(false,0)==MainHeap::MidBytes&&
   MainHeap::Target(true,MainHeap::FloorBytes-1)==MainHeap::OriginalBytes&&MainHeap::Target(true,0)==MainHeap::OriginalBytes&&
   MainHeap::Target(true,MainHeap::FloorBytes)==MainHeap::MidBytes&&MainHeap::Target(true,4ull<<30)==MainHeap::MidBytes&&MainHeap::Target(true,MainHeap::HighGateBytes-1)==MainHeap::MidBytes&&
   MainHeap::Target(true,MainHeap::HighGateBytes)==MainHeap::HighBytes,"MAIN commit steps");
 }
 Check(GfxHeap::Target(false,~0ull)==GfxHeap::OriginalBytes&&GfxHeap::Target(true,GfxHeap::MidGateBytes-1)==GfxHeap::OriginalBytes&&
  GfxHeap::Target(true,GfxHeap::MidGateBytes)==GfxHeap::MidBytes&&GfxHeap::Target(true,GfxHeap::HighGateBytes-1)==GfxHeap::MidBytes&&
  GfxHeap::Target(true,GfxHeap::HighGateBytes)==GfxHeap::HighBytes,"GFX commit steps");
 // Page-file growth, entries laid out as NtQuerySystemInformation(144) writes them (names inside the buffer).
 {
  constexpr uint64_t GiB=1ull<<30,MiB=1ull<<20;
  alignas(8) static unsigned char info[512];
  static uint64_t freeC,freeD;
  auto freeFn=[](wchar_t d)->uint64_t{return d==L'C'?freeC:d==L'D'?freeD:0;};
  auto put=[&](size_t at,ULONG next,uint64_t total,uint64_t maximum,size_t nameAt,const wchar_t* name){
   auto* e=reinterpret_cast<GfxHeap::PagefileEntry*>(info+at);
   const size_t chars=wcslen(name);memcpy(info+nameAt,name,chars*sizeof(wchar_t));
   e->next=next;e->totalPages=static_cast<ULONG>(total/4096);e->minimumPages=e->totalPages;e->maximumPages=static_cast<ULONG>(maximum/4096);
   e->nameBytes=static_cast<USHORT>(chars*sizeof(wchar_t));e->nameCapacity=e->nameBytes;e->name=reinterpret_cast<const wchar_t*>(info+nameAt);
  };
  auto grow=[&](size_t bytes){return GfxHeap::PagefileGrowth(info,bytes,4096,freeFn);};
  memset(info,0,sizeof(info));freeC=freeD=100*GiB;
  put(0,0,20*GiB,48*GiB,200,L"\\??\\C:\\pagefile.sys");
  Check(grow(sizeof(info))==28*GiB,"system-managed page file grows to its maximum");
  freeC=10*GiB;Check(grow(sizeof(info))==8*GiB,"growth capped by free space minus 2 GiB");
  freeC=GfxHeap::FreeDiskReserveBytes;Check(grow(sizeof(info))==0,"no growth on a full volume");
  freeC=100*GiB;Check(grow(220)==0,"name outside the buffer ignored");
  put(0,0,20*GiB,20*GiB,200,L"\\??\\C:\\pagefile.sys");Check(grow(sizeof(info))==0,"fixed-size page file adds nothing");
  memset(info,0,sizeof(info));
  put(0,40,20*GiB,48*GiB,200,L"\\??\\c:\\pagefile.sys");put(40,0,4*GiB,12*GiB,300,L"\\??\\D:\\pagefile.sys");freeD=5*GiB;
  Check(grow(sizeof(info))==31*GiB,"two volumes, lower-case drive, each capped by its own free space");
  put(40,0,4*GiB,12*GiB,300,L"\\??\\C:\\pagefile2.sys");freeC=30*GiB;
  Check(grow(sizeof(info))==28*GiB,"two page files on one volume share its free space");
  freeC=100*GiB;Check(grow(sizeof(info))==36*GiB,"both page files counted");
  reinterpret_cast<GfxHeap::PagefileEntry*>(info)->next=41;Check(grow(sizeof(info))==28*GiB,"misaligned next offset stops the walk");
  Check(GfxHeap::PagefileGrowth(nullptr,64,4096,freeFn)==0&&grow(0)==0,"empty input");
  // sample : 15986 MiB commit left at load was SKIPPED_LOW_COMMIT.
  Check(GfxHeap::Target(true,15986*MiB)==GfxHeap::OriginalBytes&&GfxHeap::Target(true,15986*MiB+2*GiB+512*MiB)==GfxHeap::MidBytes&&
   GfxHeap::Target(true,15986*MiB+20*GiB)==GfxHeap::HighBytes,"commit left plus page-file growth");
  printf("live page-file growth on this machine: %llu MiB\n",GfxHeap::LivePagefileGrowth()>>20);
 }
 Check(!GfxHeap::Read(b).valid,"uncreated GFX heap not sampled");
 {auto* o=reinterpret_cast<uint64_t*>(b+GfxHeap::OwnerRva);o[2]=0x10000;o[3]=reinterpret_cast<uintptr_t>(b+GfxHeap::WrapperVtableRva);o[5]=GfxHeap::OriginalBytes;o[6]=500ull<<20;o[7]=1234;
  const auto g=GfxHeap::Read(b);Check(g.valid&&g.total==GfxHeap::OriginalBytes&&g.used==(2060ull<<20)&&g.live==1234,"GFX counters");
  o[3]=0;Check(!GfxHeap::Read(b).valid,"GFX wrong vtable rejected");o[3]=reinterpret_cast<uintptr_t>(b+GfxHeap::WrapperVtableRva);
  o[6]=o[5]+1;Check(!GfxHeap::Read(b).valid,"GFX free above total rejected");}
 memcpy(b,before.data(),before.size());
 // Shader dedupe: refusals leave the image alone; install changes only the rel32 of the 1cba263 call.
 {
  using SD=ShaderDedupe::Result;
  auto install=[&](SD expected){Check(ShaderDedupe::Install(b,HavokCapacity::ImageBytes,hash)==expected,ShaderDedupe::Name(expected));};
  Check(ShaderDedupe::Install(b,before.size(),"unknown")==SD::Hash,"dedupe bad hash refused");
  Check(ShaderDedupe::Install(b,1,hash)==SD::Image,"dedupe short map refused");
  for(size_t at:{ShaderDedupe::CallRva,ShaderDedupe::CallRva+2,size_t(0x1cba249),size_t(0x1cba26c),ShaderDedupe::CreateRva+0x10,ShaderDedupe::InitRva+0x19,
   ShaderDedupe::ReleaseRva+0x10,ShaderDedupe::ReleaseRva+0x18,ShaderDedupe::AddRefRva+5,ShaderDedupe::DecRva+6}){b[at]^=1;install(SD::Code);b[at]^=1;}
  Check(!memcmp(b,before.data(),before.size()),"dedupe refusals preserve image");
  install(SD::Applied);
  for(size_t i=0;i<before.size();++i)if(i<ShaderDedupe::CallRva+1||i>=ShaderDedupe::CallRva+5)Check(b[i]==before[i],"only the call rel32 may change");
  int32_t rel;memcpy(&rel,b+ShaderDedupe::CallRva+1,4);
  const unsigned char* stub=b+ShaderDedupe::CallRva+5+rel;
  uintptr_t to;memcpy(&to,stub+6,8);
  Check(stub[0]==0xff&&stub[1]==0x25&&!stub[2]&&!stub[3]&&!stub[4]&&!stub[5]&&to==reinterpret_cast<uintptr_t>(&ShaderDedupe::Create),"call reaches Create through jmp [rip]");
  MEMORY_BASIC_INFORMATION sm{};Check(VirtualQuery(stub,&sm,sizeof(sm))&&sm.Protect==PAGE_EXECUTE_READ,"stub RX");
  Check(VirtualQuery(b+ShaderDedupe::CallRva+1,&sm,sizeof(sm))&&sm.Protect==PAGE_READWRITE,"call page protection restored");
  install(SD::AlreadyPatched);
  memcpy(b,before.data(),before.size());
 }
 {
  ShaderDedupe::TestReset(FakeCreate);fakeCreates=0;
  std::vector<unsigned char> a(1000),a2,bb,c;for(size_t i=0;i<a.size();++i)a[i]=static_cast<unsigned char>(i*7+3);
  a2=a;bb=a;bb.back()^=1;c.assign(a.begin(),a.end()-1);
  void *o1=nullptr,*o2=nullptr,*o3=nullptr,*o4=nullptr,*o5=nullptr,*o6=nullptr,*o7=nullptr;
  Check(ShaderDedupe::Create(&o1,a.data(),a.size(),nullptr,nullptr)==0&&fakeCreates==1&&static_cast<FakeBlob*>(o1)->ref==2,"first copy listed (user + table)");
  Check(ShaderDedupe::Create(&o2,a2.data(),a2.size(),nullptr,nullptr)==0&&o2==o1&&fakeCreates==1&&static_cast<FakeBlob*>(o1)->ref==3,"same bytes share the blob");
  Check(ShaderDedupe::Create(&o3,bb.data(),bb.size(),nullptr,nullptr)==0&&o3!=o1&&fakeCreates==2,"last byte differs: own blob");
  Check(ShaderDedupe::Create(&o4,c.data(),c.size(),nullptr,nullptr)==0&&o4!=o1&&fakeCreates==3,"prefix: own blob");
  Check(ShaderDedupe::Create(&o5,a.data(),a.size(),reinterpret_cast<void*>(1),nullptr)==0&&o5!=o1&&static_cast<FakeBlob*>(o5)->ref==1&&fakeCreates==4,"explicit allocator passes through");
  Check(ShaderDedupe::Create(&o6,a.data(),a.size(),nullptr,reinterpret_cast<void*>(1))==0&&o6!=o1&&static_cast<FakeBlob*>(o6)->ref==1&&fakeCreates==5,"extra argument passes through");
  Check(ShaderDedupe::Create(&o7,a.data(),0,nullptr,nullptr)==0&&o7!=o1&&fakeCreates==6,"empty passes through");
  Check(ShaderDedupe::Hash(a.data(),a.size())==ShaderDedupe::Hash(a2.data(),a2.size())&&ShaderDedupe::Hash(a.data(),a.size())!=ShaderDedupe::Hash(bb.data(),bb.size()),"hash follows bytes");
  auto st=ShaderDedupe::Read();
  Check(st.calls==7&&st.passthrough==3&&st.shared==1&&st.sharedBytes==1000&&st.blobs==3&&st.blobBytes==2999&&st.orphans==0&&st.allocator==0x1234,"stats");
  static_cast<FakeBlob*>(o3)->ref--;static_cast<FakeBlob*>(o4)->ref--;
  st=ShaderDedupe::Read();Check(st.orphans==2&&st.orphanBytes==1999,"blobs only the table holds are orphans");
  ShaderDedupe::TestReset(FailCreate);fakeCreates=0;void* of=reinterpret_cast<void*>(1);
  Check(ShaderDedupe::Create(&of,a.data(),a.size(),nullptr,nullptr)==9&&!of,"failed create returns the game's error");
  Check(ShaderDedupe::Create(&of,a.data(),a.size(),nullptr,nullptr)==9&&fakeCreates==2&&ShaderDedupe::Read().blobs==0,"failed create not listed");
  // 8 threads x 3000 creates over 64 contents: every content listed once, refs = table + returned users.
  ShaderDedupe::TestReset(FakeCreate);fakeCreates=0;
  std::vector<std::vector<unsigned char>> pool(64);for(size_t k=0;k<pool.size();++k){pool[k].assign(100+k*37,static_cast<unsigned char>(k));pool[k][k]^=0x5a;}
  std::vector<std::vector<void*>> returned(8);std::vector<std::thread> threads;
  for(int t=0;t<8;++t)threads.emplace_back([&,t]{for(int i=0;i<3000;++i){auto& v=pool[(i*13+t*5)%pool.size()];void* o=nullptr;ShaderDedupe::Create(&o,v.data(),v.size(),nullptr,nullptr);returned[t].push_back(o);}});
  for(auto& th:threads)th.join();
  std::map<void*,long> users;for(auto& r:returned)for(void* o:r)++users[o];
  st=ShaderDedupe::Read();
  Check(st.blobs==pool.size()&&st.calls==24000&&static_cast<size_t>(fakeCreates)==users.size(),"one listed blob per content; races keep extra blobs private");
  size_t listed=0;
  for(auto& [o,count]:users){auto* fb=static_cast<FakeBlob*>(o);Check(fb->ref==count||fb->ref==count+1,"refcount = users (+1 if listed)");if(fb->ref==count+1)++listed;}
  Check(listed==pool.size(),"each content's listed blob carries the table reference");
 }
 HMODULE dll=LoadLibraryW(argv[2]);Check(dll!=nullptr,"built DLL loads in refusal host");FreeLibrary(dll);VirtualFree(b,0,MEM_RELEASE);
 puts("PASS actual inert EXE mapping; two operand spans only; 200/2000 to 400/4000; RX restoration; idempotence; hash/image/code/mixed/budget/late refusals; "
  "LUA 20->64 MiB four profile qwords only; free guard two branch bytes to existing error-4 checks; Lua refusals and counter reader; GFX 2560->3072/3584 one qword, commit steps, page-file growth, refusals, counter reader; shader dedupe rel32 only, stub, refusals, sharing, pass-through, failures, orphans, 8-thread refs; final DLL refusal host");return 0;
}catch(const std::exception& e){fprintf(stderr,"FAIL %s\n",e.what());return 1;}}
