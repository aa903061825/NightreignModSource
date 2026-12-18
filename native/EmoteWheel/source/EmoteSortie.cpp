#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "EmoteSortie.h"
#include <Windows.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <intrin.h>

namespace ew::sortie {
namespace {
// RTTI names; entry 2 is the per-frame call of these dialogs.
constexpr const char* kClasses[SlotCount] = {".?AVMatchingBossSelectDialog@CS@@", ".?AVMatchingTopDialog@CS@@", ".?AVMatchingDialog@CS@@",
    ".?AVMessageBoxDialog@CS@@", ".?AVGenericListSelectDialog@CS@@"};
constexpr int kEntry = 2;
std::atomic<std::uint64_t> g_counts[SlotCount]{};
std::atomic<long> g_installed{0};
char g_summary[160] = "not_installed";

struct Section { std::uint8_t* base = nullptr; std::size_t size = 0; };
bool GetSection(const char* name, Section& out) noexcept {
    auto* image = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
        if (std::strncmp(reinterpret_cast<const char*>(section->Name), name, 8) == 0) { out = {image + section->VirtualAddress, section->Misc.VirtualSize}; return true; }
    return false;
}
bool Executable(const void* p) noexcept {
    MEMORY_BASIC_INFORMATION m{};
    return VirtualQuery(p, &m, sizeof m) && m.State == MEM_COMMIT &&
        (m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}
const std::uint8_t* Find(const std::uint8_t* from, std::size_t length, const void* needle, std::size_t n, std::size_t step) noexcept {
    for (std::size_t i = 0; i + n <= length; i += step) if (std::memcmp(from + i, needle, n) == 0) return from + i;
    return nullptr;
}
// MSVC RTTI: TypeDescriptor {vftable*, spare, name} in .data; CompleteObjectLocator {1, 0, cd, typeRva, hierarchyRva, selfRva}
// in .rdata; the vtable follows the pointer to its locator.
void** FindVtable(const char* name, int& entries) noexcept {
    entries = 0;
    auto* image = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
    Section data, rdata;
    if (!GetSection(".data", data) || !GetSection(".rdata", rdata)) return nullptr;
    const std::uint8_t* text = Find(data.base, data.size, name, std::strlen(name) + 1, 1);
    if (!text) return nullptr;
    const auto typeRva = static_cast<std::uint32_t>(text - 0x10 - image);
    for (std::size_t i = 0; i + 24 <= rdata.size; i += 4) {
        const auto* col = reinterpret_cast<const std::uint32_t*>(rdata.base + i);
        if (col[0] != 1 || col[1] != 0 || col[3] != typeRva || col[5] != static_cast<std::uint32_t>(rdata.base + i - image)) continue;
        const auto address = reinterpret_cast<std::uint64_t>(col);
        const std::uint8_t* ref = Find(rdata.base, rdata.size, &address, 8, 8);
        if (!ref) continue;
        void** vtable = reinterpret_cast<void**>(const_cast<std::uint8_t*>(ref) + 8);
        while (entries < 64 && Executable(vtable[entries])) ++entries;
        return vtable;
    }
    return nullptr;
}
// mov rax, &counter ; lock inc qword [rax] ; jmp [rip] ; dq previous. Only rax (volatile at entry) is touched.
bool Hook(void** vtable, int index, std::atomic<std::uint64_t>* counter, std::uint8_t* thunk) noexcept {
    DWORD old = 0;
    if (!VirtualProtect(&vtable[index], sizeof(void*), PAGE_READWRITE, &old)) return false;
    void* const previous = vtable[index];
    std::uint8_t code[28] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xF0, 0x48, 0xFF, 0x00, 0xFF, 0x25, 0, 0, 0, 0};
    const auto target = reinterpret_cast<std::uint64_t>(counter), back = reinterpret_cast<std::uint64_t>(previous);
    std::memcpy(code + 2, &target, 8); std::memcpy(code + 20, &back, 8);
    std::memcpy(thunk, code, sizeof code);
    (void)FlushInstructionCache(GetCurrentProcess(), thunk, sizeof code);
    (void)InterlockedExchangePointer(&vtable[index], thunk);
    (void)VirtualProtect(&vtable[index], sizeof(void*), old, &old);
    return true;
}

// ---- native slot (see EmoteSortie.h) ----
namespace nat {
// nightreign.exe 9545e873 (sha256): rvas with their first 16 bytes (Arxan stubs: a jmp and what follows it).
// Another build fails the check and the overlay keeps drawing the entry.
struct Sig { std::uint32_t rva; std::uint8_t bytes[16]; const char* name; };
constexpr Sig kSigs[] = {
    {0x792FA0, {0xE9, 0x7E, 0x84, 0x41, 0x05, 0x48, 0x03, 0x64, 0x24, 0x08, 0x48, 0x8B, 0x04, 0x24, 0x49, 0x89}, "get_child"},
    {0x777770, {0xE9, 0xD0, 0x66, 0x0E, 0x00, 0x66, 0x90, 0xE9, 0xC4, 0xFE, 0x4A, 0x00, 0xFF, 0x50, 0x08, 0x8B}, "set_visible"},
    {0xECAAE0, {0xE9, 0x61, 0xB8, 0x0B, 0x00, 0x4C, 0x8B, 0x87, 0xD0, 0x04, 0x00, 0x00, 0x48, 0x8B, 0xC8, 0x48}, "release"},
};
// Menu handle: {vtable, .., +0x28 GFx value {.., +0x18 object interface, +0x20 type, +0x28 data}}, 0x60 bytes. The game builds
// one with GetChild(parent, out, printf name) and drops it by resetting the vtable and releasing the value (as at 0x9FDD96).
constexpr std::uint32_t kHandleVtable = 0x2BE4990, kHandleResolve = 0x794A20;
constexpr std::size_t kHandleSize = 0x60, kValue = 0x28, kValueType = 0x20;
constexpr std::size_t kRoot = 0x120;          // MatchingTopDialog: the movie root (the base dialog ctor 0x78A890 copies it here)
constexpr std::size_t kTabControl = 0xDE8;    // MatchingTopDialog: its MatchingTabControl (ctor 0x9FDCF0 -> 0x9FCCE0)
constexpr unsigned kTypeMask = 0x8F, kDisplayObject = 10;
constexpr unsigned kRefreshCalls = 30;        // re-applies this often even when nothing changed
constexpr std::uint64_t kGapMs = 200;         // and at once after a pause (the screen was closed; its movie may be new)
constexpr std::size_t kValueData = 0x28;      // GFx value: the object it points at (identifies the loaded movie)
using GetChildFn = void* (*)(void* parent, void* out, const char* format, ...);
using SetVisibleFn = void (*)(void* handle, bool visible);
using ReleaseFn = void (*)(void* value);
GetChildFn g_getChild = nullptr;
SetVisibleFn g_setVisible = nullptr;
ReleaseFn g_release = nullptr;
std::uintptr_t g_image = 0;
void* g_topVtable = nullptr;
void* g_tabVtable = nullptr;
std::atomic<unsigned> g_want{0}, g_applied{0};
std::atomic<std::uint64_t> g_seenMs{0}, g_topCalls{0}, g_tabCalls{0}, g_applies{0}, g_found{0}, g_missing{0}, g_bad{0};
std::atomic<bool> g_disabled{false};
std::atomic<std::uint32_t> g_fault{0};
char g_summary[192] = "not_installed";
// Game thread only.
unsigned g_last = ~0U, g_since = 0;
bool g_lastFound = false;
const void* g_lastDialog = nullptr;
std::uint64_t g_lastMovie = 0, g_lastCallMs = 0;

struct Handle {
    std::uint64_t storage[kHandleSize / 8];
    bool built;
    std::uint8_t* Raw() noexcept { return reinterpret_cast<std::uint8_t*>(storage); }
    const std::uint8_t* Raw() const noexcept { return reinterpret_cast<const std::uint8_t*>(storage); }
};
bool IsDisplayObject(const Handle& h) noexcept {
    return h.built && (*reinterpret_cast<const std::uint32_t*>(h.Raw() + kValue + kValueType) & kTypeMask) == kDisplayObject;
}
// Only display objects are asked for children (looking up a missing name gives an undefined value).
void Child(const Handle* parent, void* root, Handle& out, const char* name) noexcept {
    if (parent && !IsDisplayObject(*parent)) return;
    g_getChild(parent ? const_cast<std::uint8_t*>(parent->Raw()) : root, out.Raw(), "%s", name);
    out.built = true;
}
void Drop(Handle& h) noexcept {
    if (!h.built) return;
    *reinterpret_cast<std::uintptr_t*>(h.Raw()) = g_image + kHandleVtable;
    g_release(h.Raw() + kValue);
    h.built = false;
}
// 1 = slot found and set, 0 = this movie has no slot.
int Apply(void* root, unsigned want) noexcept {
    Handle backList{}, back{}, tabList{}, tab{}, zh{}, en{};
    Child(nullptr, root, backList, "BackTabList");
    Child(&backList, nullptr, back, "LobbyBack");
    Child(nullptr, root, tabList, "TabList");
    Child(&tabList, nullptr, tab, "LobbyTab");
    Child(&tab, nullptr, zh, "NameZh");
    Child(&tab, nullptr, en, "NameEn");
    const bool found = IsDisplayObject(back) && IsDisplayObject(tab);
    if (found) {
        g_setVisible(back.Raw(), (want & native::kBack) != 0);
        g_setVisible(tab.Raw(), (want & native::kHover) != 0);
        if (IsDisplayObject(zh)) g_setVisible(zh.Raw(), (want & native::kEnglish) == 0);
        if (IsDisplayObject(en)) g_setVisible(en.Raw(), (want & native::kEnglish) != 0);
    }
    Drop(en); Drop(zh); Drop(tab); Drop(tabList); Drop(back); Drop(backList);
    return found ? 1 : 0;
}
// -1 = not this screen's object, 0/1 as Apply, 2 = nothing to do this call.
int Update(std::uint8_t* object, std::uintptr_t kind, std::uint64_t now) noexcept {
    if (*reinterpret_cast<void**>(object) != (kind ? g_tabVtable : g_topVtable)) return -1;
    std::uint8_t* dialog = kind ? object - kTabControl : object;
    if (*reinterpret_cast<void**>(dialog) != g_topVtable) return -1;
    void* root = dialog + kRoot;
    if (*reinterpret_cast<std::uintptr_t*>(root) != g_image + kHandleVtable) return -1;
    const unsigned want = g_want.load(std::memory_order_relaxed);
    const std::uint64_t movie = *reinterpret_cast<const std::uint64_t*>(static_cast<std::uint8_t*>(root) + kValue + kValueData);
    const bool same = want == g_last && dialog == g_lastDialog && movie == g_lastMovie && now - g_lastCallMs <= kGapMs;
    g_lastCallMs = now;
    if (same && ++g_since < kRefreshCalls) { if (g_lastFound) g_seenMs.store(now, std::memory_order_relaxed); return 2; }
    g_since = 0; g_lastDialog = dialog; g_lastMovie = movie;
    const int found = Apply(root, want);
    g_last = want; g_lastFound = found == 1;
    g_applied.store(want, std::memory_order_relaxed);
    if (g_lastFound) g_seenMs.store(now, std::memory_order_relaxed);
    return found;
}
// The game thread, inside the menu update, before the game's own entry 2. A fault turns the native slot off for the session.
void OnUpdate(void* self, std::uintptr_t kind) noexcept {
    (kind ? g_tabCalls : g_topCalls).fetch_add(1, std::memory_order_relaxed);
    if (g_disabled.load(std::memory_order_relaxed)) return;
    int r = -1;
    __try { r = Update(static_cast<std::uint8_t*>(self), kind, GetTickCount64()); }
    __except (g_fault.store(GetExceptionCode(), std::memory_order_relaxed), EXCEPTION_EXECUTE_HANDLER) {
        g_disabled.store(true, std::memory_order_relaxed); g_seenMs.store(0, std::memory_order_relaxed); return;
    }
    if (r < 0) g_bad.fetch_add(1, std::memory_order_relaxed);
    else if (r < 2) { g_applies.fetch_add(1, std::memory_order_relaxed); (r ? g_found : g_missing).fetch_add(1, std::memory_order_relaxed); }
}

// push rcx, rdx, r8, r9 ; sub rsp, 0x88 ; movups [rsp+0x20..0x70], xmm0..5 ; mov rdx, kind ; mov rax, fn ; call rax ;
// movups xmm0..5 back ; add rsp, 0x88 ; pop r9, r8, rdx, rcx ; jmp [rip] ; dq previous. The integer and xmm arguments (the
// tab control gets its frame time in xmm1) reach the game unchanged; kUnwind describes the prologue for stack walks.
constexpr std::size_t kPreSize = 122;
constexpr std::uint8_t kPrologue = 13;
void WritePreThunk(std::uint8_t* t, void (*fn)(void*, std::uintptr_t), std::uintptr_t kind, void* previous) noexcept {
    std::size_t n = 0;
    auto put = [&](std::initializer_list<std::uint8_t> bytes) { for (std::uint8_t b : bytes) t[n++] = b; };
    auto put64 = [&](std::uint64_t v) { std::memcpy(t + n, &v, 8); n += 8; };
    put({0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x48, 0x81, 0xEC, 0x88, 0x00, 0x00, 0x00});
    for (unsigned r = 0; r < 6; ++r) put({0x0F, 0x11, static_cast<std::uint8_t>(0x44 | (r << 3)), 0x24, static_cast<std::uint8_t>(0x20 + r * 0x10)});
    put({0x48, 0xBA}); put64(kind);
    put({0x48, 0xB8}); put64(reinterpret_cast<std::uint64_t>(fn));
    put({0xFF, 0xD0});
    for (unsigned r = 0; r < 6; ++r) put({0x0F, 0x10, static_cast<std::uint8_t>(0x44 | (r << 3)), 0x24, static_cast<std::uint8_t>(0x20 + r * 0x10)});
    put({0x48, 0x81, 0xC4, 0x88, 0x00, 0x00, 0x00, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00});
    put64(reinterpret_cast<std::uint64_t>(previous));
}
// UNWIND_INFO v1, codes last-first: alloc_large 0x88 (op 1, size/8 in the next slot) at 13, push r9 at 6, r8 at 4, rdx at 2, rcx at 1.
constexpr std::uint8_t kUnwind[16] = {0x01, kPrologue, 6, 0x00, 13, 0x01, 17, 0x00, 6, 0x90, 4, 0x80, 2, 0x20, 1, 0x10};

bool SignaturesMatch(char* why, std::size_t size) noexcept {
    for (const Sig& sig : kSigs)
        if (std::memcmp(reinterpret_cast<const void*>(g_image + sig.rva), sig.bytes, sizeof sig.bytes) != 0) {
            std::snprintf(why, size, "signature_%s", sig.name); return false;
        }
    const auto* handleVtable = reinterpret_cast<const std::uintptr_t*>(g_image + kHandleVtable);
    if (handleVtable[1] != g_image + kHandleResolve) { std::snprintf(why, size, "handle_vtable"); return false; }
    return true;
}
// After the counting thunks (it chains to them). `page`: the thunk page; 1024 and up are free.
void Install(std::uint8_t* page) noexcept {
    g_image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    char why[48] = "";
    int topEntries = 0, tabEntries = 0;
    void** top = FindVtable(".?AVMatchingTopDialog@CS@@", topEntries);
    void** tab = FindVtable(".?AVMatchingTabControl@CS@@", tabEntries);
    if (!page) std::snprintf(why, sizeof why, "no_page");
    else if (!top || topEntries <= kEntry) std::snprintf(why, sizeof why, "top_vtable");
    else if (!tab || tabEntries <= kEntry) std::snprintf(why, sizeof why, "tab_vtable");
    else (void)SignaturesMatch(why, sizeof why);
    if (why[0]) { std::snprintf(g_summary, sizeof g_summary, "off|reason=%s", why); return; }
    g_getChild = reinterpret_cast<GetChildFn>(g_image + kSigs[0].rva);
    g_setVisible = reinterpret_cast<SetVisibleFn>(g_image + kSigs[1].rva);
    g_release = reinterpret_cast<ReleaseFn>(g_image + kSigs[2].rva);
    g_topVtable = top; g_tabVtable = tab;
    // Thunks at +1024 / +1152, the unwind info at +2048, the function table at +2064.
    std::memcpy(page + 2048, kUnwind, sizeof kUnwind);
    auto* table = reinterpret_cast<RUNTIME_FUNCTION*>(page + 2064);
    const DWORD at[2] = {1024, 1152};
    for (int i = 0; i < 2; ++i) { table[i].BeginAddress = at[i]; table[i].EndAddress = at[i] + static_cast<DWORD>(kPreSize); table[i].UnwindData = 2048; }
    const BOOLEAN unwind = RtlAddFunctionTable(table, 2, reinterpret_cast<DWORD64>(page));
    int hooked = 0;
    void** vtables[2] = {top, tab};
    for (int i = 0; i < 2; ++i) {
        DWORD old = 0;
        if (!VirtualProtect(&vtables[i][kEntry], sizeof(void*), PAGE_READWRITE, &old)) continue;
        WritePreThunk(page + at[i], &OnUpdate, static_cast<std::uintptr_t>(i), vtables[i][kEntry]);
        (void)FlushInstructionCache(GetCurrentProcess(), page + at[i], kPreSize);
        (void)InterlockedExchangePointer(&vtables[i][kEntry], page + at[i]);
        (void)VirtualProtect(&vtables[i][kEntry], sizeof(void*), old, &old);
        ++hooked;
    }
    std::snprintf(g_summary, sizeof g_summary, "%s|top_vtable=0x%llX|tab_vtable=0x%llX|unwind=%u", hooked == 2 ? "on" : "partial",
        static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(top) - g_image),
        static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(tab) - g_image), unwind ? 1U : 0U);
}
}
}

void Install() noexcept {
    if (g_installed.exchange(1) != 0) return;
    auto* thunks = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    int length = 0;
    for (int slot = 0; slot < SlotCount; ++slot) {
        int entries = 0;
        void** vtable = thunks ? FindVtable(kClasses[slot], entries) : nullptr;
        const bool ok = vtable && entries > kEntry && Hook(vtable, kEntry, &g_counts[slot], thunks + slot * 64);
        length += std::snprintf(g_summary + length, sizeof g_summary - length, "%s%s=%s", slot ? "|" : "",
            slot == Targets ? "targets" : slot == Top ? "top" : slot == Matching ? "matching" : slot == MessageDialog ? "message_box" : "list_select",
            ok ? "ok" : vtable ? "short" : "missing");
        if (length < 0 || length >= static_cast<int>(sizeof g_summary)) break;
    }
    nat::Install(thunks);
}
std::uint64_t Count(int slot) noexcept { return slot >= 0 && slot < SlotCount ? g_counts[slot].load(std::memory_order_relaxed) : 0; }
const char* InstallSummary() noexcept { return g_summary; }

namespace native {
void Want(unsigned bits) noexcept { nat::g_want.store(bits, std::memory_order_relaxed); }
bool Present(std::uint64_t nowMs) noexcept {
    const std::uint64_t seen = nat::g_seenMs.load(std::memory_order_relaxed);
    return seen != 0 && nowMs >= seen && nowMs - seen <= kFreshMs && !nat::g_disabled.load(std::memory_order_relaxed);
}
Stats GetStats() noexcept {
    Stats s;
    s.topCalls = nat::g_topCalls.load(std::memory_order_relaxed); s.tabCalls = nat::g_tabCalls.load(std::memory_order_relaxed);
    s.applies = nat::g_applies.load(std::memory_order_relaxed); s.found = nat::g_found.load(std::memory_order_relaxed);
    s.missing = nat::g_missing.load(std::memory_order_relaxed); s.badObject = nat::g_bad.load(std::memory_order_relaxed);
    s.applied = nat::g_applied.load(std::memory_order_relaxed); s.disabled = nat::g_disabled.load(std::memory_order_relaxed);
    s.faultCode = nat::g_fault.load(std::memory_order_relaxed);
    return s;
}
const char* Summary() noexcept { return nat::g_summary; }
}

namespace native::testing {
namespace {
std::atomic<void*> g_seenSelf{nullptr};
std::atomic<std::uintptr_t> g_seenKind{0};
std::atomic<bool> g_aligned{false};
// Clobbers what a callback may: volatile integer registers and xmm0..5 (float math), and needs a 16-byte aligned stack.
__declspec(noinline) void Callback(void* self, std::uintptr_t kind) noexcept {
    g_seenSelf.store(self); g_seenKind.store(kind);
    alignas(16) volatile float v[4];
    _mm_store_ps(const_cast<float*>(v), _mm_mul_ps(_mm_set1_ps(static_cast<float>(kind)), _mm_set_ps(1, 2, 3, 4)));
    g_aligned.store((reinterpret_cast<std::uintptr_t>(_AddressOfReturnAddress()) & 15) == 8);
    volatile double x = 3.0;
    for (int i = 0; i < 8; ++i) x = x * 1.25 + static_cast<double>(v[i & 3]);
}
__declspec(noinline) std::uint64_t Ints(void* self, std::uint64_t a, std::uint64_t b, std::uint64_t c) noexcept {
    return reinterpret_cast<std::uint64_t>(self) ^ (a * 3) ^ (b * 5) ^ (c * 7);
}
__declspec(noinline) double Floats(double a, double b, double c, double d) noexcept { return a + b * 10 + c * 100 + d * 1000; }
}
bool PreThunk(char* why, std::size_t size) noexcept {
    auto* page = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!page) { std::snprintf(why, size, "alloc"); return false; }
    nat::WritePreThunk(page, &Callback, 7, reinterpret_cast<void*>(&Ints));
    nat::WritePreThunk(page + 128, &Callback, 9, reinterpret_cast<void*>(&Floats));
    (void)FlushInstructionCache(GetCurrentProcess(), page, 256);
    bool ok = true;
    int self = 0;
    const auto ints = reinterpret_cast<std::uint64_t (*)(void*, std::uint64_t, std::uint64_t, std::uint64_t)>(page);
    const std::uint64_t got = ints(&self, 0x1111222233334444ULL, 0x5555666677778888ULL, 0x9999AAAABBBBCCCCULL);
    if (got != Ints(&self, 0x1111222233334444ULL, 0x5555666677778888ULL, 0x9999AAAABBBBCCCCULL)) { std::snprintf(why, size, "ints"); ok = false; }
    else if (g_seenSelf.load() != &self || g_seenKind.load() != 7) { std::snprintf(why, size, "callback_args"); ok = false; }
    else if (!g_aligned.load()) { std::snprintf(why, size, "stack_alignment"); ok = false; }
    const auto floats = reinterpret_cast<double (*)(double, double, double, double)>(page + 128);
    if (ok && floats(1.5, 2.25, 3.125, 4.0625) != Floats(1.5, 2.25, 3.125, 4.0625)) { std::snprintf(why, size, "floats"); ok = false; }
    else if (ok && g_seenKind.load() != 9) { std::snprintf(why, size, "kind"); ok = false; }
    if (ok && nat::kPreSize > 128) { std::snprintf(why, size, "size"); ok = false; }
    (void)VirtualFree(page, 0, MEM_RELEASE);
    return ok;
}
}
}
