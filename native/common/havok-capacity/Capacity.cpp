#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "Capacity.h"
#include <bcrypt.h>
#include <cstring>

namespace HavokCapacity {
const char* Name(Result r) {
    constexpr const char* names[] = {"APPLIED", "ALREADY_PATCHED", "REFUSED_HASH",
        "REFUSED_IMAGE", "REFUSED_CODE", "REFUSED_HEAP_NAME", "REFUSED_PROFILE",
        "REFUSED_HEAP_ALREADY_CREATED", "REFUSED_OCCUPIED_BUDGET",
        "REFUSED_BUDGET_NOT_WRITABLE", "REFUSED_BUDGET_RACED"};
    return names[static_cast<unsigned>(r)];
}

bool FileSha256(const wchar_t* path, char (&hex)[65]) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    ULONG objectBytes = 0, returned = 0;
    unsigned char* object = nullptr;
    bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0;
    if (ok) ok = BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH,
        reinterpret_cast<PUCHAR>(&objectBytes), sizeof(objectBytes), &returned, 0) >= 0;
    if (ok) object = static_cast<unsigned char*>(HeapAlloc(GetProcessHeap(), 0, objectBytes));
    if (ok) ok = object && BCryptCreateHash(alg, &hash, object, objectBytes, nullptr, 0, 0) >= 0;
    unsigned char buffer[8192], digest[32];
    while (ok) {
        DWORD read = 0;
        if (!ReadFile(file, buffer, sizeof(buffer), &read, nullptr)) { ok = false; break; }
        if (!read) break;
        ok = BCryptHashData(hash, buffer, read, 0) >= 0;
    }
    if (ok) ok = BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0;
    if (ok) {
        constexpr char digits[] = "0123456789abcdef";
        for (size_t i = 0; i < 32; ++i) {
            hex[2*i] = digits[digest[i] >> 4]; hex[2*i+1] = digits[digest[i] & 15];
        }
        hex[64] = 0;
    }
    if (hash) BCryptDestroyHash(hash);
    if (object) HeapFree(GetProcessHeap(), 0, object);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(file);
    return ok;
}

static bool EqualHex(const unsigned char* data, const char* expected) {
    auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    for (size_t i = 0; expected[2*i]; ++i)
        if (data[i] != (digit(expected[2*i])*16 + digit(expected[2*i+1]))) return false;
    return true;
}

Result Apply(unsigned char* base, size_t bytes, const char* sourceSha256) {
    if (!sourceSha256 || strcmp(sourceSha256, GameSha256)) return Result::UnsupportedHash;
    if (!base || bytes < ImageBytes) return Result::UnsupportedImage;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 ||
        static_cast<size_t>(dos->e_lfanew) > 0x1000) return Result::UnsupportedImage;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt->FileHeader.TimeDateStamp != 1776344106 || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        nt->OptionalHeader.SizeOfImage != ImageBytes) return Result::UnsupportedImage;
    if (!EqualHex(base + 0xf65450, "48895c240848897c2410488bc24c8d15ec46a702488bd9488d3dd247a7024533db4d8b0a488bd34c2bcb660f1f440000") ||
        !EqualHex(base + 0xf654b2, "8b056c8b4c03488b5c2408488b7c2410486bc81e4963c34803c8488d056d47a702488b04c8c3") ||
        !EqualHex(base + 0xf6085e, "33d2488d0da971d601e8e44b0000488bf041b90400000041b800101000488bd033c9ff1556eae2ff488bf84c8d3d9079a7") ||
        !EqualHex(base + 0xd90b30, "4885d2740e488b0d34cfe902488b0148ff6068c3")) return Result::SignatureMismatch;
    const auto nameAddress = *reinterpret_cast<const uintptr_t*>(base + 0x39d9b50 + 13*8);
    const auto imageAddress = reinterpret_cast<uintptr_t>(base);
    if (nameAddress < imageAddress || nameAddress > imageAddress + bytes - 12 ||
        memcmp(reinterpret_cast<const void*>(nameAddress), L"HAVOK", 12)) return Result::NameMismatch;
    if (*reinterpret_cast<const uint32_t*>(base + ProfileRva) != 0) return Result::UnsupportedProfile;
    // Loading after VirtualAlloc cannot resize an existing heap safely. Never mutate its bookkeeping.
    if (*reinterpret_cast<const uintptr_t*>(base + HeapRva)) return Result::HeapAlreadyCreated;
    auto* budget = reinterpret_cast<volatile LONG64*>(base + BudgetRva);
    const auto current = static_cast<uint64_t>(*budget);
    if (current == ExpandedBytes) return Result::AlreadyPatched;
    if (current != OriginalBytes) return Result::BudgetOccupied;
    MEMORY_BASIC_INFORMATION region{};
    if (!VirtualQuery(const_cast<LONG64*>(budget), &region, sizeof(region)) ||
        region.State != MEM_COMMIT || (region.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
        !(region.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) ||
        reinterpret_cast<uintptr_t>(budget) + 8 > reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize)
        return Result::BudgetNotWritable;
    if (InterlockedCompareExchange64(budget, ExpandedBytes, OriginalBytes) != OriginalBytes)
        return Result::BudgetRaced;
    return Result::Applied;
}
}
