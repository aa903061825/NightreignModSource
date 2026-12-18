// 暂停缩圈：把无缝联机（nrsc.dll）查 F4 的那个导入槽（USER32!GetAsyncKeyState）换成本 DLL 的包装。
// F4 按 DmShrink.h 的 tap 回答（平时一律「没按」，和 nrsc 自己的过滤一样）；其它键交给原来槽里的函数
// （新 nrsc 是它自己滤 F4 的那层，旧 nrsc 是系统的）。nrsc 每次调用都现读这个槽，所以换了立即生效。
// 槽按导入表的名字找，不写死地址；找不到就不装（暂停缩圈显示不可用）。只在工作线程里装、DLL 卸载时还原。
#pragma once
#include <windows.h>
#include <atomic>
#include <cstring>
#include "DmShrink.h"

namespace dm::nrsckey {
inline std::atomic<int> tap{shrink::Idle};
inline std::atomic<void*> previous{nullptr};
inline std::atomic<std::uint64_t> f4Polls{0};
inline void** cell = nullptr;

inline SHORT WINAPI KeyState(int key) noexcept {
    if (key == VK_F4) {
        f4Polls.fetch_add(1, std::memory_order_relaxed);
        return shrink::F4Answer(tap);
    }
    const auto real = reinterpret_cast<SHORT (WINAPI*)(int)>(previous.load(std::memory_order_acquire));
    return real ? real(key) : 0;
}

enum class Install { Done, NoModule, NoImport, Failed };
inline const char* InstallName(Install r) {
    return r == Install::Done ? "ready" : r == Install::NoModule ? "no_nrsc" : r == Install::NoImport ? "no_import" : "failed";
}
// 导入表里 USER32.dll!GetAsyncKeyState 的 IAT 槽；读坏了返回 nullptr
inline void** FindCell(HMODULE module) noexcept {
    __try {
        auto* base = reinterpret_cast<std::uint8_t*>(module);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return nullptr;
        const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        const DWORD image = nt->OptionalHeader.SizeOfImage;
        if (!dir.VirtualAddress || dir.VirtualAddress >= image) return nullptr;
        for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
            if (d->Name >= image || _stricmp(reinterpret_cast<const char*>(base + d->Name), "USER32.dll") != 0) continue;
            if (!d->OriginalFirstThunk || !d->FirstThunk || d->OriginalFirstThunk >= image || d->FirstThunk >= image) continue;
            const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + d->OriginalFirstThunk);
            auto* slots = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->FirstThunk);
            for (std::size_t i = 0; names[i].u1.AddressOfData && i < 4096; ++i) {
                if (IMAGE_SNAP_BY_ORDINAL64(names[i].u1.Ordinal) || names[i].u1.AddressOfData >= image) continue;
                const auto* byName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names[i].u1.AddressOfData);
                if (std::strcmp(reinterpret_cast<const char*>(byName->Name), "GetAsyncKeyState") == 0)
                    return reinterpret_cast<void**>(&slots[i].u1.Function);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return nullptr;
}
inline bool Swap(void** at, void* value, void** old) noexcept {
    DWORD protect = 0;
    if (!VirtualProtect(at, sizeof(void*), PAGE_READWRITE, &protect)) return false;
    bool ok = true;
    __try {
        if (old) *old = *at;
        InterlockedExchangePointer(at, value);
    } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    DWORD ignored = 0;
    VirtualProtect(at, sizeof(void*), protect, &ignored);
    return ok;
}
// module 的导入槽换成 KeyState（单元测试拿测试程序自己试）
inline Install TryInstallIn(HMODULE module) noexcept {
    if (cell) return Install::Done;
    if (!module) return Install::NoModule;
    void** at = FindCell(module);
    if (!at) return Install::NoImport;
    void* const mine = reinterpret_cast<void*>(&KeyState);
    void* old = nullptr;
    __try { old = *at; } __except (EXCEPTION_EXECUTE_HANDLER) { return Install::Failed; }
    if (old == mine) { cell = at; return Install::Done; }
    if (!old) return Install::Failed;
    previous.store(old, std::memory_order_release);   // 先放好下家，再让 nrsc 调到这里
    if (!Swap(at, mine, nullptr)) { previous.store(nullptr, std::memory_order_release); return Install::Failed; }
    cell = at;
    return Install::Done;
}
inline Install TryInstall() noexcept { return TryInstallIn(GetModuleHandleW(L"nrsc.dll")); }
// DLL 卸载（FreeLibrary）时还原；进程退出时不动
inline void Uninstall() noexcept {
    if (!cell || !GetModuleHandleW(L"nrsc.dll")) return;
    void* const mine = reinterpret_cast<void*>(&KeyState);
    void* const old = previous.load(std::memory_order_acquire);
    __try { if (*cell == mine && old) Swap(cell, old, nullptr); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
}
