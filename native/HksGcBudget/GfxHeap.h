#pragma once
#include "../common/havok-capacity/Capacity.h"
// GFX heap (name index 1, 2560 MiB in row 0 = Win64 retail). When it is full, allocations return null and
// callers that do not check crash at varying sites (failures 36-43 min into a session,
// +0xf58ddd via CSGrassResourceLoadFragment, +0x6f3eedd). Row 1 (Win64Debug) of the same table is 4096.
// The heap is committed in full at startup (0xf5fccb VirtualAlloc MEM_COMMIT|MEM_TOP_DOWN), so the raise costs
// system commit for the whole session: the step is chosen from the commit left when this DLL loads.
namespace GfxHeap {
constexpr size_t NameTableRva=0x39d9b50,BudgetTableRva=0x39d9c40,GfxIndex=1; // row 0 only
constexpr size_t CreateRva=0xf5fcab;  // lookup "GFX" -> VirtualAlloc -> heap init 0xf62cc0
// Owner: +0x10 base (written after VirtualAlloc succeeds), +0x18 HeapAllocator vtable,
// +0x28 DLRobustHeap control {total, free, liveAllocations}.
constexpr size_t OwnerRva=0x39b84a0,WrapperVtableRva=0x2cc6f60;
constexpr uint64_t OriginalBytes=2560ull<<20,MidBytes=3072ull<<20,HighBytes=3584ull<<20;
// Game private memory peaks near 16.5 GiB with this mod; keep about 1 GiB of commit after the raise.
// room = commit left now + what the page files can still grow. A system-managed page file grows the commit
// limit on demand (sample: 16 GB RAM, 15.6 GiB commit left at load, limit 35.9 GiB, game peak
// 14.2 GiB, never below 3.1 GiB left), so commit left alone kept the raise off on most 16 GB machines.
constexpr uint64_t MidGateBytes=18ull<<30,HighGateBytes=(19ull<<30)+(512ull<<20);
inline uint64_t Target(bool known,uint64_t room){
 if(!known)return OriginalBytes;
 return room>=HighGateBytes?HighBytes:room>=MidGateBytes?MidBytes:OriginalBytes;
}
// SYSTEM_PAGEFILE_INFORMATION_EX (NtQuerySystemInformation class 144, Windows 8+), sizes in pages.
struct PagefileEntry {ULONG next,totalPages,inUsePages,peakPages;USHORT nameBytes,nameCapacity;const wchar_t* name;ULONG minimumPages,maximumPages;};
static_assert(sizeof(PagefileEntry)==40,"SYSTEM_PAGEFILE_INFORMATION_EX layout");
constexpr ULONG PagefileInfoClass=144;
constexpr uint64_t FreeDiskReserveBytes=2ull<<30;
// Sum over volumes of min(sum(maximum - current) of its page files, free space - 2 GiB). Fixed-size page files add 0.
// freeBytes(L'C') returns the volume's free bytes, 0 when unknown. Names point inside the buffer ("\??\C:\pagefile.sys").
uint64_t PagefileGrowth(const unsigned char* info,size_t bytes,uint64_t pageBytes,uint64_t(*freeBytes)(wchar_t drive));
uint64_t LivePagefileGrowth(); // this machine; 0 when the query fails
enum class Result {Applied,AlreadyPatched,Hash,Image,Code,Name,Late,Budget,Protect};
const char* Name(Result result);
// Before heap creation: GFX budget 2560 -> target MiB in row 0.
Result ApplyCapacity(unsigned char* base,size_t size,const char* hash,uint64_t target);
struct Sample {bool valid=false;uint64_t total=0,used=0,live=0;};
Sample Read(const unsigned char* base); // unlocked counter read; caller guards with SEH
}
