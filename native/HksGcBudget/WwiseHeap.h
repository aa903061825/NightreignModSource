#pragma once
#include "../common/havok-capacity/Capacity.h"
// MO_WWISE heap (name index 12, 181 MiB in row 0 = Win64 retail): the Wwise sound engine's memory. The resident banks
// (init, cs_main, cs_smain, vcmain) stay in it all game; hero, enemy and map banks come and go per match. Our cs_main
// embeds 29 MiB more media than vanilla, so the hub already uses ~151 MiB. A Belurat match used up the rest and an
// unchecked caller copied 2 MiB to null (nightreign+0x2695763 memcpy).
// Created after GFX in the same startup routine and committed in full
// (0xf60094 VirtualAlloc MEM_COMMIT|MEM_TOP_DOWN), so the raise costs 75 MiB of commit for the session; no commit gate.
namespace WwiseHeap {
constexpr size_t NameTableRva=0x39d9b50,BudgetTableRva=0x39d9c40,WwiseIndex=12; // row 0 only
constexpr size_t CreateRva=0xf60074;  // lookup "MO_WWISE" -> VirtualAlloc -> heap init 0x21c2b70
// Owner: +0x10 base (written after VirtualAlloc succeeds), +0x18 allocator vtable (static constructor 0xabf12),
// +0x28 heap control {total, free, liveAllocations}.
constexpr size_t OwnerRva=0x39d5740,WrapperVtableRva=0x2cc7218;
constexpr uint64_t OriginalBytes=181ull<<20,TargetBytes=256ull<<20;
enum class Result {Applied,AlreadyPatched,Hash,Image,Code,Name,Late,Budget,Protect};
const char* Name(Result result);
// Before heap creation: MO_WWISE budget 181 -> 256 MiB in row 0.
Result ApplyCapacity(unsigned char* base,size_t size,const char* hash);
struct Sample {bool valid=false;uint64_t total=0,used=0,live=0;};
Sample Read(const unsigned char* base); // unlocked counter read; caller guards with SEH
}
