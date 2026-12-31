#pragma once
// 出击武器附加 stacking lives here now, replacing
// NightreignStarterRelicStack.dll (1c3c9e05; the package no longer loads it).
//
// new tree weapons carry their own six-bit combination. Never create a
// controller for the code itself. The compatibility logic below is still used for
// pre-update expeditions and the other 2101 roots.
// Native: the starting weapon keeps ONE stateInfo-2101 tag (the last 2101 node in the
// live SpEffect list wins, 0x673F40 -> setter 0x6A23D0), the equipment loop creates one type-0x24 controller for it
// (0x4B2E40 at 0x676801), the controller's update 0x4CBDB0 grants payload root+1+grade only while the item's tag equals its
// root (compare after 0x6A2040 at 0x4CBE92), and the hit-side checks 0x6A2580 / 0x6A24E0 (at 0x5112DC / 0x5112F1) accept a
// payload only for the item's recorded root. The same four call sites as the old DLL are redirected, with its exact ABI
// guards and native controller ownership/cleanup:
//   0x676801  create the controllers of every other 2101 root the local player carries (native list dedup)
//   0x4CBE92  a controller whose root is still carried keeps its payloads although the item recorded another root
//   0x5112DC / 0x5112F1  a payload root+1..+4 passes for the weapon when its own root is a 2101 row
// Change from the old DLL: a root is any SpEffect row with stateInfo 2101 (looked up with the game's own 0xEA17E0, as at
// 0x511719), not a fixed list of ten. In the regulation that is exactly the ten relic roots (7120000..7120600, 89976040,
// 89976080, 89976800) and the tree's ten 武器附加 copies (1262350 + 5i), each with payloads +1..+4.
// Other actors: carried roots are read for the local player only (world+0x174E8), as before.
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <limits>
#include "abyss_starter_stack_abi.generated.h"

namespace abyss_starter_stack {
using UP = std::uintptr_t;
using I32 = std::int32_t;
using U8 = std::uint8_t;
using LogFn = void (*)(const char*, ...);
inline UP imageBase{};
inline void* relayPage{};
inline volatile LONG installState{};
inline constexpr unsigned kMaxRoots = 64;
inline constexpr std::int16_t kStateInfo = 2101;

template<class T> T Native(UP rva) noexcept { return reinterpret_cast<T>(imageBase + rva); }

struct SpRef { const U8* row; I32 id; I32 pad; };
inline bool Root(I32 id) noexcept {
    if (id < 0) return false;
    SpRef ref{nullptr, -1, 0};
    __try {
        Native<void(__fastcall*)(SpRef*, I32)>(0xea17e0)(&ref, id);
        return ref.row && *reinterpret_cast<const std::int16_t*>(ref.row + 0x156) == kStateInfo;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// One stateInfo 2101 row per combination. Row zero of the block distinguishes
// an elemental-only starter from a weapon saved before this change.
inline constexpr I32 First=1262370, TagBase=1267100;
constexpr bool Code(I32 id) noexcept { return id>=TagBase && id<TagBase+64; }
constexpr I32 Bit(I32 root) noexcept {
    return root>=First && root<=First+25 && (root-First)%5==0 ? 1<<((root-First)/5) : 0;
}
constexpr bool Payload(I32 id) noexcept {return id>=First && id<First+30 && !Bit(id);}
constexpr bool Carries(I32 tag,I32 root) noexcept {return Code(tag) && ((tag-TagBase)&Bit(root))!=0;}
inline std::atomic<bool> liveRun{}, boundRun{};
inline bool Ready() noexcept {return InterlockedCompareExchange(&installState,2,2)==2 && imageBase;}
struct Weapon {
    std::uint32_t handle{};
    I32 row{-1},tag{-1};
    int slot{-1};
};
inline Weapon Slot(UP data,int slot) noexcept {
    Weapon w;
    Native<void(*)(UP,std::uint32_t*,int)>(0x1f20d0)(data+0x1d8,&w.handle,slot);
    if(!w.handle)return w;
    alignas(8) U8 ref[0x20]{};
    Native<void(*)(void*,const std::uint32_t*)>(0x6a1d70)(ref,&w.handle);
    if(*reinterpret_cast<const UP*>(ref+8)){
        w.row=Native<I32(*)(void*)>(0x6a2300)(ref);
        w.tag=Native<I32(*)(void*)>(0x6a2040)(ref);
        w.slot=slot;
    }
    Native<void(*)(void*)>(0x6a1d90)(ref);
    return w;
}
inline void Write(UP data,const Weapon& old,I32 tag) noexcept {
    if(old.slot<0 || old.tag==tag)return;
    const Weapon now=Slot(data,old.slot);
    if(now.handle!=old.handle || now.row!=old.row || now.tag!=old.tag)return;
    alignas(8) U8 ref[0x20]{};
    Native<void(*)(void*,const std::uint32_t*)>(0x6a1d70)(ref,&now.handle);
    Native<void(*)(void*,I32)>(0x6a23d0)(ref,tag);
    Native<void(*)(void*)>(0x6a1d90)(ref);
}
inline void Stamp(UP data,I32 right,const I32* picks,int n) noexcept {
    const Weapon w=Slot(data,1);
    // The native consumer already checked weapon+107, the slot and the tag.
    // A retained relic (NF-7120000) can be last in the native list. Its own
    // controller still comes from PresentRoots. Its position cannot erase the tree.
    if(w.slot!=1 || w.row!=right || Code(w.tag) || !Root(w.tag))return;
    I32 mask=0;bool selected=false;
    for(int i=0;i<n;++i){mask|=Bit(picks[i]);selected|=picks[i]==w.tag;}
    if((mask || selected) && Root(TagBase+mask))Write(data,w,TagBase+mask);
}
inline void Restore(UP data,const Weapon& kept) noexcept {
    if(kept.slot<0)return;
    // No tag before the refresh: only a run known to use weapon tags may take the native one off again (a found copy
    // of the starter). Anywhere else the native single tag stays, i.e. the rules from before the weapon tags.
    if(kept.tag<0 && !boundRun.load())return;
    const Weapon w=Slot(data,kept.slot);
    if(w.handle==kept.handle && w.row==kept.row && w.tag!=kept.tag &&
       (Code(kept.tag) || Code(w.tag) || Bit(w.tag) || Bit(kept.tag) || boundRun.load()))
        Write(data,w,kept.tag);
}
// 0x200AF0 / 0x201040 rebuild the opening loadout on the way
// into a run and back to the table: new instances, no tag, and no player yet, so they only set GameDataMan+0xE6. Once she
// exists 0xC389F5 runs the refresh 0x670070 and clears the byte after it. While it is set this is an opening, whatever
// liveRun / boundRun still say about the run before. Weapons that already carry a tag there (a rejoin put them back) keep it.
inline bool Rebuilt() noexcept {
    if(!Ready())return false;
    __try {
        const UP manager=*reinterpret_cast<const UP*>(imageBase+0x3c078d0);
        return manager && *reinterpret_cast<const U8*>(manager+0xe6)!=0;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
struct Refresh { bool ready{},fresh{},opening{}; Weapon kept[6]{}; };
// caller = return address of 0x670070 as an RVA: 0x202AA0 (init with the player there) and 0x7FA120 (re-equip) also hand
// out the opening loadout; at the table every refresh follows an edited talent tree.
inline Refresh Before(UP data,UP caller,bool hub) noexcept {
    Refresh r;
    r.fresh=Rebuilt();
    r.opening=r.fresh || (!liveRun.load() && (caller==0x202d7f || caller==0x7fabb5 || hub));
    if((r.opening && !r.fresh) || !Ready() || !data)return r;
    __try {
        for(int i=0;i<6;++i)r.kept[i]=Slot(data,i);
        r.ready=true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { r.ready=false; }
    return r;
}
inline void After(UP data,const Refresh& r) noexcept {
    if(!r.ready)return;
    __try {
        for(const auto& w:r.kept)if(!r.fresh || w.tag>=0)Restore(data,w);
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
}
// A new combination goes on the starter unless the weapon came in with a tag of its own.
constexpr bool MayStamp(const Refresh& r) noexcept {return r.opening && !(r.fresh && r.kept[1].tag>=0);}
// Local game-thread call from Core. No mask is copied between modules.
// proof: -1 = at table, 0 = look for a versioned instance, 1 = same live run.
inline int RunMode(UP data,int proof) noexcept {
    if(proof<0){boundRun=false;liveRun=false;return 0;}
    if(!Ready() || !data)return 0;
    liveRun=true;
    __try {
        if(proof>0)boundRun=true;
        if(!boundRun.load())for(int i=0;i<6;++i){
            if(Code(Slot(data,i).tag)){boundRun=true;break;}
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
    return boundRun.load()?1:0;
}

// The 2101 roots in the local player's live SpEffect list, first-seen order, no repeats. 0 for anyone else or a list that
// does not end (a corrupt list is unavailable, not a partial set).
inline unsigned PresentRoots(const void* actor, I32* out, unsigned max) noexcept {
    __try {
        const UP world = *reinterpret_cast<const UP*>(imageBase + 0x3c0f0a8);
        if (!world || !actor || *reinterpret_cast<const UP*>(world + 0x174e8) != reinterpret_cast<UP>(actor)) return 0;
        const UP manager = *reinterpret_cast<const UP*>(static_cast<const U8*>(actor) + 0x190);
        if (!manager) return 0;
        UP node = *reinterpret_cast<const UP*>(manager + 8);
        unsigned n = 0;
        for (unsigned visited = 0; node && visited < 4096; ++visited) {
            const UP row = *reinterpret_cast<const UP*>(node);
            const I32 id = *reinterpret_cast<const I32*>(node + 8);
            if (row && *reinterpret_cast<const std::int16_t*>(row + 0x156) == kStateInfo) {
                bool seen = false;
                for (unsigned i = 0; i < n; ++i) seen = seen || out[i] == id;
                if (!seen && n < max && !Code(id) && !(boundRun.load() && Bit(id))) out[n++] = id;
            }
            node = *reinterpret_cast<const UP*>(node + 0x38);
        }
        return node ? 0 : n;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

inline bool PresentRoot(const void* actor, I32 id) noexcept {
    I32 roots[kMaxRoots];
    const unsigned n = PresentRoots(actor, roots, kMaxRoots);
    for (unsigned i = 0; i < n; ++i) if (roots[i] == id) return true;
    return false;
}

inline I32 __fastcall Parent(const void* wrapper, I32 currentParent, const void* actor) noexcept {
    __try {
        const I32 recorded = Native<I32(__fastcall*)(const void*)>(0x6a2040)(wrapper);
        if (Code(currentParent)) return -1;
        if (Code(recorded) && Bit(currentParent)) return Carries(recorded,currentParent) ? currentParent : -1;
        if (recorded == currentParent) return recorded;
        if (boundRun.load() && Bit(currentParent)) return -1;
        if (Root(currentParent) && Root(recorded) && PresentRoot(actor, currentParent)) return currentParent;
        return recorded;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

inline void __fastcall Create(void* dispatcher, I32 recordedRoot) noexcept {
    I32 roots[kMaxRoots];
    unsigned n = 0;
    if (Root(recordedRoot))
        n = PresentRoots(reinterpret_cast<const void*>(reinterpret_cast<UP>(dispatcher) - 0x338), roots, kMaxRoots);
    const auto original = Native<void(__fastcall*)(void*, I32)>(0x4b2e40);
    if (Code(recordedRoot)) {
        for (I32 i=0;i<6;++i)
            if (Carries(recordedRoot,First+5*i)) original(dispatcher,First+5*i);
        // Keep the old non-ailment roots, including non-tree relics. A zero mask
        // is a real versioned elemental weapon and cannot borrow an ailment.
        for (unsigned i=0;i<n;++i) if (!Bit(roots[i])) original(dispatcher,roots[i]);
        return;
    }
    original(dispatcher, recordedRoot);
    for (unsigned i = 0; i < n; ++i)
        if (roots[i] != recordedRoot) original(dispatcher, roots[i]);
}

// A payload root+1..+4 of another 2101 root: the original check again with that root (it still checks the weapon PARAM,
// the starting-weapon flag and the exact reinforcement level).
inline bool OtherRoot(I32 effect, I32 weapon, I32 recordedRoot) noexcept {
    if (!Root(recordedRoot)) return false;
    const auto original = Native<bool(__fastcall*)(I32, I32, I32)>(0x6a2580);
    for (I32 v = 1; v <= 4; ++v) {
        if (effect - v < 0) break;
        const I32 root = effect - v;
        if (Code(root)) continue;
        if (Bit(root) && (Code(recordedRoot) || boundRun.load()) && !Carries(recordedRoot,root)) continue;
        if (root != recordedRoot && Root(root) && original(effect, weapon, root)) return true;
    }
    return false;
}

inline bool __fastcall Explicit(I32 effect, I32 weapon, I32 recordedRoot) noexcept {
    __try {
        if (!Code(recordedRoot) && Native<bool(__fastcall*)(I32, I32, I32)>(0x6a2580)(effect, weapon, recordedRoot)) return true;
        return OtherRoot(effect, weapon, recordedRoot);
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

inline bool __fastcall Context(I32 effect, const void* attackContext) noexcept {
    __try {
        I32 weapon{}, recorded{};
        std::memcpy(&weapon, static_cast<const U8*>(attackContext) + 0x2c, sizeof weapon);
        std::memcpy(&recorded, static_cast<const U8*>(attackContext) + 0x30, sizeof recorded);
        if (!Code(recorded) && Native<bool(__fastcall*)(I32, const void*)>(0x6a24e0)(effect, attackContext)) return true;
        return OtherRoot(effect, weapon, recorded);   // the shared attack context is not written
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

inline constexpr U8 parentCall[] = {0xe8, 0xa9, 0x61, 0x1d, 0x00};
inline constexpr U8 explicitCall[] = {0xe8, 0x9f, 0x12, 0x19, 0x00};
inline constexpr U8 contextCall[] = {0xe8, 0xea, 0x11, 0x19, 0x00};
inline constexpr U8 createCall[] = {0xe8, 0x3a, 0xc6, 0xe3, 0xff};
inline constexpr U8 lookupCall[] = {0xe8, 0xc2, 0x00, 0x99, 0x00};   // 0x511719: call 0xEA17E0 (rcx = ref, edx = row id)

inline bool Validate(UP base) noexcept {
    __try {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x1000) return false;
        const auto* pe = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (pe->Signature != IMAGE_NT_SIGNATURE || pe->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
            pe->FileHeader.TimeDateStamp != abi::timestamp || pe->OptionalHeader.SizeOfImage != abi::imageSize) return false;
        for (const auto& guard : abi::guards)
            if (std::memcmp(reinterpret_cast<const void*>(base + guard.rva), guard.bytes, guard.length) != 0) return false;
        return std::memcmp(reinterpret_cast<const void*>(base + 0x4cbe92), parentCall, 5) == 0 &&
               std::memcmp(reinterpret_cast<const void*>(base + 0x5112dc), explicitCall, 5) == 0 &&
               std::memcmp(reinterpret_cast<const void*>(base + 0x5112f1), contextCall, 5) == 0 &&
               std::memcmp(reinterpret_cast<const void*>(base + 0x676801), createCall, 5) == 0 &&
               std::memcmp(reinterpret_cast<const void*>(base + 0x511719), lookupCall, 5) == 0;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// One private executable page within rel32 of the four call sites, just past the image.
inline void* AllocateRelay(UP base) noexcept {
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const UP granularity = info.dwAllocationGranularity;
    const UP first = (base + abi::imageSize + granularity - 1) & ~(granularity - 1);
    for (UP distance = 0; distance < 0x70000000; distance += granularity) {
        const UP address = first + distance;
        if (address < first || address > base + 0x7ffff000) break;
        if (void* page = VirtualAlloc(reinterpret_cast<void*>(address), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))
            return page;
    }
    return nullptr;
}

inline bool Install(UP base, LogFn log) noexcept {
    if (InterlockedCompareExchange(&installState, 1, 0) != 0) return installState == 2 && imageBase == base;
    const bool oldDll = GetModuleHandleW(L"NightreignStarterRelicStack.dll") != nullptr;
    if (!Validate(base)) {
        InterlockedExchange(&installState, -1);
        if (log) log("ABYSS_STARTER_STACK_INSTALL|ready=0|reason=%s|native_path_untouched=1", oldDll ? "old_starter_stack_dll_loaded" : "game_or_callsite_mismatch");
        return false;
    }
    void* page = AllocateRelay(base);
    if (!page) {
        InterlockedExchange(&installState, -1);
        if (log) log("ABYSS_STARTER_STACK_INSTALL|ready=0|reason=relay_page|native_path_untouched=1");
        return false;
    }
    struct Call { UP rva; const U8* expected; void* destination; bool parent; };
    const Call calls[] = {
        {0x4cbe92, parentCall, reinterpret_cast<void*>(&Parent), true},
        {0x5112dc, explicitCall, reinterpret_cast<void*>(&Explicit), false},
        {0x5112f1, contextCall, reinterpret_cast<void*>(&Context), false},
        {0x676801, createCall, reinterpret_cast<void*>(&Create), false}};
    constexpr unsigned callCount = sizeof(calls) / sizeof(calls[0]);
    U8 replacements[callCount][5]{};
    for (unsigned i = 0; i < callCount; ++i) {
        U8* relay = static_cast<U8*>(page) + i * 0x20;
        unsigned n = 0;
        if (calls[i].parent) {
            // The native state-2101 callback owns RBP: its parent id is [rbp+0x28], its owner actor is RDI.
            relay[n++] = 0x8b; relay[n++] = 0x55; relay[n++] = 0x28;   // mov edx,[rbp+28h]
            relay[n++] = 0x4c; relay[n++] = 0x8b; relay[n++] = 0xc7;   // mov r8,rdi
        }
        relay[n++] = 0xff; relay[n++] = 0x25;                          // jmp [rip+0]
        std::memset(relay + n, 0, 4); n += 4;
        std::memcpy(relay + n, &calls[i].destination, sizeof(void*));
        const auto displacement = static_cast<std::int64_t>(reinterpret_cast<UP>(relay)) - static_cast<std::int64_t>(base + calls[i].rva + 5);
        if (displacement < std::numeric_limits<I32>::min() || displacement > std::numeric_limits<I32>::max()) {
            VirtualFree(page, 0, MEM_RELEASE); InterlockedExchange(&installState, -1);
            if (log) log("ABYSS_STARTER_STACK_INSTALL|ready=0|reason=relay_range|native_path_untouched=1");
            return false;
        }
        const I32 relative = static_cast<I32>(displacement);
        replacements[i][0] = 0xe8; std::memcpy(replacements[i] + 1, &relative, 4);
    }
    DWORD relayOld{};
    if (!VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &relayOld)) {
        VirtualFree(page, 0, MEM_RELEASE); InterlockedExchange(&installState, -1);
        if (log) log("ABYSS_STARTER_STACK_INSTALL|ready=0|reason=relay_protect|native_path_untouched=1");
        return false;
    }
    DWORD oldProtection[callCount]{};
    unsigned writable = 0;
    for (; writable < callCount; ++writable)
        if (!VirtualProtect(reinterpret_cast<void*>(base + calls[writable].rva), 5, PAGE_EXECUTE_READWRITE, &oldProtection[writable])) break;
    if (writable != callCount) {
        while (writable) { --writable; DWORD unused{}; VirtualProtect(reinterpret_cast<void*>(base + calls[writable].rva), 5, oldProtection[writable], &unused); }
        VirtualFree(page, 0, MEM_RELEASE); InterlockedExchange(&installState, -1);
        if (log) log("ABYSS_STARTER_STACK_INSTALL|ready=0|reason=code_protect|native_path_untouched=1");
        return false;
    }
    imageBase = base;
    for (unsigned i = 0; i < callCount; ++i) std::memcpy(reinterpret_cast<void*>(base + calls[i].rva), replacements[i], 5);
    bool matched = true;
    for (unsigned i = 0; i < callCount; ++i)
        matched = matched && std::memcmp(reinterpret_cast<const void*>(base + calls[i].rva), replacements[i], 5) == 0;
    if (!matched) {
        for (unsigned i = 0; i < callCount; ++i) std::memcpy(reinterpret_cast<void*>(base + calls[i].rva), calls[i].expected, 5);
        imageBase = 0;
    }
    for (unsigned i = callCount; i; --i) { DWORD unused{}; VirtualProtect(reinterpret_cast<void*>(base + calls[i - 1].rva), 5, oldProtection[i - 1], &unused); }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    if (!matched) VirtualFree(page, 0, MEM_RELEASE); else relayPage = page;
    InterlockedExchange(&installState, matched ? 2 : -1);
    if (log) log("ABYSS_STARTER_STACK_INSTALL|ready=%u|roots=stateInfo2101|callsites=4CBE92,5112DC,5112F1,676801|weapon_mask=1", unsigned(matched));
    return matched;
}
}  // namespace abyss_starter_stack
