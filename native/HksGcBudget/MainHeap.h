#pragma once
#include "../common/havok-capacity/Capacity.h"
// MAIN heap (name index 0, 1526 MiB in row 0 = Win64 retail; row 1 Win64Debug = 3062). Map collision is copied into
// MAIN when it loads (CS::HkxFileCap 0x1b48d0 -> 0xdbebb0 allocates and memcpys without a null check), so a full
// MAIN crashes at +0x2695763 (Belurat town: ~1100 MiB in the hub, 1497-1514 in town, 2 MiB blocks).
// Committed in full at startup (0xf5fbc3 VirtualAlloc MEM_COMMIT|MEM_TOP_DOWN): raised for everyone unless the commit
// room left after the GFX raise cannot even hold the +0.5 GiB. The optional NightreignMainHeap.dll (「大内存模式」, loads after this DLL) only acts
// on 1526 and raises to 3062; the high step here is the same 3062.
namespace MainHeap {
constexpr size_t NameTableRva=0x39d9b50,BudgetTableRva=0x39d9c40,MainIndex=0; // row 0 only
constexpr size_t CreateRva=0xf5fba1;  // lookup "MAIN" -> VirtualAlloc -> heap init 0xf633a0 (control owner+0x28)
// Owner: +0x10 base (written after VirtualAlloc succeeds), +0x18 HeapAllocator (vtable 0x2cc6e08, static ctor 0xabdc0),
// +0x28 DLRobustHeap control {total, free, liveAllocations}. 0x3c2d9c0 = interface pointer, set when the heap exists.
constexpr size_t OwnerRva=0x39b7ff0,WrapperVtableRva=0x2cc6e08,InterfaceRva=0x3c2d9c0;
constexpr uint64_t OriginalBytes=1526ull<<20,MidBytes=2048ull<<20,HighBytes=3062ull<<20;
// room = commit left + page-file growth (as for GFX) minus what the GFX raise already takes.
// Use 2048 by default (also when the room is unknown), 3062 when room
// >= 19 GiB (as before, = 大内存模式). Only floor: below 1.5 GiB room even the +0.5 GiB commit could fail and the game
// would not start, so MAIN stays 1526 there.
constexpr uint64_t FloorBytes=3ull<<29,HighGateBytes=19ull<<30;
inline uint64_t Target(bool known,uint64_t room){
 if(!known)return MidBytes;
 return room>=HighGateBytes?HighBytes:room>=FloorBytes?MidBytes:OriginalBytes;
}
enum class Result {Applied,AlreadyPatched,Hash,Image,Code,Name,Late,Budget,Protect};
const char* Name(Result result);
// Before heap creation: MAIN budget 1526 -> target MiB in row 0.
Result ApplyCapacity(unsigned char* base,size_t size,const char* hash,uint64_t target);
struct Sample {bool valid=false;uint64_t total=0,used=0,live=0;};
Sample Read(const unsigned char* base); // unlocked counter read; caller guards with SEH
}
