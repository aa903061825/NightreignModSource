#include <windows.h>
#include "game_probe.h"
#include <cstring>

namespace probe {
namespace {

struct Section { uint8_t* base; size_t size; };

bool GetSection(const char* name, Section& out) {
    auto* mod = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(mod);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(mod + dos->e_lfanew);
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        if (strncmp(reinterpret_cast<const char*>(sec->Name), name, 8) == 0) {
            out = {mod + sec->VirtualAddress, sec->Misc.VirtualSize};
            return true;
        }
    }
    return false;
}

bool IsExecutable(const void* p) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT) return false;
    return (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

// A vtable ends at the next vtable's CompleteObjectLocator pointer, which points into the exe's .rdata. Some .rdata pages are
// executable at run time, so page protection alone counted past the end and Instrument overwrote it (probe: CharaSelectStep
// 64 entries for 24, HeroTabControl 33 for 5; the game died 0xC0000374). An entry inside the exe must be in a code section;
// one outside it (another mod's hook, a trampoline) still counts.
bool OutsideExeData(const void* p) {
    auto* mod = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(mod + reinterpret_cast<IMAGE_DOS_HEADER*>(mod)->e_lfanew);
    const auto* q = static_cast<const uint8_t*>(p);
    if (q < mod || q >= mod + nt->OptionalHeader.SizeOfImage) return true;
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec)
        if ((sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) && q >= mod + sec->VirtualAddress && q < mod + sec->VirtualAddress + sec->Misc.VirtualSize)
            return true;
    return false;
}

uint8_t* Find(uint8_t* from, size_t len, const void* needle, size_t n, size_t step = 1) {
    for (size_t i = 0; i + n <= len; i += step)
        if (memcmp(from + i, needle, n) == 0) return from + i;
    return nullptr;
}

constexpr int kSlots = 13, kMax = 64;   // 12: TrainingAreaHeroSelectDialog (dll_main gTrainSelect)
uint64_t gCounts[kSlots][kMax];
void* gThis[kSlots];
void* gOrig[kSlots][kMax];
int gEntries[kSlots];
uint8_t* gThunks;

}  // namespace

void** FindVtable(const char* name, int* count) {
    auto* mod = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    Section data{}, rdata{};
    if (!GetSection(".data", data) || !GetSection(".rdata", rdata)) return nullptr;
    // TypeDescriptor = { vftable*, spare*, char name[] } lives in .data
    size_t n = strlen(name) + 1;
    uint8_t* str = Find(data.base, data.size, name, n);
    if (!str) return nullptr;
    uint32_t tdRva = static_cast<uint32_t>(str - 0x10 - mod);
    // CompleteObjectLocator = { sig=1, offset, cdOffset, tdRva, chdRva, selfRva } in .rdata
    for (size_t i = 0; i + 24 <= rdata.size; i += 4) {
        auto* col = reinterpret_cast<uint32_t*>(rdata.base + i);
        if (col[0] != 1 || col[1] != 0 || col[3] != tdRva) continue;
        if (col[5] != static_cast<uint32_t>(rdata.base + i - mod)) continue;
        uint64_t colAddr = reinterpret_cast<uint64_t>(col);
        uint8_t* ref = Find(rdata.base, rdata.size, &colAddr, 8, 8);
        if (!ref) continue;
        void** vt = reinterpret_cast<void**>(ref + 8);
        int c = 0;
        while (c < kMax && OutsideExeData(vt[c]) && IsExecutable(vt[c])) ++c;
        if (count) *count = c;
        return vt;
    }
    return nullptr;
}

bool Instrument(int slot, void** vt, int count) {
    if (slot < 0 || slot >= kSlots || !vt) return false;
    if (!gThunks) {
        gThunks = static_cast<uint8_t*>(VirtualAlloc(nullptr, kSlots * kMax * 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!gThunks) return false;
    }
    count = count > kMax ? kMax : count;
    DWORD old;
    if (!VirtualProtect(vt, count * sizeof(void*), PAGE_READWRITE, &old)) return false;
    for (int i = 0; i < count; ++i) {
        gOrig[slot][i] = vt[i];
        // mov rax, &this ; mov [rax], rcx ; mov rax, &counter ; lock inc qword [rax] ; jmp [rip+0] ; dq orig
        uint8_t* t = gThunks + (slot * kMax + i) * 64;
        uint64_t self = reinterpret_cast<uint64_t>(&gThis[slot]);
        uint64_t ctr = reinterpret_cast<uint64_t>(&gCounts[slot][i]);
        uint8_t code[] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0x48, 0x89, 0x08,
                          0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xF0, 0x48, 0xFF, 0x00, 0xFF, 0x25, 0, 0, 0, 0};
        memcpy(code + 2, &self, 8);
        memcpy(code + 15, &ctr, 8);
        memcpy(t, code, sizeof code);
        memcpy(t + sizeof code, &gOrig[slot][i], 8);
        vt[i] = t;
    }
    VirtualProtect(vt, count * sizeof(void*), old, &old);
    FlushInstructionCache(GetCurrentProcess(), gThunks, kSlots * kMax * 64);
    gEntries[slot] = count;
    return true;
}

bool InstrumentOne(int slot, void** vt, int index) {
    if (slot < 0 || slot >= kSlots || !vt || index < 0 || index >= kMax) return false;
    if (!gThunks) {
        gThunks = static_cast<uint8_t*>(VirtualAlloc(nullptr, kSlots * kMax * 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!gThunks) return false;
    }
    DWORD old;
    if (!VirtualProtect(&vt[index], sizeof(void*), PAGE_READWRITE, &old)) return false;
    gOrig[slot][index] = vt[index];
    uint8_t* t = gThunks + (slot * kMax + index) * 64;
    uint64_t self = reinterpret_cast<uint64_t>(&gThis[slot]);
    uint64_t ctr = reinterpret_cast<uint64_t>(&gCounts[slot][index]);
    uint8_t code[] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0x48, 0x89, 0x08,
                      0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xF0, 0x48, 0xFF, 0x00, 0xFF, 0x25, 0, 0, 0, 0};
    memcpy(code + 2, &self, 8);
    memcpy(code + 15, &ctr, 8);
    memcpy(t, code, sizeof code);
    memcpy(t + sizeof code, &gOrig[slot][index], 8);
    FlushInstructionCache(GetCurrentProcess(), t, 64);
    vt[index] = t;
    VirtualProtect(&vt[index], sizeof(void*), old, &old);
    if (gEntries[slot] <= index) gEntries[slot] = index + 1;
    return true;
}

uint64_t Count(int slot, int index) { return gCounts[slot][index]; }
int Entries(int slot) { return gEntries[slot]; }
void* LastThis(int slot) { return gThis[slot]; }

}  // namespace probe
