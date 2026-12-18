#pragma once
// Included after ResolveHitObserver.h in RewardModule. Reuse the exact-build PE
// guard, near allocator, and aligned compare/exchange of an existing E9 tail.
namespace hks_log {
namespace obs = resolve_observer;
constexpr UP Site = 0x3F5870, Dispatch = 0x3F5960;
constexpr std::array<U8,8> Tail{0xE9,0xEB,0,0,0,0x0F,0x84,0xE3};
constexpr unsigned Limit = 6 * 24; // six c0000 instances, each with a 24-line script budget
constexpr std::size_t MaxText = 960;
static_assert(Site % 8 == 0 && Dispatch == Site + 5 + 0xEB);
static_assert(MaxText + sizeof("HKS_ACT|local=?||truncated=1") < 1024);

struct Tag { char key[MaxText+1]; unsigned count; };
inline Tag tags[32]{};
inline unsigned used{};
inline SRWLOCK lock = SRWLOCK_INIT;
inline std::atomic<bool> enabled{false};

// Only called with a private, bounded, single-line copy. The lock orders the
// last line and its marker across workers. AsyncLog only enqueues, no file I/O.
inline void Submit(char* text, bool truncated, char local) noexcept {
    char* bar = std::strchr(text, '|');
    const auto n = bar ? static_cast<std::size_t>(bar-text) : std::strlen(text);
    AcquireSRWLockExclusive(&lock);
    unsigned i = 0;
    for (; i < used; ++i)
        if (std::strlen(tags[i].key) == n && !std::memcmp(tags[i].key,text,n)) break;
    if (i == used && used < std::size(tags)) {
        std::memcpy(tags[i].key,text,n);
        ++used;
    }
    if (i < used && tags[i].count < Limit) {
        async_log::Log("HKS_ACT|local=%c|%s%s",local,text,truncated ? "|truncated=1" : "");
        if (++tags[i].count == Limit)
            async_log::Log("HKS_ACT_LIMIT|scope=process|limit=%u|tag=%s",Limit,tags[i].key);
    }
    ReleaseSRWLockExclusive(&lock);
}

// Positive stack indices (0x167707C), string-only arm (0x166D4A4).
// No VM calls: even the game's string getter can coerce a number and mutate L.
using Text = char[MaxText+1];
inline bool CopyR4(UP state, Text& text, bool& truncated) noexcept {
    __try {
        if (!obs::Pointer(state)) return false;
        const auto first = *reinterpret_cast<const UP*>(state+0x50);
        const auto top = *reinterpret_cast<const UP*>(state+0x48);
        if (!obs::Pointer(first) || !obs::Pointer(top) || top < first+32) return false;
        const auto slot = first+16;
        if ((*reinterpret_cast<const U32*>(slot) & 15) != 4) return false;
        const auto str = *reinterpret_cast<const UP*>(slot+8);
        if (!obs::Pointer(str)) return false;
        const auto length = *reinterpret_cast<const UP*>(str+8) & 0x3FFFFFFFFFFFFFFFULL;
        const auto* raw = reinterpret_cast<const char*>(str+0x14);
        if (length < 3 || raw[0]!='R' || raw[1]!='4' || raw[2]!='_') return false;
        truncated = length > MaxText;
        const auto n = truncated ? MaxText : static_cast<std::size_t>(length);
        std::memcpy(text,raw,n);
        text[n] = 0;
        for (std::size_t j=0; j<n; ++j)
            if (static_cast<U8>(text[j]) < 0x20) text[j]=' ';
        return true;
    } __except (GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION || GetExceptionCode()==EXCEPTION_IN_PAGE_ERROR
                ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { return false; }
}

using Act = void(__fastcall*)(UP, int, UP);
inline void __fastcall OnDebug(UP context, int id, UP state) {
    const auto saved = GetLastError();
    Text text;
    bool truncated{};
    if (enabled.load(std::memory_order_acquire) && CopyR4(state,text,truncated)) {
        const UP actor = Read<UP>(context), me = LocalPlayer();
        const char local = !obs::Pointer(actor) || !obs::Pointer(me) ? '?' : actor==me ? '1' : '0';
        Submit(text,truncated,local);
    }
    SetLastError(saved);
    // 0x408016 discards the result. Keep the real call outside all SEH regions.
    reinterpret_cast<Act>(imageBase+Dispatch)(context,id,state);
}

struct Signature {
    UP rva;
    const char* bytes;
    std::size_t length;
    template<std::size_t N> constexpr Signature(UP offset, const char (&s)[N]) : rva(offset), bytes(s), length(N-1) {}
};
constexpr Signature Checks[] = {
    {0x408016, "\xE8\x55\xD8\xFE\xFF\x33\xC0\x48\x83\xC4\x28\xC3"},
    {0x3F5960, "\x48\x8B\xC4\x48\x89\x58\x10\x55\x56\x57\x41\x54\x41\x55"},
    {0x3F5998, "\x4D\x8B\xF0\x48\x8B\xF9\x33\xDB\x89\x5C\x24\x48\x81\xFA\xE8\x03\x00\x00"},
    {0x3F6C6F, "\x81\xFA\x28\x23\x00\x00\x0F\x8F\x48\x04\x00\x00\x0F\x84\x72\x02\x00\x00"},
    {0x3F6EF3, "\x48\x8B\x01\x48\x8B\x88\xB8\x01\x00\x00\x48\x8B\x41\x10\x38\x58\x20\x0F\x84\xE3\x02\x00\x00"},
    {0x3F6F0A, "\xBA\x02\x00\x00\x00\x49\x8B\xCE\xE8\x29\x97\x94\x00"},
    {0x167707C,"\x48\x63\xD2\x48\xC1\xE2\x04\x48\x83\xC2\xF0\x48\x03\x51\x50\x48\x3B\x51\x48"},
    {0x166D4A4,"\x41\x8B\x0E\x83\xE1\x0F\x83\xE9\x03\x74\x3C\x83\xF9\x01\x74\x11"},
    {0x166D4C5,"\x49\x8B\x56\x08\x48\x85\xFF\x0F\x84\xB4\x02\x00\x00\x48\x8B\x42\x08\x49\xB8\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x3F"},
    {0x166D786,"\x4C\x8D\x42\x14"}
};

inline const char* Guard() noexcept {
    if (!imageBase || imageBase!=obs::base || !obs::ImageGuard()) return "unsupported_image";
    if (!obs::SameBytes(imageBase+Site,Tail.data(),Tail.size())) return "tail_mismatch";
    for (const auto& sig : Checks)
        if (!obs::SameBytes(imageBase+sig.rva,sig.bytes,sig.length)) return "act_or_stack_abi_mismatch";
    return nullptr;
}

// cmp edx,9000 ; jne original ; jmp [rip+0] -> OnDebug.
// No stack or register writes on the ordinary act path.
inline const char* Publish() noexcept {
    auto* page = static_cast<U8*>(NearMemory(imageBase,resolve_observer_abi::ImageSize));
    if (!page) return "no_near_memory";
    const auto site = imageBase+Site;
    const auto relay = reinterpret_cast<UP>(page);
    const auto toRelay = static_cast<std::int64_t>(relay)-static_cast<std::int64_t>(site+5);
    const auto toOriginal = static_cast<std::int64_t>(imageBase+Dispatch)-static_cast<std::int64_t>(relay+12);
    if (toRelay<INT32_MIN || toRelay>INT32_MAX || toOriginal<INT32_MIN || toOriginal>INT32_MAX) {
        VirtualFree(page,0,MEM_RELEASE); return "out_of_range";
    }
    const U8 code[]{0x81,0xFA,0x28,0x23,0,0, 0x0F,0x85,0,0,0,0, 0xFF,0x25,0,0,0,0};
    const auto back = static_cast<std::int32_t>(toOriginal);
    const UP hook = reinterpret_cast<UP>(&OnDebug);
    std::memcpy(page,code,sizeof code);
    std::memcpy(page+8,&back,sizeof back);
    std::memcpy(page+sizeof code,&hook,sizeof hook);
    DWORD old{};
    if (!VirtualProtect(page,0x10000,PAGE_EXECUTE_READ,&old) ||
        !FlushInstructionCache(GetCurrentProcess(),page,sizeof code+sizeof hook)) {
        VirtualFree(page,0,MEM_RELEASE); return "relay_not_ready";
    }
    auto replacement = Tail;
    const auto rel = static_cast<std::int32_t>(toRelay);
    std::memcpy(replacement.data()+1,&rel,sizeof rel);
    const auto result = obs::CompareTail(site,Tail,replacement);
    if (!result.changed) { VirtualFree(page,0,MEM_RELEASE); return "site_changed_or_protected"; }
    // The module is pinned. Never free a published relay, even during rollback.
    if (!result.protectionRestored) {
        const auto undo = obs::CompareTail(site,replacement,Tail);
        return undo.changed ? "protection_rollback" : "protection_rollback_failed_inactive";
    }
    enabled.store(true,std::memory_order_release);
    return nullptr;
}
inline void Install() noexcept {
    const char* reason = Guard();
    if (!reason) reason = Publish();
    if (reason) async_log::Log("HKS_BRIDGE_SKIP|reason=%s",reason);
    else async_log::Log("HKS_BRIDGE_ACTIVE|act=9000|prefix=R4_|limit=%u|scope=process",Limit);
}
} // namespace hks_log
