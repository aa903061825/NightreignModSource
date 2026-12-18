#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <limits>
#include "RelicWeaponTypeAbi.generated.h"

// The existing JA still handles <=87 without entering this module. Its new
// destination only admits the additional raw weapon types in the ABI header
// (abi::additionalTypes) after all original attack/weapon gates have already
// passed. No PARAM or item state is written.
namespace relic_weapon_type {
using UP = std::uintptr_t;
using I32 = std::int32_t;
using U8 = std::uint8_t;
static volatile LONG installed{};
static UP imageBase{};
static void* relayPage{};
inline constexpr unsigned kTypes = static_cast<unsigned>(sizeof abi::additionalTypes);
static_assert(kTypes * 5 + 14 <= 127, "every je rel8 must reach the selected block");

bool Validate(UP base) noexcept {
    __try {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 ||
            dos->e_lfanew > 0x1000) return false;
        const auto* pe = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (pe->Signature != IMAGE_NT_SIGNATURE ||
            pe->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
            pe->FileHeader.TimeDateStamp != abi::timestamp ||
            pe->OptionalHeader.SizeOfImage != abi::imageSize) return false;
        for (const auto& span : abi::guards) {
            if (std::memcmp(reinterpret_cast<const void*>(base + span.rva),
                            span.bytes, span.length) != 0) return false;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void* AllocateNear(UP base) noexcept {
    SYSTEM_INFO info{}; GetSystemInfo(&info);
    const UP granularity = info.dwAllocationGranularity;
    const UP first = (base + abi::imageSize + granularity - 1) & ~(granularity - 1);
    for (UP distance = 0; distance < 0x70000000; distance += granularity) {
        const UP address = first + distance;
        if (address < first || address > base + 0x7ffff000) break;
        if (void* page = VirtualAlloc(reinterpret_cast<void*>(address), 0x1000,
                MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) return page;
    }
    return nullptr;
}

unsigned EmitRelay(U8* code, UP base) noexcept {
    unsigned n{};
    unsigned selectedDisplacement[kTypes]{};
    for (unsigned i = 0; i < kTypes; ++i) {
        code[n++] = 0x83; code[n++] = 0xfd; // cmp ebp, imm8
        code[n++] = abi::additionalTypes[i];
        code[n++] = 0x74; // je selected
        selectedDisplacement[i] = n++;
    }
    // Unknown conditions use the game's original false block, preserving its
    // register restoration and return. RIP-indirect JMP does not borrow a GPR.
    code[n++] = 0xff; code[n++] = 0x25;
    std::memset(code + n, 0, 4); n += 4;
    const UP reject = base + 0xea2049;
    std::memcpy(code + n, &reject, sizeof reject); n += sizeof reject;
    const unsigned selected = n;
    for (unsigned offset : selectedDisplacement)
        code[offset] = static_cast<U8>(selected - (offset + 1));
    code[n++] = 0x66; code[n++] = 0x39; code[n++] = 0xeb; // cmp bx, bp
    code[n++] = 0x0f; code[n++] = 0x94; code[n++] = 0xc0; // sete al
    code[n++] = 0xff; code[n++] = 0x25;
    std::memset(code + n, 0, 4); n += 4;
    const UP cleanup = base + 0xea204b;
    std::memcpy(code + n, &cleanup, sizeof cleanup); n += sizeof cleanup;
    return n;
}

bool Install(UP base) noexcept {
    if (InterlockedCompareExchange(&installed, 1, 0) != 0)
        return installed == 2 && imageBase == base;
    if (!Validate(base)) { InterlockedExchange(&installed, -1); return false; }
    void* page = AllocateNear(base);
    if (!page) { InterlockedExchange(&installed, -1); return false; }
    const unsigned length = EmitRelay(static_cast<U8*>(page), base);
    const auto delta = static_cast<std::int64_t>(reinterpret_cast<UP>(page)) -
                       static_cast<std::int64_t>(base + abi::branchRva + 6);
    if (delta < std::numeric_limits<I32>::min() ||
        delta > std::numeric_limits<I32>::max()) {
        VirtualFree(page, 0, MEM_RELEASE); InterlockedExchange(&installed, -1); return false;
    }
    DWORD relayOld{};
    if (!VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &relayOld)) {
        VirtualFree(page, 0, MEM_RELEASE); InterlockedExchange(&installed, -1); return false;
    }
    FlushInstructionCache(GetCurrentProcess(), page, length);
    U8 replacement[6] = {0x0f, 0x87, 0, 0, 0, 0};
    const I32 relative = static_cast<I32>(delta);
    std::memcpy(replacement + 2, &relative, sizeof relative);
    U8* branch = reinterpret_cast<U8*>(base + abi::branchRva);
    DWORD originalProtection{};
    if (!VirtualProtect(branch, sizeof replacement, PAGE_EXECUTE_READWRITE,
                        &originalProtection)) {
        VirtualFree(page, 0, MEM_RELEASE); InterlockedExchange(&installed, -1); return false;
    }
    // Recheck after protection changes. A previously modified provider is not
    // replaced merely because its address is the expected one.
    bool ok = std::memcmp(branch, abi::branchBytes, sizeof replacement) == 0;
    if (ok) {
        std::memcpy(branch + 2, replacement + 2, 4);
        ok = std::memcmp(branch, replacement, sizeof replacement) == 0;
        if (!ok) std::memcpy(branch + 2, abi::branchBytes + 2, 4);
    }
    DWORD unused{};
    const bool protectionRestored = VirtualProtect(branch, sizeof replacement,
                                                   originalProtection, &unused) != FALSE;
    FlushInstructionCache(GetCurrentProcess(), branch, sizeof replacement);
    if (ok) { imageBase = base; relayPage = page; }
    else VirtualFree(page, 0, MEM_RELEASE);
    // A correctly installed branch must never point at freed executable memory.
    // A failed protection restore is reported separately through the contract.
    InterlockedExchange(&installed, ok ? (protectionRestored ? 2 : 3) : -1);
    return ok && protectionRestored;
}
} // namespace relic_weapon_type

extern "C" __declspec(dllexport) unsigned __stdcall
EldenNRRelicWeaponTypeFilterContractVersion() noexcept { return 1; }
extern "C" __declspec(dllexport) BOOL __stdcall
EldenNRRelicWeaponTypeFilterInitialize(void* image) noexcept {
    return relic_weapon_type::Install(reinterpret_cast<relic_weapon_type::UP>(image))
        ? TRUE : FALSE;
}
extern "C" __declspec(dllexport) unsigned __stdcall
EldenNRRelicWeaponTypeFilterInstallState() noexcept {
    return static_cast<unsigned>(relic_weapon_type::installed);
}

static void LogLoad(HMODULE self, bool ready) noexcept {
    wchar_t path[MAX_PATH]{};
    const DWORD count = GetModuleFileNameW(self, path, MAX_PATH);
    if (!count || count >= MAX_PATH) return;
    wchar_t* slash = std::wcsrchr(path, L'\\'); if (!slash) return;
    *(slash + 1) = 0;
    if (wcscat_s(path, L"NightreignRelicWeaponTypeFilter.log") != 0) return;
    HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    char text[160]{};
    if (ready) {
        strcpy_s(text, "READY v2 | guarded JA only | raw types");
        for (unsigned i = 0; i < relic_weapon_type::kTypes; ++i) {
            char number[8]{};
            const unsigned v = abi::additionalTypes[i];
            unsigned n{};
            if (i) number[n++] = ',';
            if (v >= 100) number[n++] = static_cast<char>('0' + v / 100);
            if (v >= 10) number[n++] = static_cast<char>('0' + v / 10 % 10);
            number[n++] = static_cast<char>('0' + v % 10);
            strcat_s(text, number);
        }
        strcat_s(text, " | old predicates retained\r\n");
    } else strcpy_s(text, "DISABLED v2 | executable ABI, branch ownership or protection did not match | inspect install state\r\n");
    DWORD written{};
    WriteFile(file, text, static_cast<DWORD>(std::strlen(text)), &written, nullptr);
    CloseHandle(file);
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        wchar_t name[MAX_PATH]{};
        const DWORD count = GetModuleFileNameW(nullptr, name, MAX_PATH);
        const wchar_t* slash = std::wcsrchr(name, L'\\');
        if (count && count < MAX_PATH &&
            _wcsicmp(slash ? slash + 1 : name, L"nightreign.exe") == 0)
            LogLoad(self, EldenNRRelicWeaponTypeFilterInitialize(GetModuleHandleW(nullptr)) != FALSE);
    }
    return TRUE;
}
