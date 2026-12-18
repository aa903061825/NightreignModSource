#pragma once
#include <windows.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "DmCore.h"
#include "DmUi.h"
#include "GameContract.generated.h"

namespace dm::native {
inline bool Pointer(U64 p) noexcept { return p >= 0x10000 && p < 0x0000800000000000ULL && (p & 7) == 0; }
inline bool Copy(U64 address, void* output, std::size_t size) noexcept {
    if (address < 0x10000 || !output || !size || size > 1048576 || address > 0x0000800000000000ULL - size) return false;
    __try { std::memcpy(output, reinterpret_cast<const void*>(address), size); return true; }
    __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
template<class T> bool Read(U64 address, T& out) noexcept { return Copy(address, &out, sizeof(out)); }
template<std::size_t N> bool Bytes(U64 address, const unsigned char (&expected)[N]) noexcept {
    std::array<unsigned char,N> actual{};
    return Copy(address, actual.data(), N) && std::memcmp(actual.data(), expected, N) == 0;
}
inline bool ValidHandle(U64 h) noexcept { return h && static_cast<std::uint32_t>(h) != UINT32_MAX; }
inline bool SameHandle(U64 a, U64 b) noexcept {
    return ValidHandle(a) && ValidHandle(b) && (a == b ||
        (((a >> 32) == 0 || (a >> 32) == UINT32_MAX) && ((b >> 32) == 0 || (b >> 32) == UINT32_MAX) &&
         static_cast<std::uint32_t>(a) == static_cast<std::uint32_t>(b)));
}
inline bool ValidateImage(U64 base) noexcept {
    IMAGE_DOS_HEADER dos{}; IMAGE_NT_HEADERS64 nt{};
    return Read(base,dos) && dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew > 0 && dos.e_lfanew < 0x100000 &&
        Read(base + static_cast<U64>(dos.e_lfanew),nt) && nt.Signature == IMAGE_NT_SIGNATURE &&
        nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 && nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
        nt.FileHeader.TimeDateStamp == meter_game::ImageTimestamp && nt.OptionalHeader.SizeOfImage == meter_game::ImageSize;
}
inline bool ValidateGame(U64 base) noexcept { return ValidateImage(base) && Bytes(base + meter_game::ResolverRva, meter_game::ResolverBytes); }
inline bool Actor(U64 base, U64 actor, U64& handle, bool playerOnly = false) noexcept {
    U64 vtable = 0;
    return Pointer(actor) && Read(actor,vtable) &&
        (vtable == base + 0x02C307F8 || (!playerOnly && vtable == base + 0x02C18120)) &&
        Read(actor + 8,handle) && ValidHandle(handle);
}
using Resolver = U64(__fastcall*)(const void*, const U64*);
inline U64 Resolve(U64 base, U64 world, U64 handle) noexcept {
    if (!Pointer(world) || !ValidHandle(handle)) return 0;
    __try { return reinterpret_cast<Resolver>(base + meter_game::ResolverRva)(reinterpret_cast<const void*>(world), &handle); }
    __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
inline bool ArmorType(U64 base, U64 module) noexcept {
    U64 vtable = 0, locator = 0; std::uint32_t signature = 0, typeRva = 0;
    if (!Read(module,vtable) || vtable < base + 8 || vtable >= base + meter_game::ImageSize ||
        !Read(vtable - 8,locator) || locator < base || locator > base + meter_game::ImageSize - 24 ||
        !Read(locator,signature) || signature != 1 || !Read(locator + 12,typeRva) || typeRva > meter_game::ImageSize - 112) return false;
    char name[96]{};
    if (!Copy(base + typeRva + 16,name,sizeof(name))) return false;
    name[95] = 0;
    return std::strcmp(name,".?AVCSChrSuperArmorModule@CS@@") == 0 || std::strcmp(name,".?AVCSEnemySuperArmorModule@CS@@") == 0;
}
struct Victim {
    U64 actor = 0, handle = 0, data = 0;
    std::uint32_t hp = 0, maximum = 0;
    bool valid = false, enemy = false;
};
inline Victim ActorHp(U64 base, U64 actor) noexcept {
    Victim out; out.actor = actor;
    U64 vt = 0, registry = 0, owner = 0;
    if (!Actor(base,actor,out.handle) || !Read(actor,vt)) return out;
    out.enemy = vt == base + 0x02C18120;
    if (!Read(actor + 0x1B8,registry) || !Pointer(registry) || !Read(registry,out.data) || !Pointer(out.data) ||
        !Read(out.data,vt) || vt != base + 0x02C10B88 || !Read(out.data + 8,owner) || owner != actor) return out;
    out.valid = Read(out.data + 0x140,out.hp) && Read(out.data + 0x144,out.maximum) && out.maximum > 0 && out.maximum < 100000000 && out.hp <= out.maximum;
    return out;
}
inline Victim ModuleHp(U64 base, U64 module) noexcept {
    U64 actor = 0;
    return Pointer(module) && Read(module + 8,actor) ? ActorHp(base,actor) : Victim{};
}
// 韧性：registry(actor+0x1B8) 槽 8 的 SuperArmor 模块，+0x10 剩余、+0x14 最大（RTTI + owner==actor）
inline bool ActorPoise(U64 base, U64 actor, float& remaining, float& maximum) noexcept {
    U64 registry = 0, armor = 0, owner = 0;
    return Read(actor + 0x1B8,registry) && Pointer(registry) && Read(registry + 8*8,armor) && Pointer(armor) &&
        ArmorType(base,armor) && Read(armor + 8,owner) && owner == actor && Read(armor + 0x10,remaining) && Read(armor + 0x14,maximum);
}
inline ui::LockedPoise LockedPoise(U64 base) noexcept {
    ui::LockedPoise out;
    U64 world = 0, primary = 0, controlled = 0, handle = 0, localHandle = 0;
    if (!Read(base + 0x3C0F0A8,world) || !Pointer(world) || !Read(world + 0x174E8,primary) || !Read(world + 0x174F0,controlled)) return out;
    const U64 local = Pointer(controlled) ? controlled : primary;
    if (!Actor(base,local,localHandle) || !Read(local + 0x768,handle) || !ValidHandle(handle) || ((handle >> 28) & 15) != 1) return out;
    const U64 actor = Resolve(base,world,handle);
    const auto target = ActorHp(base,actor);
    if (!target.valid || !target.enemy || target.hp == 0 || !SameHandle(target.handle,handle)) return out;
    if (!ActorPoise(base,actor,out.remaining,out.maximum)) return {};
    U64 worldAgain = 0, primaryAgain = 0, controlledAgain = 0, localHandleAgain = 0, lockAgain = 0, targetAgain = 0;
    out.valid = Read(base + 0x3C0F0A8,worldAgain) && worldAgain == world &&
        Read(world + 0x174E8,primaryAgain) && primaryAgain == primary && Read(world + 0x174F0,controlledAgain) && controlledAgain == controlled &&
        Read(local + 8,localHandleAgain) && localHandleAgain == localHandle && Read(local + 0x768,lockAgain) && lockAgain == handle &&
        Read(actor + 8,targetAgain) && targetAgain == target.handle;
    out.handle = handle;
    return out.Valid() ? out : ui::LockedPoise{};
}
// CSFeManImp（base+0x3C14A70）的 8 个敌人头顶血条：+0x1468 起每个 0xA8；+0x80 显示中、+0x81 已初始化、+0x88 句柄、
// +0x90/+0x94 原生界面坐标（1920×1080 画布，int32）。渲染线程每帧读一次 1344 字节，
// 只用 SEH 读，不调 VirtualQuery；读完核对管理器指针和这一格的句柄没变。
inline bool EnemyTagPosition(U64 base, U64 handle, float& x, float& y) noexcept {
    constexpr U64 kTags = 0x1468, kStride = 0xA8; constexpr std::size_t kCount = 8;
    U64 manager = 0;
    if (!ValidHandle(handle) || !Read(base + 0x3C14A70,manager) || !Pointer(manager)) return false;
    std::array<unsigned char,kStride * kCount> tags{};
    if (!Copy(manager + kTags,tags.data(),tags.size())) return false;
    for (std::size_t i = 0; i < kCount; ++i) {
        const unsigned char* tag = tags.data() + i * kStride;
        U64 h = 0; std::int32_t tx = 0, ty = 0;
        std::memcpy(&h,tag + 0x88,8); std::memcpy(&tx,tag + 0x90,4); std::memcpy(&ty,tag + 0x94,4);
        if (!tag[0x80] || !tag[0x81] || !SameHandle(h,handle) || (tx == 0 && ty == 0)) continue;
        U64 managerAgain = 0, again = 0;
        if (!Read(base + 0x3C14A70,managerAgain) || managerAgain != manager || !Read(manager + kTags + i * kStride + 0x88,again) || again != h) return false;
        x = float(tx); y = float(ty);
        return true;
    }
    return false;
}
}
